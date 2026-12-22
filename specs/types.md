# ArithLang Type System

ArithLang infers a static type for every expression. Only function parameters and results can be
annotated; see [Functions](#functions).

| Type | Representation | Literals | `print x;` output |
|------|----------------|----------|-------------------|
| `int` | 64-bit signed integer | `42` | `42` |
| `float` | 64-bit IEEE 754 | `3.14`, `1e-5` | `3.140000000000000` |
| `bool` | 1-bit | `true`, `false` | `true` |
| `string` | constant text | `"hi"` | `hi` (no newline) |
| `function` | closure | `fn(x) => x` | - |

A number literal with a decimal point or an exponent is a `float`; otherwise it is an `int`.
An `int` literal above 9223372036854775807 is a compile error.

## Operators

| Expression | Result |
|------------|--------|
| `+`, `-`, `*`, unary `-` on `int` and/or `bool` | `int` (`bool` counts as 0 or 1) |
| `+`, `-`, `*`, unary `-` with any `float` | `float` |
| `/` | always `float`: `1 / 2` is `0.5` |
| `>`, `<`, `>=`, `<=`, `==`, `!=` | `bool` |

Operands of different types are widened first, in the order `bool` -> `int` -> `float`.
Use `int(a / b)` for a truncated quotient. `int` arithmetic wraps on overflow.
Converting an `int` beyond 2^53 to `float` can lose precision; this includes `/` and arguments
of `float` parameters.

## Conditions

`if` and `while` accept any numeric type. `int` and `float` conditions are true when they are not zero.

## Conversions

| Cast | Behavior |
|------|----------|
| `int(x)` | Truncates toward zero. Out-of-range values saturate and NaN becomes 0 |
| `float(x)` | `true` becomes `1.0` |
| `bool(x)` | `true` when `x` is not zero |

Strings and functions cannot be converted. `int`, `float` and `bool` are not reserved words:
they can name variables, but `int(...)`, `float(...)` and `bool(...)` always mean a cast.

## Mutable variables

A `mut` variable keeps the type of its first value. Assignment may widen but never narrow:

```
mut x = 1.0;
x = 2;            // OK: stored as 2.0

mut n = 0;
n = n + 0.5;      // ERROR: expected int, found float
```

Declare `mut n = 0.0;`, or convert with `n = int(n + 0.5);`.

## Functions

> **Status:** not implemented yet; see [the plan](../plans/function-types.md). The current compiler
> rejects annotations. Parameters and results are always `float`, function values are not checked when
> they pass through a parameter or a result, and strings cannot be passed or returned.

### Annotations

Parameters and results can have a type. Annotations are optional and exist only on functions.

```
inc   = fn(n: int) => n + 1;                      // fn(int) -> int
isPos = fn(x: float) -> bool { return x > 0; };   // fn(float) -> bool
apply = fn(f: fn(float) -> float, x) => f(x);     // fn(fn(float) -> float, float) -> float
```

A type is `int`, `float`, `bool`, `string` or a function type `fn(T1, T2) -> R`. The result of a
function type is required, and `->` groups to the right: `fn(int) -> fn(int) -> int` is a function
that returns a function. These type names are not reserved words.

A parameter without an annotation is a `float`.

### Result type

With `-> T`, every returned value must be assignable to `T`: the same type, or a number that widens
(`bool` -> `int` -> `float`). Without `-> T`:

| Returned values | Result type |
|-----------------|-------------|
| Numbers, at least one parameter is annotated | The widest returned type |
| Numbers, no parameter is annotated | `float` |
| Strings | `string` |
| Functions of the same type | That function type |
| None | `float` |
| Anything else, such as a number and a string | Error |

```
gt  = fn(a, b) => a > b;                 // fn(float, float) -> float
gt2 = fn(a: int, b: int) => a > b;       // fn(int, int) -> bool
add = fn(a) => fn(b) => a + b;           // fn(float) -> fn(float) -> float

mut n = 0;
next = fn() mut(n) { n = n + 1; return n; };          // fn() -> float
nextInt = fn() mut(n) -> int { n = n + 1; return n; };  // fn() -> int
```

A function that refers to itself needs a result type before its body is checked:

- With an annotated parameter, `-> T` is required.
- With no annotations, the result is `float`. Returning a string or a function is an error; add `-> T`.

```
fact = fn(n: int) -> int { if (n <= 1) { return 1; } else { return n * fact(n - 1); } };
```

### Missing return

A function whose result is a number returns `0` (or `false`) when it ends without a `return` or uses a
plain `return;`. For a `string` or function result, both are errors. An `if` returns when both branches
return. A `while` is always assumed to end, even `while (true)`.

### Calls

Only a function can be called. The number of arguments must match, and each argument must be assignable
to its parameter. A call has the result type of the function.

```
print inc(true);      // 2: bool widens to int
print inc(2.5);       // ERROR: expected int, found float
x = 3.0;
print x(1);           // ERROR: cannot call a value of type float
```

A parameter that receives a function must be annotated:

```
ap = fn(f, x) => f(x);    // ERROR: cannot call a value of type float
                          // help: annotate the parameter with a function type: 'f: fn(float) -> float'
```

### Function values

Function types match only when all parameter types and the result type are the same. There is no
widening between function types. This applies to arguments, results and assignment to a `mut` variable.

```
print apply(inc, 1);      // ERROR: expected fn(float) -> float, found fn(int) -> int

mut f = fn(a) => a;
f = fn(a) => a * 2;       // OK
f = fn(a, b) => a + b;    // ERROR: expected fn(float) -> float, found fn(float, float) -> float
```

Function values can be stored, captured, passed, returned and called. Arithmetic, comparisons,
conditions, casts and `print` reject them.

### Captures

Captured variables, including `mut(...)` captures, keep their own type inside the function.

## Strings

Strings can be assigned, printed, passed to functions and returned. Arithmetic, comparisons, conditions
and casts reject them.

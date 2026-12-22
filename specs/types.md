# ArithLang Type System

ArithLang infers a static type for every expression. There are no type annotations.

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
Converting an `int` beyond 2^53 to `float` can lose precision; this includes `/` and function arguments.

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

Parameters and results are always `float`; `int` and `bool` arguments are widened:

```
add = fn(a, b) => a + b;
print add(1, 2);      // 3.000000000000000

mut total = 0;
total = add(1, 2);    // ERROR: expected int, found float
```

Captured variables, including `mut(...)` captures, keep their own type inside the function.

Strings cannot be passed to or returned from functions, and cannot be used as conditions.

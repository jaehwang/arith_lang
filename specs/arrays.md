# ArithLang Arrays

An array is a growable sequence of values of one type. Arrays behave like values: changing one variable
never changes another.

```
mut a = [1, 2, 3];        // [int]
a[0] = 10;
push(a, 4);
print a[0];               // 10
print len(a);             // 4
last = pop(a);            // 4

for (x in a) { print x; }
```

## Syntax

```bnf
<array_literal>   ::= "[" ( <expression> ("," <expression>)* )? "]"
<call_expr>       ::= <primary> ( "(" <arg_list>? ")" | "[" <expression> "]" )*
<element_assign>  ::= <identifier> ( "[" <expression> "]" )+ "=" <expression>
<for_statement>   ::= "for" "(" <identifier> "in" <expression> ")" <block>
<mut_declaration> ::= "mut" <identifier> (":" <type>)? "=" <expression>
<type>            ::= ... | "[" <type> "]"
```

- `for` and `in` are reserved words.
- A trailing comma in a literal is an error.
- An element assignment is allowed where an assignment is: as a statement or as the body of a `=>`
  function. Its value is the stored element.
- Only `mut` declarations can have a type; `a: [int] = [];` is an error.

## Types

`[T]` is an array of `T`. `T` is any type, so `[[int]]` and `[fn(int) -> int]` are valid.

### Literals

- The elements must have the same type, or be numbers. Numbers take the widest type: `[1, 2.5]` is a `[float]`.
  Arrays of different types do not mix: `[[1], [2.5]]` is an error unless the expected type is known.
- Where the type is known, a literal takes it, including nested literals: `[1, 2]` can be passed to a
  `[float]` parameter. The type is known for an annotated `mut` declaration, an assignment to an existing
  `mut` variable or element, an argument, a `push` value, and a result with `-> T`.
- `[]` needs a known type. `mut a = [];` is an error: write `mut a: [int] = [];`. So are `x = [];`,
  `fn() => []` without `-> T`, `len([])`, `for (x in []) { }`, `[][0]` and `[[], [1]]` without a known type:
  the array argument of `len` has no known type, and elements do not take their type from each other.

### Matching

Array types match exactly. A `[int]` value that is not a literal cannot be used as a `[float]`.
A parameter without an annotation is a `float`, so a parameter that receives an array needs one.

A declared type must accept the value under the normal rules, so `mut x: float = 1;` stores `1.0`.

### Results

An array result follows the rules for strings in [types.md](types.md#result-type): it is inferred, every path
must return a value, and a recursive function needs `-> T`.

### Rejected uses

Arrays cannot be used in arithmetic, comparisons, conditions, casts or `print`.

## Operations

| Expression | Result | Notes |
|------------|--------|-------|
| `a[i]` | `T` | `i` must be an `int` |
| `a[i] = v` | `T` | `a` must be mutable; `v` must be assignable to `T` |
| `len(a)` | `int` | |
| `push(a, v)` | `int` | Appends `v`; returns the new length. `a` must be mutable |
| `pop(a)` | `T` | Removes and returns the last element. `a` must be mutable |

An index is an `int`, never a `bool` or a `float`: use `a[int(n / 2)]`. Any array expression can be indexed or
measured: `f()[0]`, `len([1, 2])`.

`len`, `push` and `pop` are not reserved. If a variable with that name is in scope, a call uses the variable.
A function assigned to one of these names refers to itself, like any recursive function.

### Mutability

The target of an element assignment, `push` or `pop` is a variable followed by any number of indexes, such as
`a` or `grid[0]`. The variable must be `mut`. The rules for assigning to that variable apply: a function needs
`mut(a)` to change an outer array, and an import must be `import { mut a }`.

### Order of evaluation

For element assignment, `push` and `pop`, all indexes are evaluated from left to right, then the value. Only then
is the array read, checked and changed.

Reading `e[i][j]` follows the same order: `e` first if it is not a variable, then all indexes from left to right, then
the arrays are read and checked. So `a[10][f()]` calls `f` before it reports the error.

```
mut a = [1];
grow = fn() mut(a) -> int { push(a, 2); return 1; };
a[grow()] = 5;            // OK: a has two elements when the index is checked
```

## Value semantics

```
mut a = [1, 2];
b = a;
a[0] = 9;
print b[0];               // 1
```

This holds wherever an array is assigned, passed, returned, captured without `mut(...)`, stored in an element or
read from one, and for nested arrays. A function therefore cannot change the caller's array, even with a `mut`
parameter; it returns the new one: `a = sorted(a);`.

A variable captured with `mut(a)` or imported is the same variable, so its changes are visible on both sides.
For an import, `mut` only decides whether the importing module may change it.

### Implementation: copy on write

An array value is a pointer to a reference-counted object with a block of 8-byte element slots. [memory.md](memory.md)
describes its layout, who owns a reference and when an array is released.

- Reading an array as a value, from a variable, an element or a capture, adds a reference and copies nothing.
- Changing an array that has other references copies it first and stores the copy in the variable or element.
  If the elements are arrays or functions, each of them gets a second reference from the copy.
- Indexing, `len` and the target of a change do not read the array as a value.

So a change copies only while something else refers to the array: after `total(a)` has returned, `push(a, 1)` changes
`a` in place.

## for

`for (x in e) { ... }` evaluates `e` once and runs the block for each element. `x` is a new immutable variable in
every iteration, in a scope of its own around the block: `e` cannot see it, and assigning to `x` in the block declares
a new variable there. Changing the array in the block does not affect the loop, which uses the array as it was at the start.
For missing returns, a `for` is treated like a `while`: it is assumed to end.

## Runtime errors

These errors end the program with exit code 1. Output printed before the error is kept.

| Cause | Message on stderr |
|-------|-------------------|
| Index below 0, or not below the length | `file:line:col: error: index 5 is out of range for an array of length 3` |
| `pop` on an empty array | `file:line:col: error: cannot pop from an empty array` |

The location is the `[` of the index, or the `(` of the call.

In a `.k` test, `// EXPECTED_RUNTIME_ERROR:` lines must all appear on stderr and the exit code must be 1.
`// EXPECTED:` lines are the whole output before the error; without them, there must be none.

## Limitations

A loop that alternately adds a reference to an array and changes it, such as `b = a; a[0] = 1;`, makes one copy per
iteration.

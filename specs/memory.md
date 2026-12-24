# Memory

Arrays, functions and shared variables live on the heap. Each is released when nothing refers to it any more; a variable
refers to its value until the end of its scope. A program
cannot observe this, except through its memory use and speed.

## What is released

| Object | Created by | Contents |
|--------|------------|----------|
| Array | A literal, or a copy made by a change | Its elements, in a block of their own |
| Closure | Evaluating a function literal | The code address and the captured values and cells |
| Cell | Declaring a `mut` variable that is captured with `mut(...)` or exported | The variable |

Strings are constants and are never released. All other values are stored directly in variables.

### Not released

- **Cycles.** A closure stored in a variable that it captures with `mut(...)`, directly or through other closures or
  arrays, keeps itself alive until the program ends:

  ```
  mut f = fn(n: int) => n;
  g = fn(n: int) mut(f) => f(n) + 1;
  f = g;                    // f holds g, which holds f
  ```

  A recursive function is not a cycle, because it refers to itself without a capture. This includes a function that
  is assigned to an existing `mut` variable and uses its name without `mut(...)`.
- **Runtime errors.** A program that ends with an error leaves its memory to the operating system.

## Implementation: reference counting

Every object starts with `{count, drop}`: the number of references, and a function that releases the contents or null.
`include/memory_runtime.h` declares the operations. `Type::isManaged()` tells which values are objects.

### Ownership

1. `codegen()` of an expression with a managed type returns a reference that the caller owns. The caller stores it,
   passes it on or releases it. An expression statement releases its result. `returnsOwned()` decides this.
2. Assignments to variables and elements are the exception: their result still belongs to the variable or element.
   A `=>` function whose body is an assignment retains it before its scope ends.
3. Reading a variable or an element as a value retains the object. Uses that only look at it do not: the array of
   `len`, of an index, or of a change, and the inner arrays of `a[i][j]`.
4. If the array of `len` or of an index is a temporary value, the result is read, and retained if it is managed, before
   the array is released.
5. An assignment evaluates the new value, then reads the old one, stores the new one and releases the old one. For an
   element, the array is made unshared between the first two steps. A new variable has no old value.
6. An array literal, `push` and an element assignment take over the reference to the new element. `pop` moves the
   element out of the array to the caller.
7. The end of a scope releases what the scope owns: its variables, including one hidden by a second declaration of the
   same name, but no borrowed names. A `for` has a scope that owns its array, and one per iteration that owns the element.
   Nothing is released where the code cannot be reached because it already returned.
8. `return` evaluates its value, then releases what all scopes of the function own.
9. A call passes its arguments to the function, which owns them like its other variables. The caller owns the
   closure until the call returns, because the function may replace the variable that held it. If the called expression
   is a variable that is neither `mut` nor in a cell, the closure is borrowed instead: the variable holds it until its
   scope ends. A read-only import of a `mut` variable is in a cell, because its module can change it.
10. A closure owns the values and cells it captured. In the function these names are borrowed, and so is the name of a
    recursive function, which refers to the closure that was called. An imported name is borrowed from its module.
    Borrowed only means that the scope does not release it: reading and assigning follow the rules above.
11. Variables of modules and of the main program are released when the program ends.

### Objects

- **Closure:** `{count, drop, code address, captured values, captured cells}`. The object itself is the last argument of
  its code, so a recursive function needs no other object.
- **Cell:** `{count, drop, value}`. The type checker finds the variables that need one before code is generated
  (`isInCell()`), so a variable never moves. A scope releases the cell, not the value in it.
- **Array:** `{count, drop, data, length, capacity}`. A change first copies the array if its count is above 1, retains
  the managed elements of the copy, and releases the reference to the original. `drop` releases `length` managed
  elements and frees `data`; arrays of other elements have a `drop` that only frees `data`.

### Release without recursion

Releasing an object can make others unused, in chains of any length. `__release` puts such objects in a list and works
it off in a loop, so that it needs no stack.

## Testing

`./memory_test.sh` compiles every `.k` test to a native program with AddressSanitizer. Use after free and double free
always fail. Leaks fail too, except in tests with `// EXPECTED_RUNTIME_ERROR:`. A test with a cycle has a line
`// EXPECTED_LEAK` and fails if nothing leaks. Generated functions need the `sanitize_address` attribute, or reads of
freed memory are not found.

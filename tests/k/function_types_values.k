// Function values are passed, returned, captured and reassigned with their signature
// EXPECTED: 42
// EXPECTED: 9007199254740995
// EXPECTED: 6
// EXPECTED: 11
// EXPECTED: 20
// EXPECTED: 12
// EXPECTED: 10
// EXPECTED: 100
// EXPECTED: 16.000000000000000
// EXPECTED: true
// EXPECTED: 24
apply = fn(f: fn(int) -> int, x: int) => f(x);
inc = fn(n: int) => n + 1;
print apply(inc, 41);

twice = fn(f: fn(int) -> int) -> fn(int) -> int => fn(n: int) => f(f(n));
print twice(inc)(9007199254740993);

curry = fn(a: int) => fn(b: int) => fn(c: int) => a + b + c;
print curry(1)(2)(3);

mut op = fn(n: int) => n + 1;     // a mut variable takes functions of the same type
print op(10);
op = fn(n: int) => n * 2;
print op(10);

wrap = fn(n: int) => op(n) + inc(1);  // captured by value
print wrap(5);

swap = fn() mut(op) { op = fn(n: int) => n * 10; };
print op(5);
swap();                           // replaces the shared function
print op(10);

compose = fn(f: fn(float) -> float, g: fn(float) -> float) => fn(x) => f(g(x));
square = fn(x) => x * x;
print compose(square, fn(x) => x + 1)(3);

pick = fn(first: bool) { if (first) { return fn(n: int) => n > 1; } else { return fn(n: int) => false; } };
print pick(true)(5);

fold = fn(f: fn(int, int) -> int, n: int, init: int) -> int {
    if (n == 0) { return init; } else { return fold(f, n - 1, f(init, n)); }
};
print fold(fn(a: int, b: int) => a * b, 4, 1);

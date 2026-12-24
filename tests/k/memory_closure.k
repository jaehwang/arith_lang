// Closures and cells are released once, and not while they are in use (specs/memory.md)
// EXPECTED: 3
// EXPECTED: 4
// EXPECTED: 100
// EXPECTED: 7
// EXPECTED: 1
// EXPECTED: 2
// EXPECTED: 12
// EXPECTED: 5
// EXPECTED: 6
// EXPECTED: 9
// EXPECTED: 42
// EXPECTED: 0
// EXPECTED: 55
// EXPECTED: 21
// EXPECTED: 8
// EXPECTED: 30
// EXPECTED: 1
// EXPECTED: 11
// EXPECTED: 2
// EXPECTED: 15

adder = fn(n: int) -> fn(int) -> int { return fn(x: int) => x + n; };
add2 = adder(2);
print add2(1);
print adder(3)(1);          // a temporary closure
adder(9);                   // an unused result

// A function that replaces the variable it was called through
mut f = fn(n: int) => n;
f = fn(n: int) -> int { if (n > 3) { return n; } else { return f(n + 1); } };
old = f;
f = fn(n: int) => 100;
print f(1);
print old(7);

// A cell outlives the scope of its variable
counter = fn() -> fn() -> int {
    mut count = 0;
    return fn() mut(count) -> int { count = count + 1; return count; };
};
next = counter();
print next();
print next();

// Two closures and the outer scope share one cell that holds a function
mut op = fn(n: int) => n;
swap = fn(g: fn(int) -> int) mut(op) { op = g; };
use = fn(n: int) mut(op) => op(n);
swap(fn(n: int) => n * 2);
print use(6);

// The assigned function belongs to the variable and to the caller
set = fn(g: fn(int) -> int) mut(op) => op = g;
same = set(add2);
print same(3);
print op(4);

// The body of a '=>' function changes a parameter
last = fn(mut g: fn(int) -> int, h: fn(int) -> int) => g = h;
print last(add2, fn(n: int) => n * n)(3);

// A parameter in a cell, and a function that returns early from nested blocks
keep = fn(mut g: fn(int) -> int, n: int) -> fn(int) -> int {
    set_g = fn() mut(g) { g = fn(x: int) => x * 14; };
    set_g();
    if (n > 0) {
        inner = g;
        while (true) { again = inner; return again; }
        return inner;
    } else { print n; }
    return g;
};
print keep(add2, 1)(3);
keep(add2, 0);

// Nested functions capture the recursive function and its captures
base = fn(n: int) => n;
sum = fn(n: int) -> int {
    rest = fn() -> int { return sum(n - 1); };
    if (n > 0) { return base(n) + rest(); } else { return 0; }
};
print sum(10);

// Loops: a new variable and cell for each iteration
mut total = 0;
mut i = 0;
mut saved = fn() -> int { return 0; };
while (i < 6) {
    mut cell = i;
    grow = fn() mut(cell) -> int { cell = cell + 1; return cell; };
    total = total + grow();
    saved = fn() -> int { return grow() + 1; };
    i = i + 1;
}
print total;
print saved();

// A second declaration hides the first one
mut twice = fn(n: int) => n;
twice_old = twice;
mut twice = fn(n: int) => n * 10;
print twice(3);
print twice_old(1);

// A function as argument, result and capture of another one
compose = fn(a: fn(int) -> int, b: fn(int) -> int) -> fn(int) -> int { return fn(n: int) => a(b(n)); };
print compose(add2, compose(add2, add2))(5);
id = fn(g: fn(int) -> int) => g;
print id(id(add2))(0);

// The call replaces the captured variable while its closure is running
mut self = fn(n: int) => n;
add5 = 5;
self = fn(n: int) mut(self) -> int {
    self = fn(m: int) => 0;
    return n + add5;
};
print self(10);

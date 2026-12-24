// A closure in a variable that it captures with mut() is never released, but still works (specs/memory.md)
// EXPECTED_LEAK
// EXPECTED: 2
// EXPECTED: 1
// EXPECTED: 120

make = fn() -> fn(int) -> int {
    mut f = fn(n: int) => n;
    g = fn(n: int) mut(f) -> int { if (n > 1) { return n * f(n - 1); } else { return 1; } };
    f = g;
    return g;
};
fact = make();
print fact(2);
print fact(1);
print fact(5);

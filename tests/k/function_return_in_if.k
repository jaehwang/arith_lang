// return inside if branches and while bodies
// EXPECTED: 120.000000000000000
// EXPECTED: 3.000000000000000
fact = fn(n) { if (n <= 1) { return 1; } else { return n * fact(n - 1); } };
print fact(5);
first = fn(limit) { mut i = 0; while (true) { i = i + 1; if (i >= limit) { return i; } else { } } };
print first(3);

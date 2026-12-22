// Annotated parameters and results keep their type
// EXPECTED: 3
// EXPECTED: 9007199254740993
// EXPECTED: true
// EXPECTED: 1.000000000000000
// EXPECTED: false
// EXPECTED: 2
// EXPECTED: 2.000000000000000
// EXPECTED: 2432902008176640000
// EXPECTED: 7
// EXPECTED: 1
// EXPECTED: 2
// EXPECTED: 0
// EXPECTED: 5.000000000000000
inc = fn(n: int) => n + 1;
mut i = 0;
while (i < 3) { i = inc(i); }
print i;
id = fn(x: int) => x;
print id(9007199254740993);       // not representable as a double

gt = fn(a: int, b: int) => a > b;
print gt(2, 1);
gtFloat = fn(a, b) => a > b;      // no annotation: the result is float
print gtFloat(2, 1);
isPos = fn(x) -> bool { return x > 0; };
print isPos(-1);

print inc(true);                  // bool widens to int
half = fn(n: int) -> float => n;  // int widens to float
print half(2);

fact = fn(n: int) -> int { if (n <= 1) { return 1; } else { return n * fact(n - 1); } };
print fact(20);

mixed = fn(n: int) { if (n > 0) { return n; } else { return true; } };
print mixed(7);
print mixed(0);                   // bool widens to the int result

mut count = 0;
next = fn() mut(count) -> int { count = count + 1; return count; };
next();
print next();

nothing = fn(n: int) -> int { if (n > 0) { return n; } else { } };
print nothing(-1);                // a number result defaults to 0
grow = fn(mut x: float) { x = 5; return x; };
print grow(1);

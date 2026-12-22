// Parameters and results are float; captured variables keep their type
// EXPECTED: 3.000000000000000
// EXPECTED: 1.000000000000000
// EXPECTED: 9007199254740993
// EXPECTED: true
// EXPECTED: 15.000000000000000
// EXPECTED: 1
// EXPECTED: 2
// EXPECTED: false
// EXPECTED: 12.000000000000000
add = fn(a, b) => a + b;
print add(1, 2);
gt = fn(a, b) => a > b;
print gt(2, 1);

big = 9007199254740993;
flag = true;
show = fn(x) { print big; print flag; return x + int(5); };
print show(10);

mut n = 0;
mut seen = true;
tick = fn() mut(n, seen) { n = n + 1; print n; if (n == 2) { seen = false; print seen; } else { } return n; };
tick();
tick();

mut total = 0.0;
total = 10;                  // int widens to float
total = total + add(1, 1);
print total;

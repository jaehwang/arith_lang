// EXPECTED: 1
// EXPECTED: 50
// EXPECTED: 1
// EXPECTED: 9
// EXPECTED: 2
// EXPECTED: 1
// EXPECTED: 1
// EXPECTED: 3
// EXPECTED: 5
// A plain capture keeps the old value; mut() shares the variable
mut a = [1, 2];
first = fn() -> int => a[0];
a[0] = 50;
print first();

get = fn() mut(a) -> [int] { return a; };
c = get();
a[0] = 7;
print c[0];

// The result of an assignment body does not alias the variable
reset = fn() mut(a) -> [int] => a = [1, 2];
mut r = reset();
r[0] = 9;
print a[0];
print r[0];
a[1] = 8;
print r[1];

mut g = [[0]];
put = fn() mut(g) -> [int] => g[0] = [1];
mut h = put();
h[0] = 5;
print g[0][0];

// Each iteration has its own variable
mut fs: [fn() -> int] = [];
for (q in [1, 2, 3]) { push(fs, fn() -> int => q); }
print fs[0]();
print fs[2]();

// Indexes are evaluated before the array is read
mut o = [1];
grow = fn() mut(o) -> int { push(o, 2); return 1; };
o[grow()] = 5;
print o[1];

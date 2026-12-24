// Passing an array to a function must not make later changes copy it: 100000 copies would take 40 GB
// EXPECTED: 100000
// EXPECTED: 99999
size = fn(xs: [int]) -> int { return len(xs); };
mut a: [int] = [];
mut i = 0;
while (i < 100000) { push(a, size(a)); i = i + 1; }
print len(a);
print a[99999];

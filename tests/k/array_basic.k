// EXPECTED: 10
// EXPECTED: 4
// EXPECTED: 4
// EXPECTED: 10
// EXPECTED: 2
// EXPECTED: 3
// EXPECTED: 15
// EXPECTED: 1.000000000000000
// EXPECTED: 2.500000000000000
// EXPECTED: false
// EXPECTED: 2
// EXPECTED: 3
// Literals, indexing, element assignment, len, push, pop and for
mut a = [1, 2, 3];
a[0] = 10;
push(a, 4);
print a[0];
print len(a);
last = pop(a);
print last;
for (x in a) { print x; }

sum = fn(xs: [int]) -> int {
    mut s = 0;
    for (x in xs) { s = s + x; }
    return s;
};
print sum(a);

// Literals take the known element type
mut e: [float] = [];
push(e, 1);
print e[0];
f = [1, 2.5];
print f[1];
flags = [true, false];
print flags[1];
print [1, 2][1];
print len([1, 2, 3]);

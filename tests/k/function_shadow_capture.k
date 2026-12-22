// A name is local only after its declaration and only inside that block
// EXPECTED: 50
// EXPECTED: 4.000000000000000
// EXPECTED: 104.000000000000000
// EXPECTED: 3
// EXPECTED: 13.000000000000000
// EXPECTED: 8.000000000000000
// EXPECTED: 24.000000000000000
// EXPECTED: 3
k = 3;
f = fn(a) { if (a > 0) { k = 50; print k; } else { } return a + k; };
print f(1);

g = fn(a) { r = a + k; k = 100; return r + k; };
print g(1);

h = fn() { print k; mut k = k + 10; return k; };
print h();

n = fn(a) { add = fn(b) => b + k; k = 5; return add(a) + 0 * k; };
print n(5);

fact = 1;            // a local recursive function hides the outer name
w = fn(x) { fact = fn(m) { if (m <= 1) { return 1; } else { return m * fact(m - 1); } }; return fact(x); };
print w(4);
print k;             // the outer variable never changes

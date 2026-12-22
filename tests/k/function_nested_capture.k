// Nested functions use variables from any enclosing scope
// EXPECTED: 4.000000000000000
// EXPECTED: 10.000000000000000
// EXPECTED: 120.000000000000000
// EXPECTED: 15.000000000000000
// EXPECTED: true
// EXPECTED: 0.000000000000000
k = 3;
f = fn(a) { g = fn(b) => b + k; return g(a); };
print f(1);

curry = fn(a) => fn(b) => fn(c) => a + b + c + k;
g1 = curry(1);
g2 = g1(2);
print g2(4);

// recursion through a nested function
fact = fn(n) {
    rest = fn(m) => fact(m - 1);
    if (n <= 1) { return 1; } else { return n * rest(n); }
};
print fact(5);

// a parameter hides the outer variable
shadow = fn(k) { add = fn(b) => b + k; return add(10); };
print shadow(5);

// the captured type is kept through both levels
flag = true;
outer = fn() { inner = fn() { print flag; }; return inner(); };
print outer();

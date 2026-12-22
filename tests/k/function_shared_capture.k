// mut() captures share one variable between closures and the scope that declares it
// EXPECTED: 2
// EXPECTED: 10
// EXPECTED: 11.000000000000000
// EXPECTED: 7
// EXPECTED: 1.000000000000000
// EXPECTED: 2.000000000000000
// EXPECTED: 1.000000000000000
// EXPECTED: 3
// EXPECTED: 100.000000000000000
// EXPECTED: 200.000000000000000
// EXPECTED: 6.000000000000000
mut c = 0;
inc = fn() mut(c) { c = c + 1; return c; };
inc();
inc();
print c;             // the outer scope sees the closure's changes
c = 10;
print c;
print inc();         // the closure sees the outer change

mut shared = 5;      // two closures, one variable
up = fn() mut(shared) { shared = shared + 1; return shared; };
up2 = fn() mut(shared) { shared = shared + 1; return shared; };
up();
up2();
print shared;

make = fn() { mut n = 0; return fn() mut(n) { n = n + 1; return n; }; };
a = make();          // each call creates its own variable
b = make();
print a();
print a();
print b();

mut deep = 0;        // through two levels
outer = fn() mut(deep) { inner = fn() mut(deep) { deep = deep + 1; return deep; }; inner(); return inner(); };
outer();
deep = deep + 1;
print deep;

mut first = fn() => 0;
mut second = fn() => 0;
mut i = 0;
while (i < 2) {      // each iteration declares its own variable
    i = i + 1;
    mut v = i;
    get = fn() mut(v) { v = v * 100; return v; };
    if (i == 1) { first = get; } else { second = get; }
}
print first();
print second();

twice = fn(mut x) { dbl = fn() mut(x) { x = x * 2; return x; }; dbl(); return x; };
print twice(3);

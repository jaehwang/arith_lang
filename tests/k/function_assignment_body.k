// EXPECTED: a
// EXPECTED: a
// EXPECTED: 2.000000000000000
// EXPECTED: 7
mut s = "x";
set_s = fn() mut(s) => s = "a";
print "%s\n", set_s();
print "%s\n", s;
mut d = 1.5;
set_d = fn(a: int) mut(d) => d = a;
print set_d(2);
mut c = 0;
set_c = fn(n: int) mut(c) => c = n;
print set_c(7);

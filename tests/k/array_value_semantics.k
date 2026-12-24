// EXPECTED: 1
// EXPECTED: 9
// EXPECTED: 5
// EXPECTED: 7
// EXPECTED: 99
// EXPECTED: 2
// EXPECTED: 1
// EXPECTED: 2
// EXPECTED: 1
// Changing one variable never changes another
mut a = [1, 2];
b = a;
a[0] = 9;
print b[0];
print a[0];

change = fn(mut p: [int]) -> [int] { p[0] = 99; push(p, 1); return p; };
mut c = [5];
c[0] = 7;
kept = [5];
print kept[0];
d = change(c);
print c[0];
print d[0];
print len(d);
print len(c);

// The loop uses the array as it was at the start
mut o = [1];
for (v in o) { push(o, v); }
print len(o);
print o[0];

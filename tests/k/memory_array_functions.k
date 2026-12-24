// Arrays that pass through functions. ./memory_test.sh checks that each is released exactly once.

// Parameters, also unused and changed ones, and results
total = fn(a: [int]) -> int { mut sum = 0; for (x in a) { sum = sum + x; } return sum; };
unused = fn(a: [int]) -> int { return 1; };
with = fn(mut a: [int], v: int) => a = [v, len(a)];
same = fn(a: [[int]]) => a[0];
mut a = [1, 2, 3];
print total(a);               // EXPECTED: 6
print total([4, 5]);          // EXPECTED: 9
print unused([1]);            // EXPECTED: 1
with(a, 1);
a = with(a, 8);
print a[1];                   // EXPECTED: 3
print same([a, [1]])[0];      // EXPECTED: 8

// return leaves loops, blocks and their arrays
find = fn(n: int) -> [[int]] {
  before = [n];
  for (i in [[n], [n + 1]]) {
    for (j in [i, i]) {
      if (j[0] == n + 1) { found = [i, j, before]; return found; } else { }
    }
  }
  return [[0]];
};
print len(find(1));           // EXPECTED: 3
print find(4)[1][0];          // EXPECTED: 5

// A captured name and a new variable with the same name in one scope
old = [1];
hide = fn() => old = [old[0], 2];
print len(hide());            // EXPECTED: 2
print len(old);               // EXPECTED: 1

// Shared variables outlive their scope, and their changes release the old array
make = fn() -> fn() -> int { mut n = [0]; return fn() mut(n) -> int { push(n, 1); return len(n); }; };
next = make();
next();
print next();                 // EXPECTED: 3
param = fn(mut p: [int]) -> fn() -> [int] { return fn() mut(p) -> [int] => p = [p[0] + 1]; };
step = param([5]);
step();
print step()[0];              // EXPECTED: 7
early = fn(leave: bool) -> int { mut s = [1]; if (leave) { return s[0]; } else { } f = fn() mut(s) -> int => push(s, 2); return f(); };
print early(true);            // EXPECTED: 1
print early(false);           // EXPECTED: 2

// The function replaces the variable while the new value is evaluated
mut v = [1];
reset = fn() mut(v) -> [int] { v = [2]; return [3]; };
v = reset();
print v[0];                   // EXPECTED: 3
mut w = [[1]];
clear = fn() mut(w) -> [int] { w = [[2], [3]]; return [4]; };
w[0] = clear();
print w[0][0];                // EXPECTED: 4
print len(w);                 // EXPECTED: 2

// The result of an assignment as function body belongs to the variable and to the caller
put = fn() mut(w) => w[1] = [5, 6];
put();
r = put();
w[1][0] = 0;
print r[0];                   // EXPECTED: 5
print len(put());             // EXPECTED: 2

// Functions as elements
mut fs = [fn(n: int) => n + 1];
push(fs, fn(n: int) => n * total(a));
fs[0] = fs[1];
gs = fs;
print pop(fs)(2);             // EXPECTED: 22
print gs[1](1);               // EXPECTED: 11

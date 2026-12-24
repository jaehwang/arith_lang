// Arrays that nothing refers to any more. ./memory_test.sh checks that each is released exactly once.

// Temporary arrays: a statement, the base of an index, the argument of len
[1, 2, 3];
[[1], [2]];
print [4, 5][1];              // EXPECTED: 5
print [[1], [2, 3]][1][0];    // EXPECTED: 2
print len([1, 2]);            // EXPECTED: 2
print len([[1, 2, 3]][0]);    // EXPECTED: 3
print ["a\n", "b\n"][1];      // EXPECTED: b

// Assignment, also to itself, and a second declaration of the same name
mut a = [1];
a = [2, 3];
a = a;
b = a;
a[0] = 9;
print b[0];                   // EXPECTED: 2
mut a = [a[0], 7];
print a[0];                   // EXPECTED: 9

// Scopes that end: blocks and loop iterations
mut i = 0;
while (i < 3) {
  row = [i, i];
  mut copy = row;
  push(copy, len(row));
  if (i == 1) { inner = copy; print len(inner); } else { }   // EXPECTED: 3
  i = i + 1;
}

// for over a variable that changes, over a temporary array and over nested arrays
for (x in a) { a = [x]; push(a, x); }
print len(a);                 // EXPECTED: 2
for (x in [1, 2]) { mut x = [x]; push(x, 1); }
for (row in [[1], [2, 3]]) { for (x in row) { a = row; } }
print a[1];                   // EXPECTED: 3

// Growing and shrinking
mut empty: [int] = [];
for (x in [1, 2, 3, 4, 5, 6]) { push(empty, x); }
print pop(empty);             // EXPECTED: 6
print len(empty);             // EXPECTED: 5

// Ownership of inner arrays. ./memory_test.sh checks that each is released exactly once.

mut g = [[1], [2]];
g[0] = [3, 4];                // releases [1]
g[1] = g[0];
g[0] = g[0];
g[0][0] = 9;                  // copies the inner array, which g[1] also holds
print g[1][0];                // EXPECTED: 3

// A copy of the outer array shares the inner ones until they change
h = g;
push(g, [5]);
push(g[2], 6);
g[0][1] = 8;
print h[0][1];                // EXPECTED: 4
print len(h);                 // EXPECTED: 2
print len(g[2]);              // EXPECTED: 2

// pop moves the element out; as a statement it is released
last = pop(g);
print last[1];                // EXPECTED: 6
pop(g);
push(g, last);
push(g, g[0]);
print g[2][0];                // EXPECTED: 9
print pop(g)[1];              // EXPECTED: 8
print len(pop(g));            // EXPECTED: 2
print len(g);                 // EXPECTED: 1
print len(h[1]);              // EXPECTED: 2

// pop from an array that is shared
mut p = h;
pop(p);
pop(p);
print len(h);                 // EXPECTED: 2

mut cube = [[[1]], [[2], [3]]];
c = cube[1];
cube[1][0][0] = 7;
cube[0] = c;
cube[0][1] = [4, 5];
print c[0][0];                // EXPECTED: 2
print c[1][0];                // EXPECTED: 3
print cube[1][0][0];          // EXPECTED: 7
for (plane in cube) { for (row in plane) { cube[0] = [row]; } }
print cube[0][0][0];          // EXPECTED: 3

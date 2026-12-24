// EXPECTED: 9
// EXPECTED: 2
// EXPECTED: 1
// EXPECTED: 2
// EXPECTED: 3
// EXPECTED: 1
// EXPECTED: 5
// EXPECTED: 3
// Nested arrays are values too
mut grid = [[1, 2], [3, 4]];
copy = grid;
grid[0][1] = 9;
print grid[0][1];
print copy[0][1];

mut row = [1];
mut m = [row, row];
row[0] = 2;
m[0][0] = 3;
print m[1][0];
print row[0];
print m[0][0];

mut inner = grid[1];
inner[0] = 0;
push(grid[0], 5);
print copy[0][0];
print grid[0][2];
print grid[1][0];

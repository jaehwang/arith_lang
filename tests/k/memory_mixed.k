// Arrays, closures and cells that hold each other
// EXPECTED: 6
// EXPECTED: 11
// EXPECTED: 3
// EXPECTED: 1
// EXPECTED: 2
// EXPECTED: 7
// EXPECTED: 5
// EXPECTED: 40
make = fn(xs: [int]) -> fn(int) -> int {
    mut total = 0;
    for (x in xs) { total = total + x; }
    return fn(n: int) mut(total) -> int { total = total + n; return total; };
};
mut fs = [make([1, 2, 3]), make([10])];
gs = fs;
print fs[0](0);
print gs[1](1);

// The copy shares the closures, and replacing one leaves the other array alone
fs[1] = fn(n: int) => n * 3;
print fs[1](1);

// A return leaves two loops
find = fn(rows: [[int]], wanted: int) -> [int] {
    for (row in rows) {
        for (x in row) { if (x == wanted) { return row; } else { } }
    }
    return [];
};
row = find([[5], [1, 2], [3]], 2);
print row[0];
print len(row);

// The called function replaces the variable that holds it
mut step = fn(n: int) => n;
step = fn(n: int) mut(step) -> int { keep = [n]; step = fn(m: int) => m + 4; return keep[0]; };
print step(7);
print step(1);

// Discarded results
mut grid = [[1], [2]];
pop(grid);
find(grid, 1);
make([4]);
mut i = 0;
while (i < 40) { push(grid[0], len([i, i])); i = i + 1; }
print len(grid[0]) - 1;

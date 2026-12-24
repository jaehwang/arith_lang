// EXPECTED: 1
// EXPECTED: 3
// EXPECTED: 5
// EXPECTED: 9
// EXPECTED: 5
// EXPECTED: kimlee
// A function returns the changed array
sort = fn(mut a: [int]) -> [int] {
    mut i = 1;
    while (i < len(a)) {
        mut j = i;
        while (j > 0) {
            if (a[j - 1] > a[j]) {
                t = a[j];
                a[j] = a[j - 1];
                a[j - 1] = t;
                j = j - 1;
            } else { j = 0; }
        }
        i = i + 1;
    }
    return a;
};
u = [5, 3, 9, 1];
for (v in sort(u)) { print v; }
print u[0];
for (n in ["kim", "lee"]) { print n; }

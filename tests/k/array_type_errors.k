// EXPECTED: array_type_errors.k:12:9: error: cannot infer the element type of an empty array
// EXPECTED: array_type_errors.k:13:5: error: array elements have different types
// EXPECTED: array_type_errors.k:14:16: error: mismatched types in array element 2
// EXPECTED: array_type_errors.k:17:8: error: array index must be an int
// EXPECTED: array_type_errors.k:18:1: error: cannot print an array
// EXPECTED: array_type_errors.k:19:7: error: array cannot be used in binary operation (left operand)
// EXPECTED: array_type_errors.k:20:1: error: 'for' needs an array, found int
// EXPECTED: array_type_errors.k:22:10: error: mismatched types in argument 1
// EXPECTED: 8 errors found
// Uses of a broken variable cause no more errors

mut e = [];
m = [1, "x"];
mut t: [int] = [1, 2.5];
push(e, 1);
a = [1, 2];
print a[0.5];
print a;
b = a + 1;
for (x in 3) { print x + 1; }
first = fn(v: [float]) => v[0];
c = first(a);

// EXPECTED_RUNTIME_ERROR: array_index_error.k:6:8: error: index 3 is out of range for an array of length 3
// EXPECTED: 1
// The output before the error is kept
a = [1, 2, 3];
print a[0];
print a[len(a)];
print a[1];

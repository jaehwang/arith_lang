// EXPECTED: tests/k/test_capture_name_error.k:5:15: error: captured variable 'c' has the same name as a parameter or another capture
// EXPECTED: f = fn(c) mut(c) { return c; };
// EXPECTED:               ^
mut c = 0;
f = fn(c) mut(c) { return c; };

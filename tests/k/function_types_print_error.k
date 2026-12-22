// EXPECTED: tests/k/function_types_print_error.k:4:1: error: cannot print a function
// EXPECTED: help: call it to print its result
make = fn(a) => fn(b) => a + b;
print make(1);

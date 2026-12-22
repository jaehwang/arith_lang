// EXPECTED: tests/k/function_types_call_float_error.k:4:8: error: cannot call a value of type float
// used to crash at run time
x = 3.0;
print x(1);

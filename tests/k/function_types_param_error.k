// EXPECTED: tests/k/function_types_param_error.k:3:22: error: cannot call a value of type float
// EXPECTED: help: annotate the parameter with a function type: 'f: fn(float) -> float'
apply = fn(f, x) => f(x);

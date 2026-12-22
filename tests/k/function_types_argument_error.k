// EXPECTED: tests/k/function_types_argument_error.k:4:12: error: mismatched types in argument 1
// EXPECTED: help: expected fn(float) -> float, found fn(float, float) -> float
apply = fn(f: fn(float) -> float) => f(1);
print apply(fn(a, b) => a + b);

// EXPECTED: tests/k/function_types_mutation_error.k:5:14: error: mismatched types
// EXPECTED: help: expected fn(float) -> float, found fn(float, float) -> float
// the branch used to change how many arguments f takes
mut f = fn(a) => a;
if (0 > 1) { f = fn(a, b) => a + b; } else { }
print f(1, 2);

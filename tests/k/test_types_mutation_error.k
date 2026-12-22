// EXPECTED: tests/k/test_types_mutation_error.k:6:1: error: mismatched types
// EXPECTED: x = x + 0.5;
// EXPECTED: note: expected due to first assignment: tests/k/test_types_mutation_error.k:5:5
// EXPECTED: help: expected int, found float; convert with 'int(...)' or declare 'x' as float
mut x = 0;
x = x + 0.5;

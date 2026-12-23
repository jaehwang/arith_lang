// EXPECTED: test_assignment_in_expression_error.k:9:8: error: assignment is not allowed inside an expression
// EXPECTED: help: use '==' to compare, or assign in a separate statement
// EXPECTED: test_assignment_in_expression_error.k:10:7: error: assignment is not allowed inside an expression
// EXPECTED: test_assignment_in_expression_error.k:11:7: error: assignment is not allowed inside an expression
// EXPECTED: 3 errors found

x = 1;
mut z = 2;
y = (x = 3) * 2;
if (z = 3) { print z; } else { print x; }
a = z = 4;
print x;

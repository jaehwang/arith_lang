// EXPECTED: array_syntax_errors.k:9:11: error: Trailing comma in array literal
// EXPECTED: array_syntax_errors.k:10:8: error: Expected ']' after index
// EXPECTED: array_syntax_errors.k:11:2: error: only 'mut' declarations can have a type
// EXPECTED: array_syntax_errors.k:12:8: error: Expected 'in' after loop variable
// EXPECTED: array_syntax_errors.k:13:10: error: assignment is not allowed inside an expression
// EXPECTED: 5 errors found
// Each mistake is one error, and parsing continues after it

a = [1, 2,];
b = a[0;
c: [int] = [];
for (i = 0; i < 3; i = i + 1) { print i; }
d = a[0] = 1;

// EXPECTED: test_multiple_syntax_errors.k:9:5: error: Unknown token when expecting an expression
// EXPECTED: test_multiple_syntax_errors.k:11:9: error: Expected ')'
// EXPECTED: test_multiple_syntax_errors.k:14:8: error: Expected ';' after print statement
// EXPECTED: test_multiple_syntax_errors.k:15:7: error: Unknown character: %
// EXPECTED: 4 errors found

// Each mistake is reported once, also inside a function body

a = ;
f = fn(x) {
  y = (x;
  return y;
};
print a
b = 3 % 2;
print f(b);

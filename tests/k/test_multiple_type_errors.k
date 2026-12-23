// EXPECTED: test_multiple_type_errors.k:7:5: error: cannot find value 'missing' in this scope
// EXPECTED: test_multiple_type_errors.k:11:9: error: String literal cannot be used in binary operation (right operand)
// EXPECTED: 2 errors found

// Uses of a, f and c cause no errors of their own

a = missing;
b = 1;
print a + b;
f = fn(x) {
  c = x + "s";
  return c;
};
print f(a);

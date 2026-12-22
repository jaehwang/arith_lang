// Explicit conversions
// EXPECTED: 3
// EXPECTED: -3
// EXPECTED: 3
// EXPECTED: 1
// EXPECTED: 7.000000000000000
// EXPECTED: 1.000000000000000
// EXPECTED: true
// EXPECTED: false
// EXPECTED: 9223372036854775807
// EXPECTED: 0
print int(3.9);
print int(-3.9);
print int(7 / 2);
print int(true);
print float(7);
print float(true);
print bool(0.1);
print bool(0);
print int(1 / 0);            // infinity saturates
print int(0 / 0);            // NaN becomes 0

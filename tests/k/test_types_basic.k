// Int, Float and Bool literals, operators and output
// EXPECTED: 9007199254740993
// EXPECTED: 0.500000000000000
// EXPECTED: 3.500000000000000
// EXPECTED: 0.000010000000000
// EXPECTED: true
// EXPECTED: false
// EXPECTED: true
// EXPECTED: 2
// EXPECTED: -1
// EXPECTED: truthy
// EXPECTED: 7 7.00 1 3
print 9007199254740992 + 1;  // not representable as a double
print 1 / 2;                 // '/' is always float
print 1 + 2.5;
print 1e-5;
print 3 > 2.5;
print false;
print true == 1;
print true + true;
print -true;
if (0.5) { print "truthy\n"; } else { print "falsy\n"; }
print "%d %.2f %d %d\n", 7, 7, true, 3.9;

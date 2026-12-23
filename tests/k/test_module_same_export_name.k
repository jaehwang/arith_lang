// EXPECTED: 1
// EXPECTED: 2
// EXPECTED: 10
// EXPECTED: 2
import { mut v as x } from "modules/first";
import { v as y } from "modules/second";
print x;
print y;
x = 10;
print x;
print y;

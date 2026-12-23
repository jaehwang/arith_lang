// EXPECTED: 16
// EXPECTED: 5
// EXPECTED: 7
// EXPECTED: 101
import { compute, next_hidden } from "modules/private";
secret = 5;
mut hidden = 7;
helper = 1;
print compute(3);
print secret;
print hidden;
print next_hidden();

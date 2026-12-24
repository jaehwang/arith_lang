// EXPECTED: array_mutability_errors.k:15:1: error: cannot change immutable variable 'a'
// EXPECTED: array_mutability_errors.k:16:28: error: cannot change immutable parameter 'p'
// EXPECTED: array_mutability_errors.k:17:17: error: cannot change 'm' from inside a function
// EXPECTED: help: add 'mut(m)' after the parameter list to modify it
// EXPECTED: array_mutability_errors.k:18:23: error: cannot change loop variable 'row'
// EXPECTED: array_mutability_errors.k:19:5: error: 'push' needs a variable or an element of one
// EXPECTED: array_mutability_errors.k:20:6: error: cannot change read-only import 'shared'
// EXPECTED: help: import it as mutable: 'mut shared'
// EXPECTED: array_mutability_errors.k:21:1: error: cannot assign to read-only import 'shared'
// EXPECTED: 7 errors found

import { shared } from "modules/array_state";
a = [1, 2];
mut m = [[1]];
a[0] = 5;
f = fn(p: [int]) { x = pop(p); };
g = fn() { push(m[0], 2); };
for (row in m) { push(row, 1); }
push([1], 2);
push(shared, 3);
shared = [];

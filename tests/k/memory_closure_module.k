// Functions and cells of a module live until the program ends (specs/memory.md)
// EXPECTED: 11
// EXPECTED: 6
// EXPECTED: 17
// EXPECTED: 9

import { mut op, run } from "modules/memory_ops";
import { twice, op as same_op } from "modules/memory_reexport";
print run(5);
print twice(3);
set = fn(g: fn(int) -> int) mut(op) { op = g; };
set(fn(n: int) => twice(n) + 5);
print run(5);
print same_op(2);

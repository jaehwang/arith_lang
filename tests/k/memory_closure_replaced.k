// The called closure stays alive if the call replaces the variable that held it (specs/memory.md, rule 9)
// EXPECTED: 15
// EXPECTED: 0
// EXPECTED: 7
// EXPECTED: 300
// EXPECTED: 15
// EXPECTED: 0
// EXPECTED: 17
// EXPECTED: 0
// EXPECTED: 5
// EXPECTED: 200

import { current, replace, install } from "modules/memory_replace";
import { mut current as writable } from "modules/memory_replace";

// A mut variable that the function itself replaces
base = 5;
mut f = fn(n: int) => n;
f = fn(n: int) mut(f) -> int { f = fn(m: int) => 0; return n + base; };
print f(10);
print f(10);

// The argument replaces the variable after the function was chosen
mut g = fn(n: int) => n + base;
swap = fn() mut(g) -> int { g = fn(n: int) => n * 100; return 2; };
print g(swap());
print g(3);

// A read-only import is changed by its module, during the call
install();
print current(10);
print current(10);

// The same through a mutable import
writable = fn(n: int) mut(writable) -> int { writable = fn(m: int) => 0; return n + base + 2; };
print writable(10);
print current(10);

// The argument replaces it through the module; the called closure still reads its capture
writable = fn(n: int) => n + base;
print current(replace());
print current(2);

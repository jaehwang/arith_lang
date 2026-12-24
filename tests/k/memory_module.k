// EXPECTED: 2
// EXPECTED: 15
// EXPECTED: 15
import { handlers, current, add } from "modules/memory_shared";
base = [10];
add(fn(n: int) => n + base[0]);
print len(handlers);
print handlers[1](5);
print current(5);

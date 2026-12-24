// EXPECTED: 2
// EXPECTED: 1
// EXPECTED: 8
// EXPECTED: 3
// An import is the same variable; a copy of it is not
import { mut items, add } from "modules/array_shared";
before = items;
add(2);
print len(items);
print len(before);
items[0] = 8;
print items[0];
add(3);
print len(items);

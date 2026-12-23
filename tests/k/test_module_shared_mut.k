// EXPECTED: 1
// EXPECTED: 1
// EXPECTED: 3
// EXPECTED: 3
// EXPECTED: 10
// EXPECTED: 11
// EXPECTED: 16
// EXPECTED: 17
import { mut count, bump } from "modules/state";
import { count as view } from "modules/state";
import { bump_twice } from "modules/state_user";
print bump();
print count;
print bump_twice();
print view;
count = 10;
print view;
print bump();
add = fn(n: int) mut(count) -> int { count = count + n; return count; };
print add(5);
bump();
print view;

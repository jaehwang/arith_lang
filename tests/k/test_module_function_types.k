// EXPECTED: 2
// EXPECTED: 9007199254740993
import { inc, apply as run } from "typed_math";
print inc(1);
print run(inc, 9007199254740992);

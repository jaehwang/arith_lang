// EXPECTED: 8
// EXPECTED: 5
// EXPECTED: 11
import { twice, origin, next } from "modules/reexport";
print twice(4);
print origin;
print next;

// EXPECTED: test_module_namespace_error.k:3:8: error: namespace imports are not supported yet
// EXPECTED: help: import the names you need: 'import { name } from "module"'
import * as math from "math";
print math.PI;

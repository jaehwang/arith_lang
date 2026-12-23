// EXPECTED: test_module_private_error.k:4:7: error: cannot find value 'secret' in this scope
import { compute } from "modules/private";
print compute(1);
print secret;

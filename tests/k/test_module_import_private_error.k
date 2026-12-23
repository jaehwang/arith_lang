// EXPECTED: test_module_import_private_error.k:2:10: error: 'secret' is not exported by module 'modules/private'
import { secret } from "modules/private";
print secret;

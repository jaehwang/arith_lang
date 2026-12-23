// EXPECTED: test_module_missing_export_error.k:2:10: error: 'nope' is not exported by module 'modules/private'
import { nope } from "modules/private";
print 1;

import { twice, base as start } from "list_export";
export { twice, start as origin };
export next = twice(start) + 1;

// Shares state.k with every other module that imports it
import { bump } from "state";
export bump_twice = fn() -> int { bump(); return bump(); };

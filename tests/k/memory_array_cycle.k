// The array holds a function that captures the variable with the array, so it is never released
// EXPECTED_LEAK
mut fs = [fn() -> int { return 0; }];
push(fs, fn() mut(fs) -> int { return len(fs); });
print fs[1]();                // EXPECTED: 2

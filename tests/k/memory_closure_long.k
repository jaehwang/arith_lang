// A long chain of closures is released without recursion, and unused ones as soon as they are replaced
// EXPECTED: 200000
// EXPECTED: 7

mut chain = fn() -> int { return 7; };
mut i = 0;
while (i < 200000) {
    previous = chain;
    chain = fn() -> int { if (i < 0) { return previous(); } else { return 7; } };
    i = i + 1;
}
print i;
print chain();

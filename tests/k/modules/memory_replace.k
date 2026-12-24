// Exported functions that replace the exported variable
base = 5;
export mut current = fn(n: int) => n;
export replace = fn() mut(current) -> int { current = fn(n: int) => n * 100; return 0; };
export install = fn() mut(current) -> int {
    current = fn(n: int) mut(current) -> int {
        current = fn(m: int) => 0;      // the last reference except for the one of the call
        return n + base;
    };
    return 0;
};

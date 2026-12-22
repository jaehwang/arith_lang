export inc = fn(n: int) -> int => n + 1;
export apply = fn(f: fn(int) -> int, n: int) => f(n);

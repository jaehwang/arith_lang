export mut handlers = [fn(n: int) => n];
export mut current = fn(n: int) => n;
export add = fn(f: fn(int) -> int) mut(handlers, current) { push(handlers, f); current = f; };

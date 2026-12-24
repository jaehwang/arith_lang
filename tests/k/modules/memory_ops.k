mut calls = 0;
export mut op = fn(n: int) => n;
export run = fn(n: int) mut(op, calls) -> int { calls = calls + 1; return op(n) + calls; };
export double = fn(n: int) => n * 2;

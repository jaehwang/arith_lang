// Private names stay private, but exported functions can use them
secret = 10;
mut hidden = 100;
helper = fn(x: int) => x * 2;
export compute = fn(x: int) => helper(x) + secret;
export next_hidden = fn() mut(hidden) -> int { hidden = hidden + 1; return hidden; };

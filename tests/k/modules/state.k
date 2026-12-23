export mut count = 0;
export bump = fn() mut(count) -> int { count = count + 1; return count; };

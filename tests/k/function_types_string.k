// Strings as parameters, results and captures; %s takes any string value
// EXPECTED: Hello, Kim!
// EXPECTED: big small
// EXPECTED: [x] [done]
// EXPECTED: tick tock tick
// EXPECTED: 100%d
// EXPECTED: down 2 down 1 liftoff
greet = fn(name: string, mark: string) { print "Hello, %s%s\n", name, mark; };
greet("Kim", "!");

size = fn(n: int) -> string { if (n > 10) { return "big"; } else { return "small"; } };
print size(11);
print " ";
print size(1);
print "\n";

show = fn(f: fn(string) -> string, s: string) { print "[%s]", f(s); };
show(fn(s: string) => s, "x");
result = "done";
print " ";
show(fn(s: string) => result, "ignored");
print "\n";

mut word = "tock";
mut on = false;
next = fn() mut(word, on) {
    if (on) { word = "tock"; on = false; } else { word = "tick"; on = true; }
    return word;
};
print "%s ", next();
print "%s ", next();
print next();
print "\n";

raw = fn(s: string) => s;
print raw("100%d\n");             // not used as a format string

count = fn(n: int) -> string {
    if (n == 0) { return "liftoff"; } else { print "down %d ", n; return count(n - 1); }
};
print count(2);

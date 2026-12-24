#include <gtest/gtest.h>
#include "../include/array_ast.h"
#include "../include/function_ast.h"
#include "../include/lexer.h"
#include "../include/parser.h"
#include "../include/type_check.h"
#include <memory>
#include <string>
#include <vector>

// Array syntax, type rules and capture analysis (specs/arrays.md)

static std::unique_ptr<ProgramAST> parse(const std::string& src) {
    Lexer lexer(src, "t.k");
    Parser parser(lexer);
    return parser.parseProgram();
}

static std::unique_ptr<ProgramAST> check(const std::string& src) {
    auto program = parse(src);
    typeCheck(program.get(), "t.k");
    return program;
}

// All errors as "line:col message", one per line; empty if there are none
static std::string errorsOf(const std::string& src) {
    std::string text;
    try {
        check(src);
    } catch (const ParseErrors& e) {
        for (const auto& error : e.all()) {
            text += std::to_string(error.loc.line) + ":" + std::to_string(error.loc.column) + " " + error.what() + "\n";
        }
    }
    return text;
}

static size_t countErrors(const std::string& src) {
    try {
        check(src);
    } catch (const ParseErrors& e) {
        return e.all().size();
    }
    return 0;
}

#define EXPECT_ACCEPTS(src) EXPECT_EQ(errorsOf(src), "") << src
#define EXPECT_REJECTS(src, text) \
    EXPECT_NE(errorsOf(src).find(text), std::string::npos) << src << "\n" << errorsOf(src); \
    EXPECT_EQ(countErrors(src), 1u) << src << "\n" << errorsOf(src)

template <typename Node>
static Node* statement(const ProgramAST& program, size_t i) {
    return dynamic_cast<Node*>(program.getStatements().at(i).get());
}

// Type of the variable that the last statement assigns
static std::string lastType(const std::string& src) {
    try {
        auto program = check(src);
        auto* assign = statement<AssignmentExprAST>(*program, program->getStatements().size() - 1);
        if (!assign || !assign->getVariableType()) return "no type";
        return assign->getVariableType()->toString();
    } catch (const ParseError& e) {
        return e.what();
    }
}

// --- Lexer and parser ---

TEST(ArrayLexer, ReadsNewTokens) {
    Lexer lexer("[ ] for in fortune index", "t.k");
    for (TokenType type : {TOK_LBRACKET, TOK_RBRACKET, TOK_FOR, TOK_IN, TOK_IDENTIFIER, TOK_IDENTIFIER, TOK_EOF}) {
        EXPECT_EQ(lexer.getNextToken().type, type);
    }
}

TEST(ArrayParser, ReadsLiterals) {
    auto program = parse("[]; [1, 2 + 3, [4]];");
    auto* empty = statement<ArrayLiteralAST>(*program, 0);
    ASSERT_NE(empty, nullptr);
    EXPECT_TRUE(empty->getElements().empty());
    auto* literal = statement<ArrayLiteralAST>(*program, 1);
    ASSERT_NE(literal, nullptr);
    ASSERT_EQ(literal->getElements().size(), 3u);
    EXPECT_NE(dynamic_cast<BinaryExprAST*>(literal->getElements()[1].get()), nullptr);
    EXPECT_NE(dynamic_cast<ArrayLiteralAST*>(literal->getElements()[2].get()), nullptr);
    EXPECT_EQ(literal->getLiteralLocation().column, 5);
}

TEST(ArrayParser, IndexesAndCallsCanBeMixed) {
    auto program = parse("f(1)[2](3);");
    auto* call = statement<FunctionCallAST>(*program, 0);
    ASSERT_NE(call, nullptr);
    auto* index = dynamic_cast<IndexExprAST*>(call->getCallee());
    ASSERT_NE(index, nullptr);
    EXPECT_EQ(index->getIndexLocation().column, 5);
    EXPECT_NE(dynamic_cast<FunctionCallAST*>(index->getArray()), nullptr);
}

TEST(ArrayParser, IndexBindsTighterThanOperators) {
    auto program = parse("-a[0] * b[1];");
    auto* product = statement<BinaryExprAST>(*program, 0);
    ASSERT_NE(product, nullptr);
    auto* minus = dynamic_cast<UnaryExprAST*>(product->getLHS());
    ASSERT_NE(minus, nullptr);
    EXPECT_NE(dynamic_cast<IndexExprAST*>(minus->getOperand()), nullptr);
}

TEST(ArrayParser, ReadsElementAssignment) {
    auto program = parse("  grid[1][2] = 3; f = fn() mut(a) => a[0] = 1;");
    auto* assign = statement<IndexAssignExprAST>(*program, 0);
    ASSERT_NE(assign, nullptr);
    EXPECT_EQ(assign->getNameLocation().column, 3);
    EXPECT_EQ(assign->getTarget()->getIndexLocation().column, 10);
    EXPECT_NE(dynamic_cast<IndexExprAST*>(assign->getTarget()->getArray()), nullptr);
    EXPECT_NE(dynamic_cast<IntExprAST*>(assign->getValue()), nullptr);

    auto* fn = dynamic_cast<FunctionLiteralAST*>(statement<AssignmentExprAST>(*program, 1)->getValue());
    ASSERT_NE(fn, nullptr);
    EXPECT_NE(dynamic_cast<IndexAssignExprAST*>(fn->getBody()), nullptr);
}

TEST(ArrayParser, ReadsForAndTypes) {
    auto program = parse("for (x in [1, 2]) { print x; }\nmut a: [[fn(int) -> [int]]] = [];\nmut b = 1;");
    auto* loop = statement<ForStmtAST>(*program, 0);
    ASSERT_NE(loop, nullptr);
    EXPECT_EQ(loop->getVarName(), "x");
    EXPECT_EQ(loop->getVarLocation().column, 6);
    EXPECT_EQ(loop->getForLocation().column, 1);
    EXPECT_NE(dynamic_cast<BlockAST*>(loop->getBody()), nullptr);
    auto* typed = statement<AssignmentExprAST>(*program, 1);
    ASSERT_TRUE(typed->getDeclaredType().has_value());
    EXPECT_EQ(typed->getDeclaredType()->toString(), "[[fn(int) -> [int]]]");
    EXPECT_FALSE(statement<AssignmentExprAST>(*program, 2)->getDeclaredType().has_value());
}

TEST(ArrayParser, ReportsSyntaxErrors) {
    EXPECT_REJECTS("a = [1, 2,];", "1:11 Trailing comma in array literal");
    EXPECT_REJECTS("a = [1 2];", "1:8 Expected ',' or ']' in array literal");
    EXPECT_REJECTS("a = [1, 2;\nb = 1;", "1:10 Expected ',' or ']' in array literal");
    EXPECT_REJECTS("a = [1", "Expected ',' or ']' in array literal");
    EXPECT_REJECTS("a = [,];", "expecting an expression");
    EXPECT_REJECTS("a = b[];", "expecting an expression");
    EXPECT_REJECTS("a = b[1;", "1:8 Expected ']' after index");
    EXPECT_REJECTS("f = fn(a: [int) => a;", "Expected ']' after element type");
    EXPECT_REJECTS("f = fn(a: []) => a;", "Expected a type");
    EXPECT_REJECTS("a: [int] = [];", "1:2 only 'mut' declarations can have a type");
    EXPECT_REJECTS("mut a: = 1;", "Expected a type");
    EXPECT_REJECTS("mut a: int;", "Expected '=' after variable name");
    EXPECT_REJECTS("f()[0] = 1;", "Invalid assignment target");
    EXPECT_REJECTS("-a[0] = 1;", "Invalid assignment target");
    EXPECT_REJECTS("x = a[0] = 1;", "1:10 assignment is not allowed inside an expression");
    EXPECT_REJECTS("a[b = 1] = 2;", "1:5 assignment is not allowed inside an expression");
    EXPECT_REJECTS("export a[0] = 1;", "Expected a variable declaration");
    EXPECT_REJECTS("in = 1;", "expecting an expression");
    EXPECT_REJECTS("mut in = 1;", "Expected variable name after 'mut'");
}

TEST(ArrayParser, ReportsForErrorsOnce) {
    EXPECT_REJECTS("for x in [1] { print x; }\nprint 1;", "1:5 Expected '(' after 'for'");
    EXPECT_REJECTS("for (1 in [1]) { print 1; }\nprint 1;", "1:6 Expected variable name after 'for ('");
    EXPECT_REJECTS("for (x of [1]) { print x; }\nprint 1;", "1:8 Expected 'in' after loop variable");
    EXPECT_REJECTS("for (x in [1] { print x; }\nprint 1;", "1:15 Expected ')' after the array of 'for'");
    EXPECT_REJECTS("for (x in [1]) print x;", "1:16 Expected '{'");
    EXPECT_REJECTS("for (i = 0; i < 3; i = i + 1) { print i; }\nprint 1;", "1:8 Expected 'in' after loop variable");
}

// Only the header and the body of a C-style 'for' are skipped, not the statements after it
TEST(ArrayParser, CStyleForDoesNotHideLaterErrors) {
    const std::string later = "x = ;\ny = 1 +;\nf = fn() { q = ; };\nz = ;\n";
    EXPECT_EQ(countErrors("for (i = 0; i < 3; i = i + 1)\n  print i;\n" + later), 5u);
    EXPECT_EQ(countErrors("for (i = 0; i < 3; i = i + 1)\n  s = s + i;\n" + later), 5u);
    EXPECT_EQ(countErrors("for (i = (0); i < f(3); i = i + 1) { print i; }\n" + later), 5u);
    EXPECT_EQ(countErrors("for (i = 0; i < 3; i = i + 1 { print i; }\n" + later), 5u);
    EXPECT_EQ(countErrors("for (i = 0; i < 3; i = i + 1\nprint 1;\n" + later), 5u);
}

TEST(ArrayParser, RecoversAtFor) {
    EXPECT_EQ(countErrors("x = 1\nfor (y in [1]) { print y }\nz = ;"), 3u);
    EXPECT_EQ(countErrors("x = (1 + ;\nfor (y in [1]) { print y; }"), 1u);
    EXPECT_REJECTS("a = [fn(b c) { return 1; }];\nd = 1;", "1:11 Expected ')' after function parameters");
}

// --- Literals ---

TEST(ArrayTypes, InfersLiterals) {
    EXPECT_EQ(lastType("a = [1, 2];"), "[int]");
    EXPECT_EQ(lastType("a = [true, 2];"), "[int]");
    EXPECT_EQ(lastType("a = [1, 2.5, true];"), "[float]");
    EXPECT_EQ(lastType("a = [\"x\"];"), "[string]");
    EXPECT_EQ(lastType("a = [[1], [2, 3]];"), "[[int]]");
    EXPECT_EQ(lastType("a = [fn(x: int) => x];"), "[fn(int) -> int]");
    EXPECT_REJECTS("a = [1, \"x\"];", "array elements have different types\nhelp: found int and string");
    EXPECT_REJECTS("a = [[1], [2.5]];", "found [int] and [float]");
}

TEST(ArrayTypes, LiteralsTakeTheKnownType) {
    EXPECT_EQ(lastType("mut a: [float] = [1, 2];"), "[float]");
    EXPECT_EQ(lastType("mut a: [[float]] = [[1], [2.5], []];"), "[[float]]");
    EXPECT_EQ(lastType("mut a = [1.5]; a = [];"), "[float]");
    EXPECT_EQ(lastType("mut a = [1.5]; a = [1];"), "[float]");
    EXPECT_ACCEPTS("mut a = [[1.5]]; a[0] = [1]; a[0] = []; push(a, [2]); push(a, []);");
    EXPECT_ACCEPTS("f = fn(a: [float]) => a[0]; f([1, 2]); f([]);");
    EXPECT_EQ(lastType("f = fn() -> [float] => [1]; x = f();"), "[float]");
    EXPECT_EQ(lastType("f = fn(b: bool) -> [float] { if (b) { return []; } else { return [1]; } }; x = f(true);"), "[float]");
    EXPECT_REJECTS("mut a: [int] = [1, 2.5];", "1:16 mismatched types in array element 2\nhelp: expected int, found float");
    EXPECT_REJECTS("mut a: int = [];", "expected int, found an empty array");
}

TEST(ArrayTypes, SetsElementTypesOfNestedLiterals) {
    auto program = check("mut a: [[float]] = [[1]];");
    auto* outer = dynamic_cast<ArrayLiteralAST*>(statement<AssignmentExprAST>(*program, 0)->getValue());
    ASSERT_NE(outer, nullptr);
    EXPECT_EQ(outer->getElementType().toString(), "[float]");
    auto* inner = dynamic_cast<ArrayLiteralAST*>(outer->getElements()[0].get());
    ASSERT_NE(inner, nullptr);
    EXPECT_EQ(inner->getElementType().toString(), "float");
}

// The return type of the outer function must survive the nested function
TEST(ArrayTypes, ReturnsFunctionsInArrays) {
    EXPECT_EQ(lastType("f = fn() -> [fn() -> [float]] { return [fn() -> [float] { return [1]; }, fn() -> [float] => []]; }; x = f();"),
              "[fn() -> [float]]");
}

TEST(ArrayTypes, EmptyLiteralNeedsAType) {
    const std::string message = "cannot infer the element type of an empty array";
    for (const char* src : {"mut a = [];", "a = [];", "f = fn() => [];", "f = fn() { return []; };", "len([]);",
                            "for (x in []) { print x; }", "[][0];", "a = [[], [1]];"}) {
        EXPECT_REJECTS(src, message);
    }
    // The type of a broken variable would have been known
    EXPECT_REJECTS("mut a = [missing]; a = [];", "cannot find value 'missing'");
}

// Assigning '[]' to a variable that cannot change reports that, like any other value
TEST(ArrayTypes, EmptyLiteralForReadOnlyVariable) {
    for (const std::string value : {"[]", "[2]", "[1.5]"}) {
        EXPECT_REJECTS("a = [1]; a = " + value + ";", "1:10 Cannot reassign to immutable variable 'a'");
        EXPECT_REJECTS("f = fn(p: [int]) { p = " + value + "; };", "Cannot reassign to immutable parameter 'p'");
        EXPECT_REJECTS("f = fn(p: [int]) { g = fn() { p = " + value + "; }; };", "Cannot reassign to immutable parameter 'p'");
    }
    EXPECT_REJECTS("a = [[1]]; a = [[]];", "Cannot reassign to immutable variable 'a'");
    // Here a is a new variable
    EXPECT_REJECTS("a = [1]; while (true) { a = []; }", "cannot infer the element type of an empty array");
}

// The scope of a function whose body fails must be closed before the assignment is checked further
TEST(ArrayTypes, EmptyLiteralInsideFunctionValue) {
    const std::string later = " c[0] = 2; push(c, 3);";
    for (const std::string value : {"fn(mut x: [int]) => []", "[fn(mut x: [int]) => []]",
                                    "fn(mut x: [int]) => fn(mut x: [int]) => []"}) {
        const std::string assign = "x = " + value + ";";
        const std::string immutable = "Cannot reassign to immutable variable 'x'";
        EXPECT_REJECTS("x = [1]; " + assign, immutable);
        EXPECT_REJECTS("x = [1]; mut c = [1]; " + assign + later, immutable);
        EXPECT_REJECTS("mut c = [1]; if (true) { x = [1]; " + assign + later + " } else { }" + later, immutable);
        EXPECT_REJECTS("f = fn(x: [int]) { mut c = [1]; " + assign + later + " }; mut c = [1];" + later,
                       "Cannot reassign to immutable parameter 'x'");
        // The only error is the one in the declaration of x
        EXPECT_REJECTS("mut x = [1, \"x\"]; mut c = [1]; " + assign + later, "array elements have different types");
        // A new variable and a mutable one still report the literal
        EXPECT_REJECTS("mut c = [1]; " + assign + later, "cannot infer the element type");
        EXPECT_REJECTS("mut x = [1]; mut c = [1]; " + assign + later, "cannot infer the element type");
    }
    // Returns belong to the function they are in
    EXPECT_EQ(lastType("f = fn() -> [int] { mut c = [1]; return c; }; x = f();"), "[int]");
    EXPECT_REJECTS("f = fn(p: [int]) -> [float] { p = fn(mut p: [int]) => []; return [1]; }; y = f([1])[0] + 1;",
                   "Cannot reassign to immutable parameter 'p'");
}

TEST(ArrayTypes, ArrayTypesMatchExactly) {
    EXPECT_REJECTS("a = [1]; mut b: [float] = a;", "expected [float], found [int]");
    EXPECT_REJECTS("mut a = [1.5]; b = [1]; a = b;", "expected [float], found [int]");
    EXPECT_REJECTS("f = fn(a: [float]) => a[0]; b = [1]; f(b);", "mismatched types in argument 1\nhelp: expected [float], found [int]");
    EXPECT_REJECTS("b = [1]; mut a: [[float]] = [b];", "expected [float], found [int]");
    EXPECT_REJECTS("f = fn(a) => a; f([1]);", "expected float, found [int]");
}

TEST(ArrayTypes, DeclaredTypes) {
    EXPECT_EQ(lastType("mut x: float = 1;"), "float");
    EXPECT_ACCEPTS("mut x: float = 1; x = 2.5;");
    EXPECT_ACCEPTS("mut f: fn(int) -> int = fn(n: int) => n;");
    EXPECT_ACCEPTS("export mut a: [int] = [];");
    EXPECT_REJECTS("mut x: int = 1.5;", "1:5 mismatched types\nhelp: expected int, found float");
    EXPECT_REJECTS("mut s: string = 1;", "expected string, found int");
}

TEST(ArrayTypes, Results) {
    EXPECT_EQ(lastType("f = fn() => [1]; x = f();"), "[int]");
    EXPECT_REJECTS("f = fn(b: bool) { if (b) { return [1]; } else { } };", "function must return a value of type [int] on every path");
    EXPECT_REJECTS("f = fn(a: [int]) { for (x in a) { return a; } };", "function must return a value of type [int] on every path");
    EXPECT_REJECTS("f = fn(n: int) => [f(n)[0]];", "recursive function needs a result type");
    EXPECT_ACCEPTS("f = fn(n: int) -> [int] { if (n == 0) { return []; } else { mut a = f(n - 1); push(a, n); return a; } };");
}

// --- Operations ---

TEST(ArrayTypes, Indexing) {
    EXPECT_EQ(lastType("a = [[1.5]]; x = a[0];"), "[float]");
    EXPECT_EQ(lastType("a = [[1.5]]; x = a[0][0];"), "float");
    EXPECT_EQ(lastType("f = fn() => [\"s\"]; x = f()[0];"), "string");
    EXPECT_EQ(lastType("a = [fn(x: int) => x]; y = a[0](1);"), "int");
    EXPECT_REJECTS("a = [1]; a[1.0];", "1:11 array index must be an int\nhelp: expected int, found float; convert with 'int(...)'");
    EXPECT_REJECTS("a = [1]; a[true];", "array index must be an int");
    EXPECT_REJECTS("a = [1]; a[a];", "array index must be an int");
    EXPECT_REJECTS("a = 1; a[0];", "cannot index a value of type int");
    EXPECT_REJECTS("a = [1]; a[0][0];", "cannot index a value of type int");
    EXPECT_REJECTS("f = fn(a) => a[0];", "annotate the parameter with an array type: 'a: [float]'");
}

TEST(ArrayTypes, Builtins) {
    EXPECT_EQ(lastType("a = [1.5]; n = len(a);"), "int");
    EXPECT_EQ(lastType("mut a = [1.5]; n = push(a, 1);"), "int");
    EXPECT_EQ(lastType("mut a = [[1]]; x = pop(a);"), "[int]");
    EXPECT_REJECTS("len();", "'len' expects 1 argument(s) but 0 were provided");
    EXPECT_REJECTS("mut a = [1]; push(a);", "'push' expects 2 argument(s) but 1 were provided");
    EXPECT_REJECTS("len(\"abc\");", "'len' needs an array, found string");
    EXPECT_REJECTS("f = fn(a) => len(a);", "annotate the parameter with an array type");
    EXPECT_REJECTS("mut a = [1]; push(a, 1.5);", "mismatched types in argument 2\nhelp: expected int, found float");
    EXPECT_REJECTS("f = len;", "cannot find value 'len'");
}

TEST(ArrayTypes, SetsBuiltinCalls) {
    auto program = check("mut a = [1.5]; push(a, 1);");
    auto* call = statement<FunctionCallAST>(*program, 1);
    ASSERT_NE(call, nullptr);
    EXPECT_EQ(call->getBuiltin(), Builtin::Push);
    EXPECT_EQ(call->getElementType().toString(), "float");
}

TEST(ArrayTypes, VariablesHideBuiltins) {
    auto program = check("len = fn(n: int) => n; len(3);");
    EXPECT_EQ(statement<FunctionCallAST>(*program, 1)->getBuiltin(), Builtin::None);
    EXPECT_REJECTS("len = 3; len([1]);", "cannot call a value of type int");
    EXPECT_EQ(lastType("a = [1]; len = len(a);"), "int");
    // A function with that name refers to itself
    EXPECT_REJECTS("len = fn(a: [int]) => len(a) + 1;", "recursive function needs a result type");
    EXPECT_EQ(lastType("mut len = fn(a: [int]) => len(a);"), "fn([int]) -> int");
}

TEST(ArrayTypes, ElementAssignment) {
    EXPECT_ACCEPTS("mut a = [1.5]; a[0] = 1;");
    EXPECT_ACCEPTS("mut a = [[1]]; a[0][0] = 2;");
    EXPECT_REJECTS("mut a = [1]; a[0] = 1.5;", "1:14 mismatched types in element assignment\nhelp: expected int, found float");
    EXPECT_REJECTS("a[0] = 1;", "cannot find value 'a'");
    // The result is the stored element
    EXPECT_EQ(lastType("mut a = [\"x\"]; f = fn() mut(a) => a[0] = \"y\"; r = f();"), "string");
    EXPECT_EQ(lastType("mut a = [1.5]; f = fn(i: int) mut(a) => a[i] = 2; r = f(0);"), "float");
}

TEST(ArrayTypes, OnlyMutableArraysCanChange) {
    for (const std::string change : {"a[0] = 1;", "push(a, 1);", "pop(a);"}) {
        EXPECT_REJECTS("a = [1]; " + change, "cannot change immutable variable 'a'\nhelp: consider making this binding mutable: 'mut a'");
        EXPECT_REJECTS("f = fn(a: [int]) { " + change + " };", "cannot change immutable parameter 'a'");
        EXPECT_REJECTS("mut a = [1]; f = fn() { " + change + " };", "help: add 'mut(a)' after the parameter list");
        EXPECT_REJECTS("for (a in [[1]]) { " + change + " }", "cannot change loop variable 'a'\nhelp: copy it first");
        EXPECT_ACCEPTS("mut a = [1]; while (false) { " + change + " }");
        EXPECT_ACCEPTS("mut a = [1]; f = fn() mut(a) { " + change + " };");
        EXPECT_ACCEPTS("f = fn(mut a: [int]) { " + change + " };");
    }
    EXPECT_REJECTS("a = [[1]]; push(a[0], 1);", "cannot change immutable variable 'a'");
    EXPECT_ACCEPTS("mut a = [[1]]; push(a[0], 1);");
    EXPECT_REJECTS("push([1], 2);", "'push' needs a variable or an element of one");
    EXPECT_REJECTS("f = fn() => [[1]]; pop(f()[0]);", "'pop' needs a variable or an element of one");
}

TEST(ArrayTypes, RejectedUses) {
    const std::string a = "a = [1]; ";
    EXPECT_REJECTS(a + "a + 1;", "array cannot be used in binary operation (left operand)");
    EXPECT_REJECTS(a + "1 / a;", "array cannot be used in binary operation (right operand)");
    EXPECT_REJECTS(a + "a == a;", "array cannot be used in binary operation (left operand)");
    EXPECT_REJECTS(a + "-a;", "array cannot be used in unary operation");
    EXPECT_REJECTS(a + "if (a) { } else { }", "condition cannot be an array");
    EXPECT_REJECTS(a + "while (a) { }", "condition cannot be an array");
    EXPECT_REJECTS(a + "int(a);", "cannot convert [int] to int");
    EXPECT_REJECTS(a + "print a;", "cannot print an array");
    EXPECT_REJECTS(a + "print \"%s\", a;", "cannot print an array");
    EXPECT_REJECTS(a + "a(0);", "cannot call a value of type [int]");
}

// --- for ---

TEST(ArrayTypes, ForVariable) {
    auto program = check("for (x in [1.5]) { y = x; }");
    EXPECT_EQ(statement<ForStmtAST>(*program, 0)->getElementType().toString(), "float");
    EXPECT_ACCEPTS("a = [[1]]; for (a in a) { print a[0]; }");
    EXPECT_ACCEPTS("for (x in [1]) { x = x + 1.5; print x; }");
    EXPECT_ACCEPTS("mut x = \"s\"; for (x in [1]) { print x + 1; } x = \"t\";");
    EXPECT_REJECTS("for (x in [1]) { } print x;", "cannot find value 'x'");
    EXPECT_REJECTS("for (x in 3) { print x; }", "1:1 'for' needs an array, found int");
    EXPECT_REJECTS("f = fn(a) { for (x in a) { print x; } };", "annotate the parameter with an array type");
    // The body is checked even if the array has an error, but x causes no more errors
    EXPECT_EQ(countErrors("for (x in missing) { y = x + 1; print y; print other; }"), 2u);
}

// --- Capture analysis ---

static bool references(const std::string& fnSource, const std::string& name) {
    auto program = parse("f = " + fnSource + ";");
    auto* fn = dynamic_cast<FunctionLiteralAST*>(statement<AssignmentExprAST>(*program, 0)->getValue());
    return functionBodyReferencesVar(fn, name);
}

TEST(ArrayCaptures, FindsNamesInArrayNodes) {
    EXPECT_TRUE(references("fn() => [1, a]", "a"));
    EXPECT_TRUE(references("fn() => a[0]", "a"));
    EXPECT_TRUE(references("fn() => [1][i]", "i"));
    EXPECT_TRUE(references("fn(b: [int]) => fn() => b[i]", "i"));
    EXPECT_TRUE(references("fn(mut b: [int]) { b[i] = v; }", "i"));
    EXPECT_TRUE(references("fn(mut b: [int]) { b[i] = v; }", "v"));
    EXPECT_FALSE(references("fn(mut b: [int]) { b[i] = v; }", "b"));
    EXPECT_FALSE(references("fn() mut(a) { a[0] = 1; }", "a"));
    // An element assignment does not declare a local variable
    EXPECT_TRUE(references("fn() { a[0] = 1; return a; }", "a"));
}

TEST(ArrayCaptures, ForVariableHasItsOwnScope) {
    EXPECT_FALSE(references("fn(a: [int]) { for (x in a) { print x; } }", "x"));
    EXPECT_FALSE(references("fn(a: [int]) { for (x in a) { g = fn() => x; } }", "x"));
    EXPECT_TRUE(references("fn(a: [int]) { for (x in a) { } print x; }", "x"));
    EXPECT_TRUE(references("fn() { for (a in a) { print a; } }", "a"));
    EXPECT_TRUE(references("fn(a: [int]) { for (x in a) { print y; } }", "y"));
}

TEST(ArrayCaptures, BuiltinsAreNotCaptured) {
    auto program = check("f = fn(a: [int]) => len(a);");
    auto* fn = dynamic_cast<FunctionLiteralAST*>(statement<AssignmentExprAST>(*program, 0)->getValue());
    EXPECT_FALSE(functionBodyReferencesVar(fn, "len"));
}

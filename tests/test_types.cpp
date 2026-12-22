#include <gtest/gtest.h>
#include "../include/lexer.h"
#include "../include/parser.h"
#include "../include/type_check.h"
#include "../include/function_ast.h"
#include <memory>
#include <string>

// Lexer, parser and type checker rules for int, float and bool.

static Token lexOne(const std::string& src) {
    Lexer lexer(src, "t.k");
    return lexer.getNextToken();
}

static std::string checkError(const std::string& src) {
    try {
        Lexer lexer(src, "t.k");
        Parser parser(lexer);
        auto program = parser.parseProgram();
        typeCheck(program.get(), "t.k");
    } catch (const ParseError& e) {
        return e.what();
    }
    return "";
}

#define EXPECT_ACCEPTS(src) EXPECT_EQ(checkError(src), "")
#define EXPECT_REJECTS(src, text) EXPECT_NE(checkError(src).find(text), std::string::npos) << checkError(src)

TEST(TypeLexer, SeparatesIntAndFloat) {
    EXPECT_EQ(lexOne("42").type, TOK_INT);
    EXPECT_EQ(lexOne("42").intValue, 42);
    EXPECT_EQ(lexOne("42.0").type, TOK_FLOAT);
    EXPECT_EQ(lexOne("true").type, TOK_TRUE);
    EXPECT_EQ(lexOne("false").type, TOK_FALSE);
    EXPECT_EQ(lexOne("truex").type, TOK_IDENTIFIER);
}

TEST(TypeLexer, KeepsFullIntPrecision) {
    EXPECT_EQ(lexOne("9223372036854775807").intValue, INT64_MAX);
    EXPECT_THROW(lexOne("9223372036854775808"), ParseError);
}

TEST(TypeLexer, ReadsExponents) {
    for (const char* src : {"1e-5", "1E-5", "0.1e-4"}) {
        Token t = lexOne(src);
        EXPECT_EQ(t.type, TOK_FLOAT) << src;
        EXPECT_DOUBLE_EQ(t.numValue, 1e-5) << src;
    }
    EXPECT_DOUBLE_EQ(lexOne("2e+3").numValue, 2000.0);
    // Without exponent digits the letter starts a new token
    EXPECT_EQ(lexOne("2e").type, TOK_INT);
    EXPECT_EQ(lexOne("2e+").type, TOK_INT);
}

TEST(TypeParser, CastNamesAreNotReserved) {
    EXPECT_ACCEPTS("int = 3; print int;");
    EXPECT_ACCEPTS("x = int(3.7); print x;");
    EXPECT_REJECTS("x = int();", "expecting an expression");
    EXPECT_REJECTS("x = int(1, 2);", "Expected ')' after type cast operand");
}

TEST(TypeLexer, ReadsAnnotationSymbols) {
    EXPECT_EQ(lexOne(":").type, TOK_COLON);
    EXPECT_EQ(lexOne("->").type, TOK_RETURN_TYPE);
    EXPECT_EQ(lexOne("=>").type, TOK_ARROW);
    EXPECT_EQ(lexOne("- >").type, TOK_MINUS);
    EXPECT_EQ(lexOne("-1").type, TOK_MINUS);
}

// Returns the annotations of the function in "f = <src>;", with '_' for a missing one
static std::string annotationsOf(const std::string& src) {
    Lexer lexer("f = " + src + ";", "t.k");
    Parser parser(lexer);
    auto program = parser.parseProgram();
    auto* assign = dynamic_cast<AssignmentExprAST*>(program->getStatements().at(0).get());
    auto* fn = assign ? dynamic_cast<FunctionLiteralAST*>(assign->getValue()) : nullptr;
    if (!fn) return "not a function";
    std::string text;
    for (const auto& p : fn->getParams()) {
        text += (p.is_mutable ? "mut " : "") + p.name + ":" + (p.type ? p.type->toString() : "_") + " ";
    }
    return text + "-> " + (fn->getResultType() ? fn->getResultType()->toString() : "_");
}

TEST(TypeParser, ReadsFunctionAnnotations) {
    EXPECT_EQ(annotationsOf("fn(x) => x"), "x:_ -> _");
    EXPECT_EQ(annotationsOf("fn(n: int) -> int => n"), "n:int -> int");
    EXPECT_EQ(annotationsOf("fn(mut a: bool, b, s: string) -> float { return b; }"),
              "mut a:bool b:_ s:string -> float");
    EXPECT_EQ(annotationsOf("fn() mut(c) -> int { return c; }"), "-> int");
    EXPECT_EQ(annotationsOf("fn(int: int) => int"), "int:int -> _");
}

TEST(TypeParser, ReadsFunctionTypes) {
    EXPECT_EQ(annotationsOf("fn(f: fn() -> int) => f()"), "f:fn() -> int -> _");
    EXPECT_EQ(annotationsOf("fn(f: fn(fn(int) -> bool, float) -> string, x) => x"),
              "f:fn(fn(int) -> bool, float) -> string x:_ -> _");
    // '->' groups to the right
    EXPECT_EQ(annotationsOf("fn(a) -> fn(int) -> fn(int) -> bool => a"), "a:_ -> fn(int) -> fn(int) -> bool");
}

TEST(TypeParser, ReportsInvalidAnnotations) {
    EXPECT_REJECTS("f = fn(x: double) => x;", "unknown type 'double'");
    EXPECT_REJECTS("f = fn(x:) => x;", "Expected a type");
    EXPECT_REJECTS("f = fn(x) -> => x;", "Expected a type");
    EXPECT_REJECTS("f = fn(g: fn) => g;", "Expected '(' after 'fn' in function type");
    EXPECT_REJECTS("f = fn(g: fn(int)) => g;", "Expected '->'");
    EXPECT_REJECTS("f = fn(g: fn(int,) -> int) => g;", "Expected a type");
    EXPECT_REJECTS("f = fn(g: fn(int -> int) => g;", "Expected ')' after parameter types");
    EXPECT_NE(checkError("x: int = 1;"), "");  // only functions have annotations
}

TEST(TypeCheck, AnnotationsAreNotSupportedYet) {
    EXPECT_REJECTS("f = fn(n: int) => n;", "type annotations are not supported yet");
    EXPECT_REJECTS("f = fn(n) -> int => n;", "type annotations are not supported yet");
    EXPECT_REJECTS("f = fn(n) -> int { return f(n); };", "type annotations are not supported yet");
}

TEST(TypeCheck, MutationAllowsWideningOnly) {
    EXPECT_ACCEPTS("mut x = 1.0; x = 2;");
    EXPECT_ACCEPTS("mut x = 1.0; x = true;");
    EXPECT_ACCEPTS("mut x = 1; x = true;");
    EXPECT_REJECTS("mut x = 0; x = x + 0.5;", "expected int, found float");
    EXPECT_REJECTS("mut x = true; x = 1;", "expected bool, found int");
    EXPECT_REJECTS("mut x = 1; x = \"s\";", "expected int, found string");
}

TEST(TypeCheck, MutationRulesApplyAcrossScopes) {
    EXPECT_ACCEPTS("mut x = 1.0; while (x < 3) { x = 5; }");
    EXPECT_REJECTS("mut x = 1; while (x < 3) { x = 5.0; }", "expected int, found float");
}

TEST(TypeCheck, OperatorResultTypes) {
    EXPECT_ACCEPTS("mut x = 1; x = 2 + 3 * -4;");
    EXPECT_REJECTS("mut x = 1; x = 2 + 3.0;", "found float");
    EXPECT_REJECTS("mut x = 1; x = 4 / 2;", "found float");
    EXPECT_ACCEPTS("mut x = 1; x = int(4 / 2);");
    EXPECT_ACCEPTS("mut b = true; b = 1 < 2.5;");
    EXPECT_REJECTS("mut b = true; b = true + true;", "found int");
}

TEST(TypeCheck, FunctionBoundaryIsFloat) {
    EXPECT_ACCEPTS("add = fn(a, b) => a + b; mut s = 0.0; s = add(1, 2);");
    EXPECT_REJECTS("add = fn(a, b) => a + b; mut s = 0; s = add(1, 2);", "expected int, found float");
    EXPECT_ACCEPTS("add = fn(a, b) => a + b; mut s = 0; s = int(add(1, 2));");
    EXPECT_ACCEPTS("f = fn(mut a) { a = 1; return a; };");
}

TEST(TypeCheck, CapturesKeepTheirType) {
    EXPECT_ACCEPTS("mut n = 0; f = fn() mut(n) { n = n + 1; return n; };");
    EXPECT_REJECTS("mut n = 0; f = fn() mut(n) { n = n + 0.5; return n; };", "expected int, found float");
}

TEST(TypeCheck, CastsRejectNonNumericOperands) {
    EXPECT_REJECTS("x = int(\"3\");", "cannot convert string to int");
    EXPECT_REJECTS("f = fn() => 1; x = bool(f);", "cannot convert function to bool");
}

TEST(TypeCheck, RejectsStringsWhereNumbersAreRequired) {
    EXPECT_REJECTS("f = fn(x) => x; f(\"s\");", "string cannot be passed to a function");
    EXPECT_REJECTS("f = fn(x) => \"s\";", "function cannot return a string");
    EXPECT_REJECTS("s = \"a\"; f = fn(x) { return s; };", "function cannot return a string");
    EXPECT_REJECTS("if (\"s\") { print 1; } else { print 2; }", "condition cannot be a string");
    EXPECT_REJECTS("while (\"s\") { print 1; }", "condition cannot be a string");
}

TEST(TypeCheck, RejectsCallingNonFunctions) {
    EXPECT_REJECTS("x = 5; x();", "cannot call a value of type int");
    EXPECT_REJECTS("x = true; x();", "cannot call a value of type bool");
    EXPECT_ACCEPTS("apply = fn(f, x) => f(x); g = fn(a) => a; print apply(g, 1);");
    EXPECT_ACCEPTS("make = fn(a) => fn(b) => b; g = make(1); print g(2);");
}

TEST(TypeCheck, NestedMutCaptureNeedsEnclosingCapture) {
    EXPECT_REJECTS("mut c = 0; f = fn() { g = fn() mut(c) { c = c + 1; }; g(); };",
                   "must also be captured by the enclosing function");
    EXPECT_ACCEPTS("mut c = 0; f = fn() mut(c) { g = fn() mut(c) { c = c + 1; }; g(); };");
    EXPECT_ACCEPTS("f = fn() { mut c = 0; g = fn() mut(c) { c = c + 1; }; g(); };");
    EXPECT_ACCEPTS("f = fn(mut c) { if (c) { g = fn() mut(c) { c = c + 1; }; g(); } else { } };");
}

TEST(TypeCheck, AssigningOuterMutableNeedsCapture) {
    EXPECT_REJECTS("mut x = 0; f = fn() { x = 5; return x; };", "cannot assign to 'x' from inside a function");
    EXPECT_REJECTS("mut x = 0; f = fn() { if (true) { x = 5; } else { } };", "add 'mut(x)'");
    EXPECT_ACCEPTS("mut x = 0; f = fn() mut(x) { x = 5; return x; };");
    EXPECT_ACCEPTS("mut x = 0; f = fn() { mut x = 5; x = 6; return x; };");
    EXPECT_ACCEPTS("mut x = 0; f = fn(mut x) { x = 5; return x; };");
    EXPECT_ACCEPTS("x = 0; f = fn() { x = 5; return x; };");
}

TEST(TypeCheck, CaptureNamesMustBeUnique) {
    const char* message = "has the same name as a parameter or another capture";
    EXPECT_REJECTS("mut c = 0; f = fn(c) mut(c) { return c; };", message);
    EXPECT_REJECTS("mut c = 0; f = fn() mut(c, c) { return c; };", message);
    EXPECT_REJECTS("f = fn(a, a) => a;", "duplicate parameter name 'a'");
    EXPECT_ACCEPTS("mut c = 0; mut d = 0; f = fn(a) mut(c, d) { return a + c + d; };");
}

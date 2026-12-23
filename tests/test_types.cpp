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

TEST(FunctionTypes, ChecksArguments) {
    EXPECT_ACCEPTS("f = fn(n: float) => n; f(1); f(true);");
    EXPECT_REJECTS("f = fn(n: int) => n; f(2.5);", "expected int, found float; convert with 'int(...)'");
    EXPECT_REJECTS("f = fn(a, b: bool) => a; f(1, 1);", "mismatched types in argument 2");
    EXPECT_REJECTS("f = fn(n) => n; f(f);", "expected float, found fn(float) -> float");
    EXPECT_REJECTS("f = fn(g: fn(int) -> int) => g(1); f(1);", "expected fn(int) -> int, found int");
    EXPECT_REJECTS("f = fn(g: fn(int) -> int) => g(1, 2);", "function expects 1 argument(s) but 2 were provided");
    // Function types never widen
    EXPECT_REJECTS("f = fn(g: fn(int) -> int) => g(1); f(fn(x) => x);", "found fn(float) -> float");
    EXPECT_REJECTS("f = fn(g: fn(int) -> int) => g(1); f(fn(x: int) => x > 1);", "found fn(int) -> bool");
}

TEST(FunctionTypes, InfersResults) {
    auto resultOf = [](const std::string& fn) {
        // The error message shows the inferred type
        std::string error = checkError("mut probe = \"\"; probe = " + fn + ";");
        auto start = error.find("found ");
        return start == std::string::npos ? error : error.substr(start + 6);
    };
    EXPECT_EQ(resultOf("fn(a, b) => a > b"), "fn(float, float) -> float");
    EXPECT_EQ(resultOf("fn(a: int, b) => a > b"), "fn(int, float) -> bool");
    EXPECT_EQ(resultOf("fn() => 1"), "fn() -> float");
    EXPECT_EQ(resultOf("fn() -> int => 1"), "fn() -> int");
    EXPECT_EQ(resultOf("fn(a: int) { }"), "fn(int) -> float");
    EXPECT_EQ(resultOf("fn(a: bool) { if (a) { return a; } else { return 2; } }"), "fn(bool) -> int");
    EXPECT_EQ(resultOf("fn(a) => fn(b: int) => b"), "fn(float) -> fn(int) -> int");
}

TEST(FunctionTypes, ChecksResults) {
    EXPECT_REJECTS("f = fn(x) -> int => x;", "mismatched types in function result");
    EXPECT_REJECTS("f = fn(x) -> bool { return 1; };", "expected bool, found int");
    EXPECT_REJECTS("mut i = 0; f = fn(n) => n; i = f(i);", "expected int, found float");
    EXPECT_REJECTS("f = fn(a) { if (a) { return 1; } else { return fn() => 1; } };", "values of different types");
    EXPECT_REJECTS("f = fn(a) { if (a) { return fn(x) => x; } else { return fn() => 1; } };", "values of different types");
}

TEST(FunctionTypes, FunctionResultNeedsReturnOnEveryPath) {
    EXPECT_REJECTS("f = fn(a) { if (a) { return fn(x) => x; } else { } };", "on every path");
    EXPECT_REJECTS("f = fn(a) { while (true) { return fn(x) => x; } };", "on every path");
    EXPECT_REJECTS("f = fn() -> fn() -> int { };", "on every path");
    EXPECT_REJECTS("f = fn(a) { if (a) { return; } else { } return fn(x) => x; };", "must return a value of type");
    EXPECT_ACCEPTS("f = fn(a) { if (a) { return fn(x) => x; } else { return fn(y) => 1; } };");
    EXPECT_ACCEPTS("f = fn(a: int) -> int { if (a) { return; } else { } };");
}

TEST(FunctionTypes, RecursionNeedsKnownResult) {
    EXPECT_ACCEPTS("f = fn(n) { if (n) { return f(n - 1); } else { return 0; } };");
    EXPECT_ACCEPTS("f = fn(n: int) -> int { if (n) { return f(n - 1); } else { return 0; } };");
    EXPECT_REJECTS("f = fn(n: int) { if (n) { return f(n - 1); } else { return 0; } };",
                   "recursive function needs a result type");
    EXPECT_REJECTS("f = fn(n) { x = f(n); return fn(a) => a; };", "add '-> fn(float) -> float'");
    EXPECT_ACCEPTS("f = fn(n) -> fn(float) -> float { g = f(n); return fn(a) => g(a); };");
}

TEST(FunctionTypes, SelfReferenceDoesNotBypassMutableChecks) {
    // These assign to the outer f; a second f with another type must not appear
    EXPECT_REJECTS("mut f = fn(a) => a; if (true) { f = fn(a, b) => f(a, b); } else { }",
                   "function expects 1 argument(s)");
    EXPECT_REJECTS("mut f = fn(a) => a; if (true) { f = fn(a, b) => f(a); } else { }",
                   "expected fn(float) -> float, found fn(float, float) -> float");
    EXPECT_REJECTS("mut f = fn(a) => a; g = fn() { f = fn(a) => f(a); };",
                   "cannot assign to 'f' from inside a function");
}

TEST(FunctionTypes, FunctionValuesAreNotNumbers) {
    EXPECT_REJECTS("f = fn(x) => x; y = f + 1;", "function cannot be used in binary operation (left operand)");
    EXPECT_REJECTS("f = fn(x) => x; y = 1 == f;", "function cannot be used in binary operation (right operand)");
    EXPECT_REJECTS("f = fn(x) => x; y = -f;", "function cannot be used in unary operation");
    EXPECT_REJECTS("f = fn(x) => x; if (f) { } else { }", "condition cannot be a function");
    EXPECT_REJECTS("f = fn(x) => x; while (f) { }", "condition cannot be a function");
    EXPECT_REJECTS("f = fn(x) => x; print \"%f\", f;", "cannot print a function");
}

TEST(FunctionTypes, AcceptsStrings) {
    EXPECT_ACCEPTS("f = fn(s: string) => s; mut t = \"a\"; t = f(\"b\");");
    EXPECT_ACCEPTS("f = fn(g: fn() -> string) -> string => g(); print f(fn() => \"a\");");
    EXPECT_ACCEPTS("s = \"a\"; f = fn(x) { return s; }; print f(1);");
    EXPECT_REJECTS("f = fn(x) => x; f(\"s\");", "expected float, found string");
    EXPECT_REJECTS("f = fn(s: string) => s; f(1);", "expected string, found int");
    EXPECT_REJECTS("f = fn() -> string => 1;", "expected string, found int");
    EXPECT_REJECTS("f = fn(s: string) => s + 1;", "String literal cannot be used in binary operation");
    EXPECT_REJECTS("f = fn(x) { if (x) { return \"a\"; } else { return 1; } };", "found string and int");
    EXPECT_REJECTS("f = fn(x) { if (x) { return \"a\"; } else { } };", "must return a value of type string on every path");
    EXPECT_REJECTS("f = fn(x) { if (x) { return f(0); } else { return \"a\"; } };",
                   "a recursive function may need '-> type'");
    EXPECT_REJECTS("f = fn(x) { y = f(0); return \"a\"; };", "add '-> string'");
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
    EXPECT_REJECTS("if (\"s\") { print 1; } else { print 2; }", "condition cannot be a string");
    EXPECT_REJECTS("while (\"s\") { print 1; }", "condition cannot be a string");
}

TEST(TypeCheck, RejectsCallingNonFunctions) {
    EXPECT_REJECTS("x = 5; x();", "cannot call a value of type int");
    EXPECT_REJECTS("x = true; x();", "cannot call a value of type bool");
    EXPECT_ACCEPTS("apply = fn(f: fn(float) -> float, x) => f(x); g = fn(a) => a; print apply(g, 1);");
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

// Returns the "line:column" of every error, separated by spaces
static std::string errorPlaces(const std::string& src) {
    try {
        Lexer lexer(src, "t.k");
        Parser parser(lexer);
        typeCheck(parser.parseProgram().get(), "t.k");
    } catch (const ParseErrors& e) {
        std::string places;
        for (const auto& error : e.all()) {
            if (!places.empty()) places += " ";
            places += std::to_string(error.loc.line) + ":" + std::to_string(error.loc.column);
        }
        return places;
    }
    return "";
}

TEST(MultipleErrors, EveryStatementIsChecked) {
    EXPECT_EQ(errorPlaces("a = x1;\nb = 1;\nb = 2;\nprint x2;"), "1:5 3:1 4:7");
    EXPECT_EQ(errorPlaces("if (x1) {\n  print x2;\n} else {\n  print x3;\n}\nwhile (x4) {\n  print x5;\n}"),
              "1:5 2:9 4:9 6:8 7:9");
    EXPECT_EQ(errorPlaces("f = fn(n) {\n  a = x1;\n  g = fn() {\n    print x2;\n  };\n  return n;\n};\nprint x3;"),
              "2:7 4:11 8:7");
}

TEST(MultipleErrors, BrokenDeclarationIsReportedOnce) {
    EXPECT_EQ(errorPlaces("a = x1;\nb = a + 1;\nprint b;\nc = fn() => b;\nprint c();"), "1:5");
    EXPECT_EQ(errorPlaces("mut a = x1;\na = 5;\na = \"s\";\nf = fn() mut(a) { a = a + 1; return a; };\nprint f();"), "1:9");
    EXPECT_EQ(errorPlaces("a = 1;\nif (true) {\n  a = x1;\n  a();\n} else { }\na();"), "3:7 6:2");
}

TEST(MultipleErrors, FunctionWithErrors) {
    // The result type of f is unknown, so its calls are not checked
    EXPECT_EQ(errorPlaces("f = fn() {\n  return x1;\n};\ns = f();\nprint s;"), "2:10");
    EXPECT_EQ(errorPlaces("f = fn(n) {\n  if (n) { return x1; } else { return f(n - 1); }\n};\nprint f(1, 2);"), "2:19");
    // It is known here
    EXPECT_EQ(errorPlaces("f = fn() -> int {\n  return x1;\n};\nf(1);"), "2:10 4:2");
    EXPECT_EQ(errorPlaces("f = fn(n) {\n  print x1;\n  return n;\n};\nf();"), "2:9 5:2");
}

TEST(MultipleErrors, FailedAssignmentKeepsTheVariable) {
    EXPECT_EQ(errorPlaces("mut a = 1;\na = x1;\na = \"s\";\nprint a + 1;"), "2:5 3:1");
    EXPECT_EQ(errorPlaces("f = fn(p) {\n  p = x1;\n  return p + 1;\n};\nprint f(1);"), "2:7");
}

TEST(TypeCheck, AssignmentBodyHasAResultType) {
    EXPECT_REJECTS("f = fn() -> fn(int) -> int => s = \"a\";", "mismatched types in function result");
    EXPECT_REJECTS("f = fn(a: int) -> int => q = a * 1.5;", "expected int, found float");
    EXPECT_REJECTS("mut s = \"x\"; f = fn() mut(s) => s = \"a\"; print f() + 1;", "String literal cannot be used");
    EXPECT_REJECTS("c = 0; f = fn(p) => p = 1;", "Cannot reassign to immutable");
    EXPECT_ACCEPTS("mut c = 0; f = fn(n: int) mut(c) -> int => c = n; x = f(1);");
}

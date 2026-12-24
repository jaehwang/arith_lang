#include <gtest/gtest.h>
#include "array_ast.h"
#include "ast.h"
#include "codegen.h"
#include "function_ast.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Support/raw_ostream.h"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

void initializeCodeGen(const std::string& moduleName, const std::string& sourceFile = "");
CodeGen& getCodeGen();

// AIDEV-NOTE: these tests build the AST by hand, with the types the type checker would set, and run the IR with lli.
// Use after free and leaks of whole programs are checked by memory_test.sh.
namespace {
using Expr = std::unique_ptr<ExprAST>;
using Node = std::unique_ptr<ASTNode>;

const Type INT = TypeKind::Int;
const Type FLOAT = TypeKind::Float;
const Type BOOL = TypeKind::Bool;
const Type STRING = TypeKind::String;
const Type INTS = Type::array(INT);
const Type GRID = Type::array(INTS);

template <typename T, typename... Items>
std::vector<std::unique_ptr<T>> list(Items... items) {
    std::vector<std::unique_ptr<T>> result;
    (result.push_back(std::move(items)), ...);
    return result;
}

SourceLocation at(int line, int column) { return {"test.k", line, column}; }

Expr num(std::int64_t v) { return std::make_unique<IntExprAST>(v); }
Expr real(double v) { return std::make_unique<NumberExprAST>(v); }
Expr boolean(bool v) { return std::make_unique<BoolExprAST>(v); }
Expr str(const char* v) { return std::make_unique<StringLiteralAST>(v); }
Expr var(const char* name) { return std::make_unique<VariableExprAST>(name); }
Expr add(Expr l, Expr r) { return std::make_unique<BinaryExprAST>('+', std::move(l), std::move(r)); }

template <typename... Items>
Expr array(Type element, Items... items) {
    auto a = std::make_unique<ArrayLiteralAST>(list<ExprAST>(std::move(items)...), at(1, 1));
    a->setType(Type::array(element));
    a->setElementType(std::move(element));
    return a;
}
template <typename... Items>
Expr ints(Items... items) { return array(INT, num(items)...); }

std::unique_ptr<IndexExprAST> index(Type element, Expr a, Expr i, SourceLocation loc = at(1, 1)) {
    auto e = std::make_unique<IndexExprAST>(std::move(a), std::move(i), loc);
    e->setType(element);
    e->setElementType(std::move(element));
    return e;
}
Expr setIndex(std::unique_ptr<IndexExprAST> target, Expr value) {
    return std::make_unique<IndexAssignExprAST>(std::move(target), std::move(value), at(1, 1));
}

Expr assignment(const char* name, Type type, Expr value, bool isMut) {
    auto a = std::make_unique<AssignmentExprAST>(name, std::move(value), isMut, AssignmentType::DECLARATION);
    a->setVariableType(std::move(type));
    return a;
}
Expr mut(const char* name, Type type, Expr value) { return assignment(name, type, std::move(value), true); }
// Declaration of a variable that is captured with mut() or exported
Expr shared(Expr declaration) {
    *dynamic_cast<AssignmentExprAST&>(*declaration).inCellFlag() = true;
    return declaration;
}
Expr let(const char* name, Type type, Expr value) { return assignment(name, type, std::move(value), false); }

template <typename... Args>
Expr call(Type signature, Expr callee, Args... args) {
    auto c = std::make_unique<FunctionCallAST>(std::move(callee), list<ExprAST>(std::move(args)...), at(1, 1));
    c->setType(*signature.result);
    c->setSignature(std::move(signature));
    return c;
}
template <typename... Args>
Expr builtin(Builtin kind, Type element, SourceLocation loc, Args... args) {
    auto c = std::make_unique<FunctionCallAST>(var("builtin"), list<ExprAST>(std::move(args)...), loc);
    c->setType(kind == Builtin::Pop ? element : INT);
    c->setBuiltin(kind, std::move(element));
    return c;
}
Expr len(Type element, Expr a) { return builtin(Builtin::Len, element, at(1, 1), std::move(a)); }
Expr push(Type element, Expr a, Expr v) { return builtin(Builtin::Push, element, at(1, 1), std::move(a), std::move(v)); }
Expr pop(Type element, Expr a, SourceLocation loc = at(1, 1)) { return builtin(Builtin::Pop, element, loc, std::move(a)); }

Expr fn(std::vector<FunctionParameter> params, std::vector<const char*> captures, Type result, Node body) {
    std::vector<CapturedVariable> caps;
    for (auto* name : captures) caps.push_back({name, true, {}});
    const bool isExpression = dynamic_cast<ExprAST*>(body.get()) != nullptr;
    return std::make_unique<FunctionLiteralAST>(std::move(params), std::move(caps), std::move(body), isExpression,
                                                SourceLocation{}, result);
}

template <typename... Items>
Node block(Items... items) { return std::make_unique<BlockAST>(list<ASTNode>(Node(std::move(items))...)); }
Node ret(Expr v) { return std::make_unique<ReturnStmtAST>(std::move(v), SourceLocation{}); }
Node print(Expr v) { return std::make_unique<PrintStmtAST>(std::move(v)); }
Node loop(const char* name, Type element, Expr iterable, Node body) {
    iterable->setType(Type::array(element));
    auto f = std::make_unique<ForStmtAST>(name, SourceLocation{}, std::move(iterable), std::move(body), SourceLocation{});
    f->setElementType(std::move(element));
    return f;
}

struct Result {
    std::string out;
    std::string err;
    int exitCode;
};

std::string readFile(const std::string& path) {
    std::stringstream buffer;
    buffer << std::ifstream(path).rdbuf();
    return buffer.str();
}

// Makes the program print "<calls of malloc> <calls of free>" at its end
void printAllocations() {
    auto& cg = getCodeGen();
    auto& b = cg.getBuilder();
    auto count = [&](llvm::Function* fn) {
        auto* counter = new llvm::GlobalVariable(cg.getModule(), b.getInt64Ty(), false,
                                                 llvm::GlobalValue::InternalLinkage, b.getInt64(0), "calls");
        for (auto* user : fn->users()) {
            llvm::IRBuilder<> before(llvm::cast<llvm::CallInst>(user));
            before.CreateStore(before.CreateAdd(before.CreateLoad(b.getInt64Ty(), counter), b.getInt64(1)), counter);
        }
        return b.CreateLoad(b.getInt64Ty(), counter);
    };
    auto* mallocs = count(cg.getModule().getFunction("malloc"));
    auto* frees = count(cg.getModule().getFunction("free"));
    b.CreateCall(cg.getPrintfDeclaration(), {b.CreateGlobalString("%lld %lld\n"), mallocs, frees});
}

class ArrayCodeGenTest : public ::testing::Test {
protected:
    bool countAllocations = false;

    template <typename... Items>
    Result run(Items... items) {
        initializeCodeGen("test_arrays");
        auto& cg = getCodeGen();
        auto* mainFn = llvm::Function::Create(llvm::FunctionType::get(cg.getBuilder().getInt32Ty(), false),
                                              llvm::Function::ExternalLinkage, "main", cg.getModule());
        cg.getBuilder().SetInsertPoint(llvm::BasicBlock::Create(cg.getContext(), "entry", mainFn));
        ProgramAST(list<ASTNode>(Node(std::move(items))...)).codegen();
        if (countAllocations) printAllocations();
        cg.getBuilder().CreateRet(cg.getBuilder().getInt32(0));

        std::string ir;
        llvm::raw_string_ostream stream(ir);
        if (llvm::verifyModule(cg.getModule(), &stream)) {
            ADD_FAILURE() << "invalid IR: " << stream.str();
            return {"", "", -1};
        }
        cg.getModule().print(stream, nullptr);

        const std::string path = ::testing::TempDir() + "array_codegen_" + std::to_string(getpid());
        std::ofstream(path + ".ll") << stream.str();
        const std::string command =
            std::string("\"" LLI_EXECUTABLE "\" \"") + path + ".ll\" >\"" + path + ".out\" 2>\"" + path + ".err\"";
        const int status = std::system(command.c_str());
        Result result{readFile(path + ".out"), readFile(path + ".err"), WIFEXITED(status) ? WEXITSTATUS(status) : -1};
        for (const char* suffix : {".ll", ".out", ".err"}) std::remove((path + suffix).c_str());
        return result;
    }

    template <typename... Items>
    void expectOutput(const std::string& expected, Items... items) {
        Result r = run(std::move(items)...);
        EXPECT_EQ(r.out, expected);
        EXPECT_EQ(r.err, "");
        EXPECT_EQ(r.exitCode, 0);
    }

    template <typename... Items>
    void expectError(const std::string& output, const std::string& error, Items... items) {
        Result r = run(std::move(items)...);
        EXPECT_EQ(r.out, output);
        EXPECT_EQ(r.err, error);
        EXPECT_EQ(r.exitCode, 1);
    }
};
} // namespace

TEST_F(ArrayCodeGenTest, LiteralIndexAndLength) {
    expectOutput("30\n3\n0\n2\n",
                 let("a", INTS, ints(10, 20, 30)),
                 print(index(INT, var("a"), num(2))),
                 print(len(INT, var("a"))),
                 print(len(INT, ints())),
                 print(index(INT, ints(1, 2), num(1))));
}

TEST_F(ArrayCodeGenTest, ElementTypes) {
    expectOutput("1.000000000000000\ntrue\nhi",
                 print(index(FLOAT, array(FLOAT, num(1), real(2.5)), num(0))),
                 print(index(BOOL, array(BOOL, boolean(false), boolean(true)), num(1))),
                 print(index(STRING, array(STRING, str("hi")), num(0))));
}

TEST_F(ArrayCodeGenTest, FunctionElements) {
    const Type signature = Type::function({INT}, INT);
    expectOutput("6\n",
                 let("fs", Type::array(signature),
                     array(signature, fn({{"x", false, {}, INT}}, {}, INT, add(var("x"), num(1))))),
                 print(call(signature, index(signature, var("fs"), num(0)), num(5))));
}

TEST_F(ArrayCodeGenTest, StoresWidenNumbers) {
    const Type floats = Type::array(FLOAT);
    expectOutput("7.000000000000000\n8.000000000000000\n1.000000000000000\n",
                 mut("a", floats, array(FLOAT, real(0.5))),
                 setIndex(index(FLOAT, var("a"), num(0)), num(7)),
                 push(FLOAT, var("a"), num(8)),
                 print(index(FLOAT, var("a"), num(0))),
                 print(index(FLOAT, var("a"), num(1))),
                 mut("x", FLOAT, num(1)),
                 print(var("x")));
}

TEST_F(ArrayCodeGenTest, PushGrowsAndPopShrinks) {
    // for (x in [1..6]) push(a, x); the capacity grows from 0 to 4 to 8
    expectOutput("6\n6\n5\n21\n7\n",
                 mut("a", INTS, ints()),
                 mut("sum", INT, num(0)),
                 loop("x", INT, ints(1, 2, 3, 4, 5, 6), block(push(INT, var("a"), var("x")))),
                 print(len(INT, var("a"))),
                 loop("x", INT, var("a"), block(let("sum", INT, add(var("sum"), var("x"))))),
                 print(pop(INT, var("a"))),
                 print(len(INT, var("a"))),
                 print(var("sum")),
                 push(INT, var("a"), num(0)),
                 print(push(INT, var("a"), num(0))));
}

TEST_F(ArrayCodeGenTest, AssignedArrayIsIndependent) {
    expectOutput("9\n1\n3\n2\n5\n9\n",
                 mut("a", INTS, ints(1, 2)),
                 mut("b", INTS, var("a")),
                 setIndex(index(INT, var("a"), num(0)), num(9)),
                 print(index(INT, var("a"), num(0))),
                 print(index(INT, var("b"), num(0))),
                 print(push(INT, var("a"), num(3))),
                 print(len(INT, var("b"))),
                 setIndex(index(INT, var("b"), num(0)), num(5)),
                 print(index(INT, var("b"), num(0))),
                 print(index(INT, var("a"), num(0))));
}

TEST_F(ArrayCodeGenTest, PopFromSharedArrayKeepsTheOther) {
    expectOutput("2\n1\n2\n",
                 mut("a", INTS, ints(1, 2)),
                 let("b", INTS, var("a")),
                 print(pop(INT, var("a"))),
                 print(len(INT, var("a"))),
                 print(len(INT, var("b"))));
}

TEST_F(ArrayCodeGenTest, NestedArraysAreIndependent) {
    auto cell = [](const char* name, int i, int j) {
        return index(INT, index(INTS, var(name), num(i)), num(j));
    };
    expectOutput("9\n1\n1\n7\n3\n2\n",
                 mut("g", GRID, array(INTS, ints(1, 2), ints(3))),
                 let("copy", GRID, var("g")),
                 mut("row", INTS, index(INTS, var("g"), num(0))),
                 setIndex(cell("g", 0, 0), num(9)),
                 print(cell("g", 0, 0)),
                 print(cell("copy", 0, 0)),
                 print(index(INT, var("row"), num(0))),
                 // Storing row in g must not let later changes of row reach g
                 setIndex(index(INTS, var("g"), num(1)), var("row")),
                 setIndex(index(INT, var("row"), num(0)), num(7)),
                 print(index(INT, var("row"), num(0))),
                 print(push(INT, index(INTS, var("g"), num(1)), num(5))),
                 print(len(INT, var("row"))));
}

TEST_F(ArrayCodeGenTest, PoppedInnerArrayIsIndependentOfCopies) {
    expectOutput("8\n1\n",
                 mut("g", GRID, array(INTS, ints(1))),
                 let("copy", GRID, var("g")),
                 mut("row", INTS, pop(INTS, var("g"))),
                 setIndex(index(INT, var("row"), num(0)), num(8)),
                 print(index(INT, var("row"), num(0))),
                 print(index(INT, index(INTS, var("copy"), num(0)), num(0))));
}

TEST_F(ArrayCodeGenTest, ParameterDoesNotChangeTheCaller) {
    const Type signature = Type::function({INTS}, INTS);
    expectOutput("1\n5\n",
                 mut("a", INTS, ints(1)),
                 let("f", signature,
                     fn({{"p", true, {}, INTS}}, {}, INTS,
                        block(setIndex(index(INT, var("p"), num(0)), num(5)), ret(var("p"))))),
                 let("b", INTS, call(signature, var("f"), var("a"))),
                 print(index(INT, var("a"), num(0))),
                 print(index(INT, var("b"), num(0))));
}

TEST_F(ArrayCodeGenTest, ImmutableCaptureKeepsTheOldArray) {
    const Type signature = Type::function({}, INTS);
    expectOutput("1\n9\n",
                 mut("a", INTS, ints(1)),
                 let("f", signature, fn({}, {}, INTS, block(ret(var("a"))))),
                 setIndex(index(INT, var("a"), num(0)), num(9)),
                 print(index(INT, call(signature, var("f")), num(0))),
                 print(index(INT, var("a"), num(0))));
}

TEST_F(ArrayCodeGenTest, MutableCaptureSharesTheVariable) {
    const Type get = Type::function({}, INTS);
    const Type grow = Type::function({}, INT);
    expectOutput("2\n2\n1\n4\n",
                 shared(mut("a", INTS, ints(1))),
                 let("grow", grow, fn({}, {"a"}, INT, push(INT, var("a"), num(4)))),
                 let("get", get, fn({}, {"a"}, INTS, block(ret(var("a"))))),
                 print(call(grow, var("grow"))),
                 print(len(INT, var("a"))),
                 let("b", INTS, call(get, var("get"))),
                 setIndex(index(INT, var("a"), num(0)), num(7)),
                 print(index(INT, var("b"), num(0))),
                 print(index(INT, var("b"), num(1))));
}

TEST_F(ArrayCodeGenTest, AssignmentAsFunctionResultIsShared) {
    const Type signature = Type::function({}, INTS);
    expectOutput("1\n3\n",
                 shared(mut("a", INTS, ints(0))),
                 let("reset", signature, fn({}, {"a"}, INTS, let("a", INTS, ints(1, 2)))),
                 let("b", INTS, call(signature, var("reset"))),
                 setIndex(index(INT, var("a"), num(0)), num(9)),
                 print(index(INT, var("b"), num(0))),
                 shared(mut("g", GRID, array(INTS, ints(0)))),
                 let("put", signature, fn({}, {"g"}, INTS, setIndex(index(INTS, var("g"), num(0)), ints(3)))),
                 let("c", INTS, call(signature, var("put"))),
                 setIndex(index(INT, index(INTS, var("g"), num(0)), num(0)), num(9)),
                 print(index(INT, var("c"), num(0))));
}

TEST_F(ArrayCodeGenTest, IndexAndValueRunBeforeTheArrayIsRead) {
    const Type grow = Type::function({}, INT);
    auto growFn = [] {
        return fn({}, {"a"}, INT, block(push(INT, var("a"), num(2)), ret(num(1))));
    };
    expectOutput("5\n2\n1\n4\n",
                 shared(mut("a", INTS, ints(1))),
                 let("grow", grow, growFn()),
                 // a[grow()] = 5
                 setIndex(index(INT, var("a"), call(grow, var("grow"))), num(5)),
                 print(index(INT, var("a"), num(1))),
                 // Reading a[len] works when the index grows the array, and push(a, grow()) keeps both elements
                 let("a", INTS, ints(1)),
                 print(index(INT, var("a"), call(grow, var("grow")))),
                 push(INT, var("a"), call(grow, var("grow"))),
                 print(index(INT, var("a"), num(3))),
                 print(len(INT, var("a"))));
}

TEST_F(ArrayCodeGenTest, ForUsesTheArrayFromTheStart) {
    expectOutput("1\n2\n4\n",
                 mut("a", INTS, ints(1, 2)),
                 loop("x", INT, var("a"), block(push(INT, var("a"), var("x")), print(var("x")))),
                 print(len(INT, var("a"))));
}

TEST_F(ArrayCodeGenTest, ForOverNestedAndEmptyArrays) {
    expectOutput("1\n2\n3\n1\n",
                 mut("g", GRID, array(INTS, ints(1, 2), ints(), ints(3))),
                 mut("last", INTS, ints()),
                 loop("row", INTS, var("g"),
                      block(loop("x", INT, var("row"), block(print(var("x")))), let("last", INTS, var("row")))),
                 // last is the third row; changing it must not change g
                 push(INT, var("last"), num(4)),
                 print(len(INT, index(INTS, var("g"), num(2)))));
}

TEST_F(ArrayCodeGenTest, ReturnInsideFor) {
    const Type signature = Type::function({INTS}, INT);
    expectOutput("4\n0\n",
                 let("first", signature,
                     fn({{"p", false, {}, INTS}}, {}, INT, block(loop("x", INT, var("p"), block(ret(var("x"))))))),
                 print(call(signature, var("first"), ints(4, 5))),
                 print(call(signature, var("first"), ints())));
}

TEST_F(ArrayCodeGenTest, IndexOutOfRange) {
    expectError("1\n", "test.k:3:8: error: index 5 is out of range for an array of length 3\n",
                print(num(1)), let("a", INTS, ints(1, 2, 3)), print(index(INT, var("a"), num(5), at(3, 8))), print(num(2)));
    expectError("", "test.k:1:2: error: index -1 is out of range for an array of length 1\n",
                print(index(INT, ints(1), num(-1), at(1, 2))));
    expectError("", "test.k:1:2: error: index 0 is out of range for an array of length 0\n",
                print(index(INT, ints(), num(0), at(1, 2))));
}

TEST_F(ArrayCodeGenTest, ElementAssignmentOutOfRange) {
    expectError("", "test.k:2:5: error: index 1 is out of range for an array of length 1\n",
                mut("a", INTS, ints(1)), setIndex(index(INT, var("a"), num(1), at(2, 5)), num(0)));
}

TEST_F(ArrayCodeGenTest, AllIndexesRunBeforeTheError) {
    const Type signature = Type::function({}, INT);
    expectError("7\n", "test.k:1:2: error: index 9 is out of range for an array of length 1\n",
                let("g", GRID, array(INTS, ints(1))),
                let("f", signature, fn({}, {}, INT, block(print(num(7)), ret(num(0))))),
                print(index(INT, index(INTS, var("g"), num(9), at(1, 2)), call(signature, var("f")), at(1, 5))));
}

TEST_F(ArrayCodeGenTest, PopFromEmptyArray) {
    expectError("", "test.k:4:4: error: cannot pop from an empty array\n",
                mut("a", INTS, ints()), pop(INT, var("a"), at(4, 4)));
}

TEST_F(ArrayCodeGenTest, ImportedArrayIsTheSameVariable) {
    auto exporter = std::make_unique<ProgramAST>(list<ASTNode>(
        Node(std::make_unique<ExportStmtAST>(ExportType::Assignment, std::vector<ExportedSymbol>{},
                                             shared(mut("a", INTS, ints(1))), SourceLocation{}))));
    exporter->setModulePath("m.k");
    auto import = [](bool isMut) {
        auto imp = std::make_unique<ImportStmtAST>("m", ImportType::Named,
            std::vector<ImportedSymbol>{{"a", "", isMut}}, "", SourceLocation{});
        imp->setResolvedPath("m.k");
        return list<ImportStmtAST>(std::move(imp));
    };
    auto changer = std::make_unique<ProgramAST>(import(true), list<ASTNode>(
        Node(let("b", INTS, var("a"))), Node(push(INT, var("a"), num(2))), print(len(INT, var("b")))));
    changer->setModulePath("changer.k");
    auto reader = std::make_unique<ProgramAST>(import(false), list<ASTNode>(print(len(INT, var("a")))));
    reader->setModulePath("reader.k");
    expectOutput("1\n2\n", std::move(exporter), std::move(changer), std::move(reader));
}

// The header and the elements of an array are one block each

TEST_F(ArrayCodeGenTest, ReleasesTemporaryArrays) {
    countAllocations = true;
    expectOutput("2\n4\n2\n14 14\n",
                 ints(1, 2),
                 print(len(INT, ints(1, 2))),
                 print(index(INT, index(INTS, array(INTS, ints(3), ints(4)), num(1)), num(0))),
                 // The element outlives the array that held it
                 print(index(INT, index(INTS, array(INTS, ints(2)), num(0)), num(0))));
}

TEST_F(ArrayCodeGenTest, ReleasesReplacedAndPoppedElements) {
    countAllocations = true;
    expectOutput("8 8\n",
                 mut("g", GRID, array(INTS, ints(1), ints(2))),
                 setIndex(index(INTS, var("g"), num(0)), ints(3)),
                 setIndex(index(INTS, var("g"), num(0)), index(INTS, var("g"), num(1))),
                 pop(INTS, var("g")));
}

TEST_F(ArrayCodeGenTest, CopiesOnlyWhileAnotherReferenceExists) {
    countAllocations = true;
    // The references of the loop and of the block have ended
    expectOutput("2 2\n",
                 mut("a", INTS, ints(1)),
                 loop("x", INT, var("a"), block(let("b", INTS, var("a")))),
                 push(INT, var("a"), num(2)));
    // b still refers to the array, so the first change copies it and the second does not
    expectOutput("4 4\n",
                 mut("a", INTS, ints(1)),
                 let("b", INTS, var("a")),
                 push(INT, var("a"), num(2)),
                 push(INT, var("a"), num(3)));
}

TEST_F(ArrayCodeGenTest, CopyReleasesItsElements) {
    countAllocations = true;
    // Copies the outer array and then the first inner one
    expectOutput("1\n10 10\n",
                 mut("g", GRID, array(INTS, ints(1), ints(2))),
                 let("h", GRID, var("g")),
                 setIndex(index(INT, index(INTS, var("g"), num(0)), num(0)), num(5)),
                 print(index(INT, index(INTS, var("h"), num(0)), num(0))));
}

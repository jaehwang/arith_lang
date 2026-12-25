#include <gtest/gtest.h>
#include "lexer.h"
#include "parser.h"
#include "ast.h"
#include "function_ast.h"
#include "codegen.h"
#include "llvm_compat.h"
#include "llvm/IR/Verifier.h"
#include "llvm/IR/Constants.h"

void initializeCodeGen(const std::string& moduleName, const std::string& sourceFile = "");
CodeGen& getCodeGen();

class CodeGenTest : public ::testing::Test {
protected:
    void SetUp() override {
    }
    
    void TearDown() override {
    }
};

// Unfinished blocks are the case where LLVM versions differ (llvm_compat.h)
TEST_F(CodeGenTest, IsTerminatedOnlyAfterTerminator) {
    llvm::LLVMContext context;
    llvm::Module module("test_module_terminated", context);
    llvm::IRBuilder<> builder(context);
    auto* func = llvm::Function::Create(llvm::FunctionType::get(builder.getVoidTy(), false),
                                        llvm::Function::ExternalLinkage, "test_func", &module);
    auto* block = llvm::BasicBlock::Create(context, "entry", func);
    builder.SetInsertPoint(block);

    EXPECT_FALSE(isTerminated(*block));
    builder.CreateAlloca(builder.getInt64Ty());
    EXPECT_FALSE(isTerminated(*block));
    builder.CreateRetVoid();
    EXPECT_TRUE(isTerminated(*block));
}

TEST_F(CodeGenTest, NumberExpressionCodegen) {
    initializeCodeGen("test_module_num");
    auto numExpr = std::make_unique<NumberExprAST>(42.0);
    
    auto func = llvm::Function::Create(
        llvm::FunctionType::get(llvm::Type::getDoubleTy(getCodeGen().getContext()), false),
        llvm::Function::ExternalLinkage, "test_func", &getCodeGen().getModule());
    
    auto entry = llvm::BasicBlock::Create(getCodeGen().getContext(), "entry", func);
    getCodeGen().getBuilder().SetInsertPoint(entry);
    
    auto value = numExpr->codegen();
    ASSERT_NE(value, nullptr);
    
    // Check if it's a constant with the expected value
    auto constant = llvm::dyn_cast<llvm::ConstantFP>(value);
    ASSERT_NE(constant, nullptr);
    EXPECT_DOUBLE_EQ(constant->getValueAPF().convertToDouble(), 42.0);
    
    getCodeGen().getBuilder().CreateRet(value);
    
    ASSERT_FALSE(llvm::verifyFunction(*func, &llvm::errs()));
}

TEST_F(CodeGenTest, BinaryExpressionAddCodegen) {
    initializeCodeGen("test_module_add");
    auto left = std::make_unique<NumberExprAST>(10.0);
    auto right = std::make_unique<NumberExprAST>(5.0);
    auto binExpr = std::make_unique<BinaryExprAST>('+', std::move(left), std::move(right));
    
    auto func = llvm::Function::Create(
        llvm::FunctionType::get(llvm::Type::getDoubleTy(getCodeGen().getContext()), false),
        llvm::Function::ExternalLinkage, "test_func", &getCodeGen().getModule());
    
    auto entry = llvm::BasicBlock::Create(getCodeGen().getContext(), "entry", func);
    getCodeGen().getBuilder().SetInsertPoint(entry);
    
    auto value = binExpr->codegen();
    ASSERT_NE(value, nullptr);
    
    // Check that it's an FAdd instruction
    EXPECT_TRUE(value->getType()->isDoubleTy());
    
    getCodeGen().getBuilder().CreateRet(value);
    
    ASSERT_FALSE(llvm::verifyFunction(*func, &llvm::errs()));
}

TEST_F(CodeGenTest, BinaryExpressionSubCodegen) {
    initializeCodeGen("test_module_sub");
    auto left = std::make_unique<NumberExprAST>(10.0);
    auto right = std::make_unique<NumberExprAST>(3.0);
    auto binExpr = std::make_unique<BinaryExprAST>('-', std::move(left), std::move(right));
    
    auto func = llvm::Function::Create(
        llvm::FunctionType::get(llvm::Type::getDoubleTy(getCodeGen().getContext()), false),
        llvm::Function::ExternalLinkage, "test_func", &getCodeGen().getModule());
    
    auto entry = llvm::BasicBlock::Create(getCodeGen().getContext(), "entry", func);
    getCodeGen().getBuilder().SetInsertPoint(entry);
    
    auto value = binExpr->codegen();
    ASSERT_NE(value, nullptr);
    
    getCodeGen().getBuilder().CreateRet(value);
    
    ASSERT_FALSE(llvm::verifyFunction(*func, &llvm::errs()));
    
    // IR generation successful
}

TEST_F(CodeGenTest, BinaryExpressionMulCodegen) {
    initializeCodeGen("test_module_mul");
    auto left = std::make_unique<NumberExprAST>(4.0);
    auto right = std::make_unique<NumberExprAST>(5.0);
    auto binExpr = std::make_unique<BinaryExprAST>('*', std::move(left), std::move(right));
    
    auto func = llvm::Function::Create(
        llvm::FunctionType::get(llvm::Type::getDoubleTy(getCodeGen().getContext()), false),
        llvm::Function::ExternalLinkage, "test_func", &getCodeGen().getModule());
    
    auto entry = llvm::BasicBlock::Create(getCodeGen().getContext(), "entry", func);
    getCodeGen().getBuilder().SetInsertPoint(entry);
    
    auto value = binExpr->codegen();
    ASSERT_NE(value, nullptr);
    
    getCodeGen().getBuilder().CreateRet(value);
    
    ASSERT_FALSE(llvm::verifyFunction(*func, &llvm::errs()));
    
    // IR generation successful
}

TEST_F(CodeGenTest, BinaryExpressionDivCodegen) {
    initializeCodeGen("test_module_div");
    auto left = std::make_unique<NumberExprAST>(20.0);
    auto right = std::make_unique<NumberExprAST>(4.0);
    auto binExpr = std::make_unique<BinaryExprAST>('/', std::move(left), std::move(right));
    
    auto func = llvm::Function::Create(
        llvm::FunctionType::get(llvm::Type::getDoubleTy(getCodeGen().getContext()), false),
        llvm::Function::ExternalLinkage, "test_func", &getCodeGen().getModule());
    
    auto entry = llvm::BasicBlock::Create(getCodeGen().getContext(), "entry", func);
    getCodeGen().getBuilder().SetInsertPoint(entry);
    
    auto value = binExpr->codegen();
    ASSERT_NE(value, nullptr);
    
    getCodeGen().getBuilder().CreateRet(value);
    
    ASSERT_FALSE(llvm::verifyFunction(*func, &llvm::errs()));
    
    // IR generation successful
}

TEST_F(CodeGenTest, VariableAssignmentAndAccess) {
    initializeCodeGen("test_module_var");
    auto assignExpr = std::make_unique<AssignmentExprAST>("x", std::make_unique<NumberExprAST>(42.0));
    auto varExpr = std::make_unique<VariableExprAST>("x");
    
    auto func = llvm::Function::Create(
        llvm::FunctionType::get(llvm::Type::getDoubleTy(getCodeGen().getContext()), false),
        llvm::Function::ExternalLinkage, "test_func", &getCodeGen().getModule());
    
    auto entry = llvm::BasicBlock::Create(getCodeGen().getContext(), "entry", func);
    getCodeGen().getBuilder().SetInsertPoint(entry);
    
    auto assignValue = assignExpr->codegen();
    ASSERT_NE(assignValue, nullptr);
    
    auto varValue = varExpr->codegen();
    ASSERT_NE(varValue, nullptr);
    
    getCodeGen().getBuilder().CreateRet(varValue);
    
    ASSERT_FALSE(llvm::verifyFunction(*func, &llvm::errs()));
    
    // IR generation successful
}

TEST_F(CodeGenTest, ComparisonOperators) {
    initializeCodeGen("test_module_cmp");
    struct TestCase {
        char op;
        double left;
        double right;
        double expected;
    };
    
    std::vector<TestCase> testCases = {
        {'>', 5.0, 3.0, 1.0},
        {'>', 3.0, 5.0, 0.0},
        {'<', 3.0, 5.0, 1.0},
        {'<', 5.0, 3.0, 0.0}
    };
    
    for (const auto& testCase : testCases) {
        auto left = std::make_unique<NumberExprAST>(testCase.left);
        auto right = std::make_unique<NumberExprAST>(testCase.right);
        auto binExpr = std::make_unique<BinaryExprAST>(testCase.op, std::move(left), std::move(right));
        
        auto func = llvm::Function::Create(
            llvm::FunctionType::get(llvm::Type::getDoubleTy(getCodeGen().getContext()), false),
            llvm::Function::ExternalLinkage, "test_func", &getCodeGen().getModule());
        
        auto entry = llvm::BasicBlock::Create(getCodeGen().getContext(), "entry", func);
        getCodeGen().getBuilder().SetInsertPoint(entry);
        
        auto value = binExpr->codegen();
        ASSERT_NE(value, nullptr);
        
        // Comparisons produce Bool (i1)
        auto* result = llvm::dyn_cast<llvm::ConstantInt>(value);
        ASSERT_NE(result, nullptr);
        EXPECT_TRUE(result->getType()->isIntegerTy(1));
        EXPECT_EQ(result->isOne(), testCase.expected == 1.0);
        
        getCodeGen().getBuilder().CreateRet(getCodeGen().toFloat(value));
        
        ASSERT_FALSE(llvm::verifyFunction(*func, &llvm::errs()));
    }
}

TEST_F(CodeGenTest, PrintStatementCodegen) {
    initializeCodeGen("test_module_print");
    auto printStmt = std::make_unique<PrintStmtAST>(std::make_unique<NumberExprAST>(123.0));
    
    auto func = llvm::Function::Create(
        llvm::FunctionType::get(llvm::Type::getDoubleTy(getCodeGen().getContext()), false),
        llvm::Function::ExternalLinkage, "test_func", &getCodeGen().getModule());
    
    auto entry = llvm::BasicBlock::Create(getCodeGen().getContext(), "entry", func);
    getCodeGen().getBuilder().SetInsertPoint(entry);
    
    auto value = printStmt->codegen();
    ASSERT_NE(value, nullptr);
    
    getCodeGen().getBuilder().CreateRet(llvm::ConstantFP::get(getCodeGen().getContext(), llvm::APFloat(0.0)));
    
    ASSERT_FALSE(llvm::verifyFunction(*func, &llvm::errs()));
}

TEST_F(CodeGenTest, IfStatementCodegen) {
    initializeCodeGen("test_module_if");
    auto condition = std::make_unique<BinaryExprAST>('>', 
        std::make_unique<NumberExprAST>(5.0), 
        std::make_unique<NumberExprAST>(3.0));
    
    auto thenStmt = std::make_unique<AssignmentExprAST>("result", std::make_unique<NumberExprAST>(1.0));
    auto elseStmt = std::make_unique<AssignmentExprAST>("result", std::make_unique<NumberExprAST>(0.0));
    
    auto ifStmt = std::make_unique<IfStmtAST>(std::move(condition), std::move(thenStmt), std::move(elseStmt));
    
    auto func = llvm::Function::Create(
        llvm::FunctionType::get(llvm::Type::getDoubleTy(getCodeGen().getContext()), false),
        llvm::Function::ExternalLinkage, "test_func", &getCodeGen().getModule());
    
    auto entry = llvm::BasicBlock::Create(getCodeGen().getContext(), "entry", func);
    getCodeGen().getBuilder().SetInsertPoint(entry);
    
    auto value = ifStmt->codegen();
    ASSERT_NE(value, nullptr);
    getCodeGen().getBuilder().CreateRet(value);
    
    ASSERT_FALSE(llvm::verifyFunction(*func, &llvm::errs()));
    
    // IR generation successful
}

TEST_F(CodeGenTest, WhileStatementCodegen) {
    initializeCodeGen("test_module_while");
    
    // Create a simple while(0) loop that should never execute
    auto condition = std::make_unique<NumberExprAST>(0.0);  // false condition
    auto body = std::make_unique<AssignmentExprAST>("x", std::make_unique<NumberExprAST>(1.0));
    
    auto whileStmt = std::make_unique<WhileStmtAST>(std::move(condition), std::move(body));
    
    auto func = llvm::Function::Create(
        llvm::FunctionType::get(llvm::Type::getDoubleTy(getCodeGen().getContext()), false),
        llvm::Function::ExternalLinkage, "test_func", &getCodeGen().getModule());
    
    auto entry = llvm::BasicBlock::Create(getCodeGen().getContext(), "entry", func);
    getCodeGen().getBuilder().SetInsertPoint(entry);
    
    auto value = whileStmt->codegen();
    ASSERT_NE(value, nullptr);
    
    getCodeGen().getBuilder().CreateRet(value);
    
    ASSERT_FALSE(llvm::verifyFunction(*func, &llvm::errs()));
    
    // IR generation successful
}

TEST_F(CodeGenTest, BlockStatementCodegen) {
    initializeCodeGen("test_module_block");
    
    std::vector<std::unique_ptr<ASTNode>> stmts;
    stmts.push_back(std::make_unique<AssignmentExprAST>("x", std::make_unique<NumberExprAST>(10.0)));
    stmts.push_back(std::make_unique<AssignmentExprAST>("y", std::make_unique<NumberExprAST>(5.0)));
    stmts.push_back(std::make_unique<AssignmentExprAST>("result", 
        std::make_unique<BinaryExprAST>('+', 
            std::make_unique<VariableExprAST>("x"), 
            std::make_unique<VariableExprAST>("y"))));
    
    auto block = std::make_unique<BlockAST>(std::move(stmts));
    
    auto func = llvm::Function::Create(
        llvm::FunctionType::get(llvm::Type::getDoubleTy(getCodeGen().getContext()), false),
        llvm::Function::ExternalLinkage, "test_func", &getCodeGen().getModule());
    
    auto entry = llvm::BasicBlock::Create(getCodeGen().getContext(), "entry", func);
    getCodeGen().getBuilder().SetInsertPoint(entry);
    
    auto value = block->codegen();
    ASSERT_NE(value, nullptr);
    // The value of the block should be the last statement's value; return it directly
    getCodeGen().getBuilder().CreateRet(value);
    
    ASSERT_FALSE(llvm::verifyFunction(*func, &llvm::errs()));
    
    // IR generation successful
}

// ---- Int / Float / Bool code generation ----

namespace {
std::unique_ptr<ExprAST> I(std::int64_t v) { return std::make_unique<IntExprAST>(v); }
std::unique_ptr<ExprAST> F(double v) { return std::make_unique<NumberExprAST>(v); }
std::unique_ptr<ExprAST> B(bool v) { return std::make_unique<BoolExprAST>(v); }
std::unique_ptr<ExprAST> Var(const std::string& n) { return std::make_unique<VariableExprAST>(n); }
std::unique_ptr<ExprAST> Bin(int op, std::unique_ptr<ExprAST> l, std::unique_ptr<ExprAST> r) {
    return std::make_unique<BinaryExprAST>(op, std::move(l), std::move(r));
}
std::unique_ptr<ExprAST> Cast(CastTarget t, std::unique_ptr<ExprAST> e) {
    return std::make_unique<TypeCastExprAST>(t, std::move(e));
}
std::unique_ptr<AssignmentExprAST> Assign(const std::string& n, std::unique_ptr<ExprAST> v, bool mut = false) {
    return std::make_unique<AssignmentExprAST>(n, std::move(v), mut, AssignmentType::DECLARATION);
}
} // namespace

class TypedCodeGenTest : public ::testing::Test {
protected:
    llvm::Function* func = nullptr;

    void SetUp() override {
        initializeCodeGen("typed");
        auto& cg = getCodeGen();
        func = llvm::Function::Create(
            llvm::FunctionType::get(llvm::Type::getVoidTy(cg.getContext()), false),
            llvm::Function::ExternalLinkage, "test_func", &cg.getModule());
        cg.getBuilder().SetInsertPoint(llvm::BasicBlock::Create(cg.getContext(), "entry", func));
    }

    // Finish the function, verify the whole module and return its IR text
    std::string finish() {
        getCodeGen().getBuilder().CreateRetVoid();
        std::string ir;
        llvm::raw_string_ostream os(ir);
        EXPECT_FALSE(llvm::verifyModule(getCodeGen().getModule(), &os)) << os.str();
        ir.clear();
        getCodeGen().getModule().print(os, nullptr);
        return os.str();
    }

    void expectInt(std::unique_ptr<ExprAST> e, std::int64_t expected) {
        auto* c = llvm::dyn_cast<llvm::ConstantInt>(e->codegen());
        ASSERT_NE(c, nullptr);
        EXPECT_TRUE(c->getType()->isIntegerTy(64));
        EXPECT_EQ(c->getSExtValue(), expected);
    }
    void expectBool(std::unique_ptr<ExprAST> e, bool expected) {
        auto* c = llvm::dyn_cast<llvm::ConstantInt>(e->codegen());
        ASSERT_NE(c, nullptr);
        EXPECT_TRUE(c->getType()->isIntegerTy(1));
        EXPECT_EQ(c->isOne(), expected);
    }
    void expectFloat(std::unique_ptr<ExprAST> e, double expected) {
        auto* c = llvm::dyn_cast<llvm::ConstantFP>(e->codegen());
        ASSERT_NE(c, nullptr);
        EXPECT_DOUBLE_EQ(c->getValueAPF().convertToDouble(), expected);
    }
};

TEST_F(TypedCodeGenTest, ArithmeticPromotion) {
    expectInt(Bin('+', I(2), I(3)), 5);
    expectInt(Bin('-', I(2), I(3)), -1);
    expectInt(Bin('*', I(3037000500), I(2)), 6074001000);
    expectInt(Bin('+', B(true), B(true)), 2);
    expectInt(Bin('+', B(true), I(1)), 2);
    expectFloat(Bin('+', I(1), F(0.5)), 1.5);
    expectFloat(Bin('*', F(0.5), B(true)), 0.5);
}

TEST_F(TypedCodeGenTest, DivisionIsAlwaysFloat) {
    expectFloat(Bin('/', I(1), I(2)), 0.5);
    expectFloat(Bin('/', B(true), I(4)), 0.25);
}

TEST_F(TypedCodeGenTest, UnaryMinus) {
    expectInt(std::make_unique<UnaryExprAST>('-', I(5)), -5);
    expectInt(std::make_unique<UnaryExprAST>('-', B(true)), -1);
    expectFloat(std::make_unique<UnaryExprAST>('-', F(1.5)), -1.5);
}

TEST_F(TypedCodeGenTest, ComparisonsReturnBool) {
    expectBool(Bin(TOK_LT, I(-1), I(1)), true);
    expectBool(Bin(TOK_GT, B(true), B(false)), true);
    expectBool(Bin(TOK_EQ, I(1), F(1.0)), true);
    expectBool(Bin(TOK_NEQ, B(true), I(1)), false);
    // Not representable as double: must be compared as integers
    expectBool(Bin(TOK_EQ, I(9007199254740993), I(9007199254740992)), false);
}

TEST_F(TypedCodeGenTest, Casts) {
    expectInt(Cast(CastTarget::Int, B(true)), 1);
    expectFloat(Cast(CastTarget::Float, B(true)), 1.0);
    expectFloat(Cast(CastTarget::Float, I(3)), 3.0);
    expectBool(Cast(CastTarget::Bool, I(-2)), true);
    expectBool(Cast(CastTarget::Bool, F(0.0)), false);
    auto* v = Cast(CastTarget::Int, F(-2.9))->codegen();
    EXPECT_TRUE(v->getType()->isIntegerTy(64));
    EXPECT_NE(finish().find("llvm.fptosi.sat.i64.f64"), std::string::npos);
}

TEST_F(TypedCodeGenTest, VariablesKeepTheirType) {
    Assign("i", I(1))->codegen();
    Assign("b", B(true))->codegen();
    EXPECT_TRUE(Var("i")->codegen()->getType()->isIntegerTy(64));
    EXPECT_TRUE(Var("b")->codegen()->getType()->isIntegerTy(1));
    // Assigning Int to a mutable Float promotes; the variable stays Float
    Assign("f", F(1.0), true)->codegen();
    EXPECT_TRUE(Assign("f", I(2))->codegen()->getType()->isDoubleTy());
    EXPECT_TRUE(Var("f")->codegen()->getType()->isDoubleTy());
    // Narrowing without a cast is rejected
    Assign("m", I(1), true)->codegen();
    EXPECT_THROW(Assign("m", F(0.5))->codegen(), std::runtime_error);
    finish();
}

TEST_F(TypedCodeGenTest, PrintFormats) {
    PrintStmtAST(I(42)).codegen();
    PrintStmtAST(F(0.5)).codegen();
    PrintStmtAST(B(true)).codegen();
    std::vector<std::unique_ptr<ExprAST>> args;
    args.push_back(F(1.5));
    args.push_back(I(2));
    PrintStmtAST(std::make_unique<StringLiteralAST>("%d %.2f"), std::move(args)).codegen();
    std::string ir = finish();
    EXPECT_NE(ir.find("%lld\\0A"), std::string::npos);
    EXPECT_NE(ir.find("%.15f\\0A"), std::string::npos);
    EXPECT_NE(ir.find("true\\00"), std::string::npos);
    EXPECT_NE(ir.find("%lld %.2f"), std::string::npos);
    EXPECT_NE(ir.find("double 2.000000e+00"), std::string::npos);
}

TEST_F(TypedCodeGenTest, PrintStringVariableHasNoNewline) {
    Assign("s", std::make_unique<StringLiteralAST>("hi"))->codegen();
    PrintStmtAST(Var("s")).codegen();
    std::string ir = finish();
    EXPECT_NE(ir.find("c\"%s\\00\""), std::string::npos);
    EXPECT_EQ(ir.find("%s\\0A"), std::string::npos);
}

TEST_F(TypedCodeGenTest, ClosureCapturesKeepType) {
    auto n = Assign("n", I(1), true);
    *n->inCellFlag() = true;  // the type checker does this for a variable that is captured with mut()
    n->codegen();
    Assign("k", B(true))->codegen();
    // fn() mut(n) { n = n + 1; return k; }
    std::vector<std::unique_ptr<ASTNode>> body;
    body.push_back(Assign("n", Bin('+', Var("n"), I(1))));
    body.push_back(std::make_unique<ReturnStmtAST>(Var("k"), SourceLocation{}));
    std::vector<CapturedVariable> caps(1);
    caps[0].name = "n";
    FunctionLiteralAST fn({}, std::move(caps), std::make_unique<BlockAST>(std::move(body)), false, SourceLocation{});
    ASSERT_NE(fn.codegen(), nullptr);
    std::string ir = finish();
    // n is in one cell: written by its declaration, read directly by the closure
    EXPECT_NE(ir.find("store i64 1, ptr %n_var"), std::string::npos);
    EXPECT_NE(ir.find("%n = load i64, ptr %n_var"), std::string::npos);
    EXPECT_NE(ir.find("%k_cap = load i1"), std::string::npos);
    // The closure releases the cell, and only that
    const auto drop = ir.find("define internal void @__drop__fn_");
    ASSERT_NE(drop, std::string::npos);
    const std::string body_ir = ir.substr(drop, ir.find("}", drop) - drop);
    EXPECT_NE(body_ir.find("call void @__release(ptr %n)"), std::string::npos);
    EXPECT_EQ(body_ir.find("%k"), std::string::npos);
}

TEST_F(TypedCodeGenTest, MutCaptureNeedsACell) {
    Assign("n", I(1), true)->codegen();
    std::vector<CapturedVariable> caps(1);
    caps[0].name = "n";
    FunctionLiteralAST fn({}, std::move(caps), Var("n"), true, SourceLocation{});
    EXPECT_THROW(fn.codegen(), std::runtime_error);
    finish();
}

TEST_F(TypedCodeGenTest, RecursiveFunctionDoesNotAllocate) {
    // f = fn(x) => f(x);
    std::vector<std::unique_ptr<ExprAST>> args;
    args.push_back(Var("x"));
    auto call = std::make_unique<FunctionCallAST>(Var("f"), std::move(args), SourceLocation{});
    std::vector<FunctionParameter> params(1);
    params[0].name = "x";
    const Type signature = Type::function({TypeKind::Float}, TypeKind::Float);
    call->setSignature(signature);
    auto f = Assign("f", std::make_unique<FunctionLiteralAST>(std::move(params), std::vector<CapturedVariable>{},
                                                              std::move(call), true, SourceLocation{}));
    f->setVariableType(signature);
    ASSERT_NE(f->codegen(), nullptr);
    std::string ir = finish();
    const auto code = ir.find("define internal double @__fn_");
    ASSERT_NE(code, std::string::npos);
    EXPECT_EQ(ir.substr(code, ir.find("}", code) - code).find("@malloc"), std::string::npos);
}

TEST_F(TypedCodeGenTest, IfWithReturningBranchIsValid) {
    // fn(x) { if (x) { return 1; } else { x2 = true; } return 2; }
    auto block = [](std::unique_ptr<ASTNode> n) {
        std::vector<std::unique_ptr<ASTNode>> v;
        v.push_back(std::move(n));
        return std::make_unique<BlockAST>(std::move(v));
    };
    std::vector<std::unique_ptr<ASTNode>> body;
    body.push_back(std::make_unique<IfStmtAST>(
        Var("x"), block(std::make_unique<ReturnStmtAST>(I(1), SourceLocation{})), block(Assign("x2", B(true)))));
    body.push_back(std::make_unique<ReturnStmtAST>(I(2), SourceLocation{}));
    std::vector<FunctionParameter> params(1);
    params[0].name = "x";
    FunctionLiteralAST fn(std::move(params), {}, std::make_unique<BlockAST>(std::move(body)), false, SourceLocation{});
    ASSERT_NE(fn.codegen(), nullptr);
    finish();
}

TEST_F(TypedCodeGenTest, ModulesShareOnlyExportedVariables) {
    // Module "a": export mut v = 1; hidden = 2;
    std::vector<std::unique_ptr<ASTNode>> a;
    auto v = Assign("v", I(1), true);
    *v->inCellFlag() = true;  // the type checker does this for an exported mut variable
    a.push_back(std::make_unique<ExportStmtAST>(ExportType::Assignment, std::vector<ExportedSymbol>{}, std::move(v),
                                                SourceLocation{}));
    a.push_back(Assign("hidden", I(2)));
    ProgramAST moduleA(std::move(a));
    moduleA.setModulePath("a");
    ASSERT_NE(moduleA.codegen(), nullptr);
    EXPECT_EQ(getCodeGen().getVariable("v"), nullptr);
    EXPECT_EQ(getCodeGen().getVariable("hidden"), nullptr);

    // Module "b": import { mut v as x } from "a"; x = 5;
    std::vector<std::unique_ptr<ImportStmtAST>> imports;
    imports.push_back(std::make_unique<ImportStmtAST>(
        "a", ImportType::Named, std::vector<ImportedSymbol>{{"v", "x", true, SourceLocation{}}}, "", SourceLocation{}));
    imports.back()->setResolvedPath("a");
    std::vector<std::unique_ptr<ASTNode>> b;
    b.push_back(Assign("x", I(5)));
    ProgramAST moduleB(std::move(imports), std::move(b));
    moduleB.setModulePath("b");
    ASSERT_NE(moduleB.codegen(), nullptr);

    std::string ir = finish();
    EXPECT_NE(ir.find("store i64 1, ptr %v_var"), std::string::npos);
    EXPECT_NE(ir.find("store i64 5, ptr %v_var"), std::string::npos);
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
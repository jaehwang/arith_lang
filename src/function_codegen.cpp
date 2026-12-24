#include "function_ast.h"
#include "array_ast.h"
#include "array_runtime.h"
#include "codegen.h"
#include "memory_runtime.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/BasicBlock.h"
#include "llvm/IR/Type.h"
#include "llvm/IR/Constants.h"
#include <algorithm>
#include <set>
#include <string>
#include <vector>

// Forward declaration (defined in codegen.cpp)
CodeGen& getCodeGen();
// Defined in array_codegen.cpp
llvm::Value* codegenArrayBuiltin(const FunctionCallAST& call);

// Counter for generating unique function names
static int fnCounter = 0;

static std::vector<std::string> freeRefsOf(const FunctionLiteralAST* fn);

namespace {
// Collects names that are read while no local declaration of them is in scope.
// AIDEV-NOTE: scopes must mirror type_check.cpp and BlockAST::codegen: a name is local only after its
// assignment, and only inside that block. Before that, a read refers to the enclosing function.
class FreeRefCollector {
public:
    std::vector<std::string> result; // unique, ordered by first use

    explicit FreeRefCollector(const FunctionLiteralAST* fn) {
        scopes.emplace_back();
        for (const auto& p : fn->getParams()) scopes.back().insert(p.name);
        for (const auto& c : fn->getCaptures()) scopes.back().insert(c.name);
        visit(fn->getBody());
    }

private:
    std::vector<std::set<std::string>> scopes;
    std::set<std::string> seen;

    void read(const std::string& name) {
        for (const auto& scope : scopes) {
            if (scope.count(name)) return;
        }
        if (seen.insert(name).second) result.push_back(name);
    }

    void visit(ASTNode* node) {
        if (!node) return;
        if (auto* v = dynamic_cast<VariableExprAST*>(node)) {
            read(v->getName());
        } else if (auto* assign = dynamic_cast<AssignmentExprAST*>(node)) {
            // A recursive function refers to itself, not to an outer variable of the same name
            auto* fn = dynamic_cast<FunctionLiteralAST*>(assign->getValue());
            const std::string& name = assign->getVarName();
            const bool isSelfRef = fn && !assign->isMutableDeclaration() && functionBodyReferencesVar(fn, name);
            if (isSelfRef) scopes.back().insert(name);
            visit(assign->getValue());
            scopes.back().insert(name);
        } else if (auto* bin = dynamic_cast<BinaryExprAST*>(node)) {
            visit(bin->getLHS());
            visit(bin->getRHS());
        } else if (auto* un = dynamic_cast<UnaryExprAST*>(node)) {
            visit(un->getOperand());
        } else if (auto* cast = dynamic_cast<TypeCastExprAST*>(node)) {
            visit(cast->getOperand());
        } else if (auto* call = dynamic_cast<FunctionCallAST*>(node)) {
            if (call->getBuiltin() == Builtin::None) visit(call->getCallee());
            for (const auto& arg : call->getArgs()) visit(arg.get());
        } else if (auto* fn = dynamic_cast<FunctionLiteralAST*>(node)) {
            // The enclosing function must capture what a nested function needs, to hand it on
            for (const auto& name : freeRefsOf(fn)) read(name);
            for (const auto& cap : fn->getCaptures()) read(cap.name);
        } else if (auto* block = dynamic_cast<BlockAST*>(node)) {
            scopes.emplace_back();
            for (const auto& stmt : block->getStatements()) visit(stmt.get());
            scopes.pop_back();
        } else if (auto* print = dynamic_cast<PrintStmtAST*>(node)) {
            visit(print->getFormatExpr());
            for (const auto& arg : print->getArgs()) visit(arg.get());
        } else if (auto* ret = dynamic_cast<ReturnStmtAST*>(node)) {
            visit(ret->getValue());
        } else if (auto* ifs = dynamic_cast<IfStmtAST*>(node)) {
            visit(ifs->getCondition());
            visit(ifs->getThenStmt());
            visit(ifs->getElseStmt());
        } else if (auto* wh = dynamic_cast<WhileStmtAST*>(node)) {
            visit(wh->getCondition());
            visit(wh->getBody());
        } else if (auto* loop = dynamic_cast<ForStmtAST*>(node)) {
            // The array is evaluated before the loop variable exists
            visit(loop->getIterable());
            scopes.emplace_back();
            scopes.back().insert(loop->getVarName());
            visit(loop->getBody());
            scopes.pop_back();
        } else if (auto* literal = dynamic_cast<ArrayLiteralAST*>(node)) {
            for (const auto& element : literal->getElements()) visit(element.get());
        } else if (auto* index = dynamic_cast<IndexExprAST*>(node)) {
            visit(index->getArray());
            visit(index->getIndex());
        } else if (auto* store = dynamic_cast<IndexAssignExprAST*>(node)) {
            // Changes an existing variable, so unlike an assignment it never makes the name local
            visit(store->getTarget());
            visit(store->getValue());
        }
    }
};
} // namespace

static std::vector<std::string> freeRefsOf(const FunctionLiteralAST* fn) {
    return FreeRefCollector(fn).result;
}

// Public utility: returns true if varName is a free variable of fn, directly or via a nested function.
bool functionBodyReferencesVar(const FunctionLiteralAST* fn, const std::string& varName) {
    auto refs = freeRefsOf(fn);
    return std::find(refs.begin(), refs.end(), varName) != refs.end();
}

// Compute the ordered list of immutable free variables for a function body.
// Free vars: see FreeRefCollector, limited to names that exist in the current outer CodeGen scope.
static std::vector<std::string> computeFreeVars(const FunctionLiteralAST* fn, CodeGen& cg) {
    std::vector<std::string> result;
    for (auto& name : freeRefsOf(fn)) {
        if (cg.getVariable(name)) result.push_back(std::move(name));
    }
    return result;
}

// AIDEV-NOTE: a function value is a closure object (specs/memory.md) with 8-byte payload fields:
//   [0]                    code address
//   [1 .. N_free]          values of the immutable free variables, stored with the variable's own type
//   [N_free+1 ..]          cells of the mut() captures, shared with the outer scope and other closures
// The code takes the closure itself as its LAST parameter. Captures are borrowed from it, and so is the function's own
// name in a recursive function.
namespace {
struct Capture {
    std::string name;
    llvm::Type* type;   // of the variable
    Type value_type;
    llvm::Value* value; // the value, or the cell of a mut() capture
    bool in_cell;
    SourceLocation location;

    bool isReference() const { return in_cell || value_type.isManaged(); }
};

// Drop function that releases the captured values and cells, or null if the closure has none to release
llvm::Function* closureDrop(const std::string& name, const std::vector<Capture>& captures) {
    if (std::none_of(captures.begin(), captures.end(), [](const Capture& c) { return c.isReference(); })) return nullptr;
    auto* drop = memory_runtime::createDrop(name);
    llvm::IRBuilder<> b(llvm::BasicBlock::Create(drop->getContext(), "entry", drop));
    for (size_t i = 0; i < captures.size(); ++i) {
        if (!captures[i].isReference()) continue;
        auto* field = memory_runtime::payload(b, drop->getArg(0), i + 1);
        memory_runtime::release(b, b.CreateLoad(b.getPtrTy(), field, captures[i].name));
    }
    b.CreateRetVoid();
    return drop;
}
} // namespace

llvm::Value* FunctionLiteralAST::codegen() {
    auto& cg = getCodeGen();
    auto& builder = cg.getBuilder();

    // The function's own name is no capture: in the body it stands for the closure that was called.
    // Take the name and clear it, or functions nested in the body would claim it as their own.
    const std::string selfRefVar = cg.getPendingSelfRefVar();
    cg.clearPendingSelfRefVar();

    // Evaluate the captures in the outer scope; the closure owns a reference to each
    std::vector<Capture> closed;
    for (const auto& name : computeFreeVars(this, cg)) {
        if (name == selfRefVar) continue;
        auto* type = cg.getVariableType(name);
        auto* value = builder.CreateLoad(type, cg.getVariable(name), name + "_snap");
        closed.push_back({name, type, cg.getValueType(name), value, false, SourceLocation{}});
        if (closed.back().value_type.isArray()) array_runtime::markShared(value);
    }
    for (const auto& cap : captures) {
        closed.push_back({cap.name, cg.getVariableType(cap.name), cg.getValueType(cap.name), cg.getCell(cap.name), true,
                          cap.location});
    }
    for (const auto& capture : closed) {
        if (capture.isReference()) memory_runtime::retain(builder, capture.value);
    }

    auto* savedBlock = builder.GetInsertBlock();
    auto* funcType = cg.toLLVMFunctionType(signature);
    const std::string fnName = "__fn_" + std::to_string(fnCounter++);
    auto* func = llvm::Function::Create(funcType, llvm::Function::InternalLinkage, fnName, cg.getModule());
    auto* closureArg = func->getArg(params.size());
    closureArg->setName("closure");
    builder.SetInsertPoint(llvm::BasicBlock::Create(cg.getContext(), "entry", func));

    cg.enterScope(/*is_function=*/true);

    for (size_t i = 0; i < params.size(); ++i) {
        func->getArg(i)->setName(params[i].name);
        cg.defineVariable(params[i].name, params[i].is_mutable, params[i].location, func->getArg(i),
                          signature.params[i], params[i].in_cell);
    }
    for (size_t i = 0; i < closed.size(); ++i) {
        const auto& capture = closed[i];
        auto* field = memory_runtime::payload(builder, closureArg, i + 1);
        if (capture.in_cell) {
            auto* cell = builder.CreateLoad(builder.getPtrTy(), field, capture.name + "_cell");
            cg.bindCell(capture.name, cell, capture.type, capture.location, capture.value_type);
        } else {
            auto* value = builder.CreateLoad(capture.type, field, capture.name + "_cap");
            builder.CreateStore(value, cg.declareVariable(capture.name, /*is_mutable=*/false, capture.location,
                                                          capture.type, capture.value_type));
        }
    }
    if (!selfRefVar.empty()) {
        builder.CreateStore(closureArg, cg.declareVariable(selfRefVar, /*is_mutable=*/false, SourceLocation{},
                                                           closureArg->getType(), signature));
    }

    llvm::Value* bodyVal = nullptr;
    if (is_expression_function) {
        auto* bodyExpr = dynamic_cast<ExprAST*>(body.get());
        if (bodyExpr) bodyVal = bodyExpr->codegen();
        // The variable or element that was assigned and the caller now hold the same object
        const bool isAssignment = dynamic_cast<AssignmentExprAST*>(bodyExpr) || dynamic_cast<IndexAssignExprAST*>(bodyExpr);
        if (bodyVal && isAssignment && signature.result->isArray()) array_runtime::markShared(bodyVal);
        if (bodyVal && isAssignment && signature.result->isManaged()) memory_runtime::retain(builder, bodyVal);
    } else {
        // Block-style: statements generate code; ReturnStmtAST emits ret directly
        body->codegen();
        if (!builder.GetInsertBlock()->getTerminator()) {
            cg.releaseFunction();
            // Fallthrough: implicit return of zero. The type checker allows it for numbers only;
            // for other results this block is unreachable.
            builder.CreateRet(llvm::Constant::getNullValue(funcType->getReturnType()));
        }
    }

    cg.exitScope();

    if (bodyVal) builder.CreateRet(cg.promoteTo(bodyVal, funcType->getReturnType()));

    // Build the closure in the outer function
    builder.SetInsertPoint(savedBlock);
    auto* closure = memory_runtime::allocate(builder, 8 * (closed.size() + 1), closureDrop("__drop" + fnName, closed),
                                             "closure");
    builder.CreateStore(func, memory_runtime::payload(builder, closure));
    for (size_t i = 0; i < closed.size(); ++i) {
        builder.CreateStore(closed[i].value, memory_runtime::payload(builder, closure, i + 1));
    }
    return closure;
}

llvm::Value* FunctionCallAST::codegen() {
    if (builtin != Builtin::None) return codegenArrayBuiltin(*this);

    auto& cg = getCodeGen();
    auto& builder = cg.getBuilder();

    // AIDEV-NOTE: the function may replace the variable that holds the closure, so the call normally keeps a reference.
    // A constant variable holds it until after the call, so the closure is borrowed. This is not only faster: a release
    // after the call needs stack space in every frame and would reduce the depth of recursion.
    auto* variable = dynamic_cast<VariableExprAST*>(callee.get());
    const bool isBorrowed = variable && cg.isConstant(variable->getName());

    llvm::Value* closure = isBorrowed ? cg.loadVariable(variable->getName(), variable->getNameLocation())
                                      : callee->codegen();
    if (!closure) return nullptr;
    if (!closure->getType()->isPointerTy()) {
        throw std::runtime_error("called value is not a function");
    }
    auto* code = builder.CreateLoad(builder.getPtrTy(), memory_runtime::payload(builder, closure), "code");

    // Codegen user arguments, widened to the parameter types
    auto* funcType = cg.toLLVMFunctionType(signature);
    std::vector<llvm::Value*> argValues;
    argValues.reserve(args.size() + 1);
    for (const auto& arg : args) {
        auto* v = arg->codegen();
        if (!v) return nullptr;
        argValues.push_back(cg.promoteTo(v, funcType->getParamType(argValues.size())));
    }
    argValues.push_back(closure);

    // The function releases its arguments
    auto* result = builder.CreateCall(funcType, code, argValues, "calltmp");
    if (!isBorrowed && returnsOwned(*callee)) memory_runtime::release(builder, closure);
    return result;
}

llvm::Value* ReturnStmtAST::codegen() {
    auto& cg = getCodeGen();
    auto* retType = cg.getBuilder().GetInsertBlock()->getParent()->getReturnType();
    llvm::Value* retVal;
    if (value) {
        retVal = value->codegen();
        if (!retVal) return nullptr;
        retVal = cg.promoteTo(retVal, retType);
    } else {
        retVal = llvm::Constant::getNullValue(retType);
    }
    cg.releaseFunction();
    cg.getBuilder().CreateRet(retVal);
    return retVal;
}

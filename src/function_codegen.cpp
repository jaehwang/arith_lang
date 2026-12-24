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

// AIDEV-NOTE: Closure bundle encoding:
// Each function value is a ptr to a 2-element i64 bundle:
//   bundle[0] = LLVM function pointer (as i64)
//   bundle[1] = env pointer (as i64, 0 = no captures)
// The env is a heap-allocated array of 8-byte slots: N_free values, then N_mut i64 ptr values.
//   env[0..N_free-1]       = immutable free var values, stored with the variable's own type
//   env[N_free..N_free+N_mut-1] = mutable capture heap ptrs (i64/ptr, 8 bytes each)
// All generated LLVM functions take an extra 'ptr env' as their LAST parameter.
// At call site, the bundle is decoded to recover fn_ptr and env_ptr.
//
// Mutable captures: the variable itself lives in a malloc(8) heap slot (CodeGen::shareVariable).
// The outer scope and every closure that captures it read and write that same slot.
llvm::Value* FunctionLiteralAST::codegen() {
    auto& cg = getCodeGen();

    // Compute immutable free variables while still in the outer scope
    auto freeVars = computeFreeVars(this, cg);

    // Remove self-referential variable from freeVars: it won't be snapshotted (it's
    // not in scope yet); instead a self-bundle will be reconstructed inside the body.
    // Take the name and clear it, or functions nested in the body would claim it as their own.
    const std::string selfRefVar = cg.getPendingSelfRefVar();
    cg.clearPendingSelfRefVar();
    if (!selfRefVar.empty()) {
        auto it = std::find(freeVars.begin(), freeVars.end(), selfRefVar);
        if (it != freeVars.end()) freeVars.erase(it);
    }

    int N_free = static_cast<int>(freeVars.size());
    int N_mut  = static_cast<int>(captures.size());

    // Snapshot current values of immutable free variables from the outer scope
    std::vector<llvm::Value*> capturedValues;
    capturedValues.reserve(N_free);
    std::vector<Type> capturedValueTypes;
    for (const auto& varName : freeVars) {
        auto* val = cg.getBuilder().CreateLoad(
            cg.getVariableType(varName), cg.getVariable(varName), varName + "_snap");
        capturedValues.push_back(val);
        capturedValueTypes.push_back(cg.getValueType(varName));
        if (capturedValueTypes.back().isArray()) array_runtime::markShared(val);
        if (capturedValueTypes.back().isManaged()) memory_runtime::retain(cg.getBuilder(), val);
    }

    // Heap slots of the mutable captures, shared with the outer scope
    std::vector<llvm::Value*> mutCapturedPtrs;
    mutCapturedPtrs.reserve(N_mut);
    std::vector<llvm::Type*> mutCapturedTypes;
    mutCapturedTypes.reserve(N_mut);
    std::vector<Type> mutCapturedValueTypes;
    auto* mallocFn = cg.getMallocDeclaration();
    for (const auto& cap : captures) {
        mutCapturedPtrs.push_back(cg.shareVariable(cap.name));
        mutCapturedTypes.push_back(cg.getVariableType(cap.name));
        mutCapturedValueTypes.push_back(cg.getValueType(cap.name));
    }

    // Save current insert point to restore after inner function body generation
    auto* savedBlock = cg.getBuilder().GetInsertBlock();

    auto* funcType = cg.toLLVMFunctionType(signature);

    std::string fnName = "__fn_" + std::to_string(fnCounter++);
    auto* func = llvm::Function::Create(
        funcType, llvm::Function::InternalLinkage, fnName, cg.getModule());

    // Name arguments
    {
        int i = 0;
        for (auto& arg : func->args()) {
            if (i < (int)params.size()) arg.setName(params[i++].name);
            else arg.setName("env");
        }
    }

    // Generate inner function body
    auto* entryBB = llvm::BasicBlock::Create(cg.getContext(), "entry", func);
    cg.getBuilder().SetInsertPoint(entryBB);

    cg.enterScope(/*is_function=*/true);

    // Declare user parameter allocas
    {
        int i = 0;
        for (auto& arg : func->args()) {
            if (i < (int)params.size()) {
                auto* alloca = cg.declareVariable(params[i].name, params[i].is_mutable, params[i].location,
                                                  arg.getType(), signature.params[i]);
                cg.setInitStore(params[i].name, cg.getBuilder().CreateStore(&arg, alloca));
                if (signature.params[i].isManaged()) cg.ownVariable(alloca);
                ++i;
            }
        }
    }

    // Always get envArg (last function argument — always present in the signature).
    // Needed for capture loading and for self-bundle reconstruction in recursive functions.
    llvm::Value* envArg = nullptr;
    {
        int i = 0;
        for (auto& arg : func->args()) {
            if (i == (int)params.size()) { envArg = &arg; break; }
            ++i;
        }
    }

    // Load immutable captures from env and shadow outer scope vars with local allocas
    if (N_free > 0 && envArg) {
        for (int i = 0; i < N_free; ++i) {
            auto* elemPtr = cg.getBuilder().CreateConstGEP1_64(
                llvm::Type::getDoubleTy(cg.getContext()), envArg, i,
                freeVars[i] + "_env_ptr");
            auto* capVal = cg.getBuilder().CreateLoad(
                capturedValues[i]->getType(), elemPtr, freeVars[i] + "_cap");
            // Declare a local alloca with the same name, shadowing the outer scope. The closure owns the value.
            auto* capAlloca = cg.declareVariable(freeVars[i], /*is_mutable=*/false, SourceLocation{},
                                                  capVal->getType(), capturedValueTypes[i]);
            cg.getBuilder().CreateStore(capVal, capAlloca);
        }
    }

    // Load mutable capture heap ptrs from env and bind the names directly to the shared slots
    if (N_mut > 0 && envArg) {
        for (int j = 0; j < N_mut; ++j) {
            const auto& cap = captures[j];
            // env[N_free + j] stores the heap ptr as i64 (same 8-byte slot size as double)
            auto* i64Slot = cg.getBuilder().CreateConstGEP1_64(
                llvm::Type::getInt64Ty(cg.getContext()), envArg, N_free + j,
                cap.name + "_heap_slot");
            auto* heapPtrI64 = cg.getBuilder().CreateLoad(
                llvm::Type::getInt64Ty(cg.getContext()), i64Slot, cap.name + "_heap_i64");
            auto* heapPtr = cg.getBuilder().CreateIntToPtr(
                heapPtrI64, llvm::PointerType::getUnqual(cg.getContext()), cap.name + "_heap_ptr");
            cg.bindVariable(cap.name, heapPtr, mutCapturedTypes[j], /*is_mutable=*/true, cap.location,
                            mutCapturedValueTypes[j]);
        }
    }

    // AIDEV-NOTE: Self-referential (recursive) function support.
    // If this function literal is being assigned to variable selfRefVar, we reconstruct
    // the closure bundle for that variable inside the inner function body. This lets the
    // body call itself by name without the outer variable having existed at closure creation
    // time. The self-bundle is: {ptrtoint(func), ptrtoint(envArg)} — same fn_ptr, same env.
    // Each recursive call gets its own self-bundle allocation at runtime (via malloc).
    if (!selfRefVar.empty()) {
        auto* selfFnPtrI64 = cg.getBuilder().CreatePtrToInt(
            func, llvm::Type::getInt64Ty(cg.getContext()), "self_fn_i64");
        auto* selfEnvPtrI64 = envArg
            ? cg.getBuilder().CreatePtrToInt(
                  envArg, llvm::Type::getInt64Ty(cg.getContext()), "self_env_i64")
            : llvm::ConstantInt::get(llvm::Type::getInt64Ty(cg.getContext()), 0);

        auto* selfBundleMem = cg.getBuilder().CreateCall(
            mallocFn,
            {llvm::ConstantInt::get(llvm::Type::getInt64Ty(cg.getContext()), 16)},
            "self_bundle");
        cg.getBuilder().CreateStore(selfFnPtrI64, selfBundleMem);
        auto* selfSlot1 = cg.getBuilder().CreateConstGEP1_64(
            llvm::Type::getInt64Ty(cg.getContext()), selfBundleMem, 1, "self_bundle_slot1");
        cg.getBuilder().CreateStore(selfEnvPtrI64, selfSlot1);

        auto* selfAlloca = cg.declareVariable(selfRefVar, /*is_mutable=*/false, SourceLocation{},
                                              selfBundleMem->getType(), signature);
        cg.getBuilder().CreateStore(selfBundleMem, selfAlloca);
    }

    // Codegen the body
    llvm::Value* bodyVal = nullptr;
    if (is_expression_function) {
        auto* bodyExpr = dynamic_cast<ExprAST*>(body.get());
        if (bodyExpr) bodyVal = bodyExpr->codegen();
        // The variable or element that was assigned and the caller now hold the same array
        const bool isAssignment = dynamic_cast<AssignmentExprAST*>(bodyExpr) || dynamic_cast<IndexAssignExprAST*>(bodyExpr);
        if (bodyVal && isAssignment && signature.result->isArray()) array_runtime::markShared(bodyVal);
        if (bodyVal && isAssignment && signature.result->isManaged()) memory_runtime::retain(cg.getBuilder(), bodyVal);
    } else {
        // Block-style: statements generate code; ReturnStmtAST emits ret directly
        body->codegen();
        if (!cg.getBuilder().GetInsertBlock()->getTerminator()) {
            cg.releaseFunction();
            // Fallthrough: implicit return of zero. The type checker allows it for numbers only;
            // for other results this block is unreachable.
            cg.getBuilder().CreateRet(llvm::Constant::getNullValue(funcType->getReturnType()));
        }
    }

    cg.exitScope();

    if (bodyVal) {
        cg.getBuilder().CreateRet(cg.promoteTo(bodyVal, funcType->getReturnType()));
    }

    // Restore the caller's insert point
    cg.getBuilder().SetInsertPoint(savedBlock);

    // --- Build closure bundle in the outer context ---

    // Allocate env array on the heap: N_free values + N_mut i64 ptr values (8 bytes each)
    int N_total = N_free + N_mut;
    llvm::Value* envPtrI64;
    if (N_total > 0) {
        auto* envSize = llvm::ConstantInt::get(
            llvm::Type::getInt64Ty(cg.getContext()),
            static_cast<uint64_t>(N_total * 8));
        auto* envMem = cg.getBuilder().CreateCall(mallocFn, {envSize}, "env_mem");

        // Store immutable captured values at env[0..N_free-1]
        for (int i = 0; i < N_free; ++i) {
            auto* elemPtr = cg.getBuilder().CreateConstGEP1_64(
                llvm::Type::getDoubleTy(cg.getContext()), envMem, i, "env_slot");
            cg.getBuilder().CreateStore(capturedValues[i], elemPtr);
        }

        // Store mutable capture heap ptrs (as i64) at env[N_free..N_free+N_mut-1]
        for (int j = 0; j < N_mut; ++j) {
            auto* ptrAsI64 = cg.getBuilder().CreatePtrToInt(
                mutCapturedPtrs[j], llvm::Type::getInt64Ty(cg.getContext()), "mut_ptr_i64");
            auto* slot = cg.getBuilder().CreateConstGEP1_64(
                llvm::Type::getInt64Ty(cg.getContext()), envMem, N_free + j, "mut_env_slot");
            cg.getBuilder().CreateStore(ptrAsI64, slot);
        }

        envPtrI64 = cg.getBuilder().CreatePtrToInt(
            envMem, llvm::Type::getInt64Ty(cg.getContext()), "env_ptr_i64");
    } else {
        envPtrI64 = llvm::ConstantInt::get(llvm::Type::getInt64Ty(cg.getContext()), 0);
    }

    // Malloc closure bundle: 2 x i64 = 16 bytes { fn_ptr_i64, env_ptr_i64 }
    auto* bundleMem = cg.getBuilder().CreateCall(
        mallocFn,
        {llvm::ConstantInt::get(llvm::Type::getInt64Ty(cg.getContext()), 16)},
        "closure_bundle");

    // Store fn_ptr as i64 at bundle[0]
    auto* fnPtrI64 = cg.getBuilder().CreatePtrToInt(
        func, llvm::Type::getInt64Ty(cg.getContext()), "fn_ptr_i64");
    cg.getBuilder().CreateStore(fnPtrI64, bundleMem);

    // Store env_ptr as i64 at bundle[1]
    auto* slot1 = cg.getBuilder().CreateConstGEP1_64(
        llvm::Type::getInt64Ty(cg.getContext()), bundleMem, 1, "bundle_slot1");
    cg.getBuilder().CreateStore(envPtrI64, slot1);

    return bundleMem;
}

llvm::Value* FunctionCallAST::codegen() {
    if (builtin != Builtin::None) return codegenArrayBuiltin(*this);

    auto& cg = getCodeGen();

    // The callee is a pointer to its closure bundle
    llvm::Value* bundle = callee->codegen();
    if (!bundle) return nullptr;
    if (!bundle->getType()->isPointerTy()) {
        throw std::runtime_error("called value is not a function");
    }

    // Load fn_ptr_i64 from bundle[0], then convert to function pointer
    auto* fnPtrI64 = cg.getBuilder().CreateLoad(
        llvm::Type::getInt64Ty(cg.getContext()), bundle, "fn_ptr_i64");
    auto* fnPtr = cg.getBuilder().CreateIntToPtr(
        fnPtrI64, llvm::PointerType::getUnqual(cg.getContext()), "fn_ptr");

    // Load env_ptr_i64 from bundle[1], convert to ptr
    auto* slot1 = cg.getBuilder().CreateConstGEP1_64(
        llvm::Type::getInt64Ty(cg.getContext()), bundle, 1, "bundle_slot1");
    auto* envPtrI64 = cg.getBuilder().CreateLoad(
        llvm::Type::getInt64Ty(cg.getContext()), slot1, "env_ptr_i64");
    auto* envPtr = cg.getBuilder().CreateIntToPtr(
        envPtrI64, llvm::PointerType::getUnqual(cg.getContext()), "env_ptr");

    // Codegen user arguments, widened to the parameter types
    auto* funcType = cg.toLLVMFunctionType(signature);
    std::vector<llvm::Value*> argValues;
    argValues.reserve(args.size() + 1);
    for (const auto& arg : args) {
        auto* v = arg->codegen();
        if (!v) return nullptr;
        argValues.push_back(cg.promoteTo(v, funcType->getParamType(argValues.size())));
    }
    argValues.push_back(envPtr);  // env pointer is the last argument

    // The function releases its arguments. It may also replace the variable that held the closure, so this
    // reference keeps the closure alive until the call returns.
    auto* result = cg.getBuilder().CreateCall(funcType, fnPtr, argValues, "calltmp");
    if (returnsOwned(*callee)) memory_runtime::release(cg.getBuilder(), bundle);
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

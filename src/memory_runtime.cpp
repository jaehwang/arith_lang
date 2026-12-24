#include "memory_runtime.h"
#include "codegen.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DerivedTypes.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/GlobalVariable.h"
#include <vector>

// Forward declaration (defined in codegen.cpp)
CodeGen& getCodeGen();

namespace {
llvm::LLVMContext& context() { return getCodeGen().getContext(); }
llvm::Module& module() { return getCodeGen().getModule(); }
llvm::Type* ptrType() { return llvm::PointerType::getUnqual(context()); }
llvm::Type* i64Type() { return llvm::Type::getInt64Ty(context()); }
llvm::Type* voidType() { return llvm::Type::getVoidTy(context()); }
llvm::Constant* i64(uint64_t v) { return llvm::ConstantInt::get(i64Type(), v); }
llvm::Constant* null() { return llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(context())); }

llvm::FunctionType* dropType() { return llvm::FunctionType::get(voidType(), {ptrType()}, false); }
llvm::Value* dropField(llvm::IRBuilder<>& b, llvm::Value* object) { return b.CreateConstGEP1_64(i64Type(), object, 1); }

llvm::GlobalVariable* global(const char* name, llvm::Type* type) {
    if (auto* existing = module().getNamedGlobal(name)) return existing;
    return new llvm::GlobalVariable(module(), type, /*isConstant=*/false, llvm::GlobalValue::InternalLinkage,
                                    llvm::Constant::getNullValue(type), name);
}

llvm::Function* helper(const char* name) {
    return llvm::Function::Create(dropType(), llvm::Function::InternalLinkage, name, module());
}

llvm::BasicBlock* block(llvm::Function* fn, const char* name) {
    return llvm::BasicBlock::Create(context(), name, fn);
}

llvm::FunctionCallee freeFunction() { return module().getOrInsertFunction("free", dropType()); }

// void __retain(ptr object)
llvm::Function* retainHelper() {
    if (auto* fn = module().getFunction("__retain")) return fn;
    auto* fn = helper("__retain");
    llvm::IRBuilder<> b(block(fn, "entry"));
    auto* object = fn->getArg(0);
    b.CreateStore(b.CreateAdd(b.CreateLoad(i64Type(), object, "count"), i64(1)), object);
    b.CreateRetVoid();
    return fn;
}

// void __release(ptr object)
// AIDEV-NOTE: drop functions release other objects. Instead of recursing, which overflows the stack for a long chain
// of closures, an object without references joins a list that the outermost call works off. The list is linked
// through the count field, which such an object no longer needs.
llvm::Function* releaseHelper() {
    if (auto* fn = module().getFunction("__release")) return fn;
    auto* fn = helper("__release");
    auto* pending = global("__release_pending", ptrType());
    auto* active = global("__release_active", llvm::Type::getInt1Ty(context()));
    auto* entry = block(fn, "entry");
    auto* unused = block(fn, "unused");
    auto* start = block(fn, "start");
    auto* next = block(fn, "next");
    auto* take = block(fn, "take");
    auto* drop = block(fn, "drop");
    auto* freeObject = block(fn, "free");
    auto* finish = block(fn, "finish");
    auto* done = block(fn, "done");
    auto* object = fn->getArg(0);

    llvm::IRBuilder<> b(entry);
    auto* count = b.CreateSub(b.CreateLoad(i64Type(), object, "count"), i64(1), "new_count");
    b.CreateStore(count, object);
    b.CreateCondBr(b.CreateICmpEQ(count, i64(0)), unused, done);

    b.SetInsertPoint(unused);
    b.CreateStore(b.CreateLoad(ptrType(), pending), object);
    b.CreateStore(object, pending);
    b.CreateCondBr(b.CreateLoad(b.getInt1Ty(), active), done, start);

    b.SetInsertPoint(start);
    b.CreateStore(b.getTrue(), active);
    b.CreateBr(next);

    b.SetInsertPoint(next);
    auto* current = b.CreateLoad(ptrType(), pending, "current");
    b.CreateCondBr(b.CreateICmpEQ(current, null()), finish, take);

    b.SetInsertPoint(take);
    b.CreateStore(b.CreateLoad(ptrType(), current), pending);
    auto* dropFn = b.CreateLoad(ptrType(), dropField(b, current), "drop");
    b.CreateCondBr(b.CreateICmpEQ(dropFn, null()), freeObject, drop);

    b.SetInsertPoint(drop);
    b.CreateCall(dropType(), dropFn, {current});
    b.CreateBr(freeObject);

    b.SetInsertPoint(freeObject);
    b.CreateCall(freeFunction(), {current});
    b.CreateBr(next);

    b.SetInsertPoint(finish);
    b.CreateStore(b.getFalse(), active);
    b.CreateBr(done);

    b.SetInsertPoint(done);
    b.CreateRetVoid();
    return fn;
}
} // namespace

namespace memory_runtime {
llvm::Value* allocate(llvm::IRBuilder<>& b, uint64_t payloadSize, llvm::Function* drop, const llvm::Twine& name) {
    auto* object = b.CreateCall(getCodeGen().getMallocDeclaration(), {i64(kHeaderSize + payloadSize)}, name);
    b.CreateStore(i64(1), object);
    b.CreateStore(drop ? static_cast<llvm::Constant*>(drop) : null(), dropField(b, object));
    return object;
}

llvm::Value* payload(llvm::IRBuilder<>& b, llvm::Value* object, uint64_t field) {
    return b.CreateConstGEP1_64(i64Type(), object, kHeaderSize / 8 + field);
}

void retain(llvm::IRBuilder<>& b, llvm::Value* object) { b.CreateCall(retainHelper(), {object}); }

void release(llvm::IRBuilder<>& b, llvm::Value* object) { b.CreateCall(releaseHelper(), {object}); }

llvm::Value* isShared(llvm::IRBuilder<>& b, llvm::Value* object) {
    return b.CreateICmpUGT(b.CreateLoad(i64Type(), object, "count"), i64(1), "is_shared");
}

llvm::Function* createDrop(const llvm::Twine& name) {
    return llvm::Function::Create(dropType(), llvm::Function::InternalLinkage, name, module());
}

void free(llvm::IRBuilder<>& b, llvm::Value* memory) { b.CreateCall(freeFunction(), {memory}); }
} // namespace memory_runtime

#include "array_runtime.h"
#include "codegen.h"
#include "memory_runtime.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DerivedTypes.h"
#include "llvm/IR/Function.h"
#include <string>
#include <vector>

// Forward declaration (defined in codegen.cpp)
CodeGen& getCodeGen();

namespace {
constexpr uint64_t kSlotSize = 8;
constexpr uint64_t kMinCapacity = 4;

// Payload of an array object, 8 bytes each
enum Field { Data, Length, Capacity };
constexpr uint64_t kPayloadSize = 24;

llvm::LLVMContext& context() { return getCodeGen().getContext(); }
llvm::Type* ptrType() { return llvm::PointerType::getUnqual(context()); }
llvm::Type* i64Type() { return llvm::Type::getInt64Ty(context()); }
llvm::Type* i32Type() { return llvm::Type::getInt32Ty(context()); }
llvm::Type* voidType() { return llvm::Type::getVoidTy(context()); }
llvm::Constant* i64(uint64_t v) { return llvm::ConstantInt::get(i64Type(), v); }

llvm::Type* fieldType(Field field) { return field == Data ? ptrType() : i64Type(); }
llvm::Value* fieldPtr(llvm::IRBuilder<>& b, llvm::Value* array, Field field) {
    return memory_runtime::payload(b, array, field);
}
llvm::Value* loadField(llvm::IRBuilder<>& b, llvm::Value* array, Field field, const char* name) {
    return b.CreateLoad(fieldType(field), fieldPtr(b, array, field), name);
}
void storeField(llvm::IRBuilder<>& b, llvm::Value* array, Field field, llvm::Value* v) {
    b.CreateStore(v, fieldPtr(b, array, field));
}
llvm::Value* slotAt(llvm::IRBuilder<>& b, llvm::Value* data, llvm::Value* index) {
    return b.CreateGEP(i64Type(), data, index, "slot");
}

llvm::FunctionCallee external(const char* name, llvm::Type* result, std::vector<llvm::Type*> params,
                              bool isVarArg = false) {
    return getCodeGen().getModule().getOrInsertFunction(name, llvm::FunctionType::get(result, params, isVarArg));
}

// Returns the helper called name, generating it with body(function, builder) on first use
template <typename Body>
llvm::Function* helper(const char* name, llvm::Type* result, std::vector<llvm::Type*> params, Body body) {
    auto& module = getCodeGen().getModule();
    if (auto* fn = module.getFunction(name)) return fn;
    auto* fn = llvm::Function::Create(llvm::FunctionType::get(result, params, false),
                                      llvm::Function::InternalLinkage, name, module);
    llvm::IRBuilder<> b(llvm::BasicBlock::Create(context(), "entry", fn));
    body(fn, b);
    return fn;
}

llvm::BasicBlock* block(llvm::Function* fn, const char* name) {
    return llvm::BasicBlock::Create(context(), name, fn);
}

// Prints "<location>: error: <message>" to stderr and ends the program. format starts with %s for the location.
void emitFailure(llvm::IRBuilder<>& b, const char* format, std::vector<llvm::Value*> args) {
    // AIDEV-NOTE: dprintf because the name of the stderr symbol differs between platforms. It bypasses stdio,
    // so stdout is flushed first to keep the output in order.
    b.CreateCall(external("fflush", i32Type(), {ptrType()}), {llvm::ConstantPointerNull::get(b.getPtrTy())});
    std::vector<llvm::Value*> all = {b.getInt32(2), b.CreateGlobalString(format)};
    all.insert(all.end(), args.begin(), args.end());
    b.CreateCall(external("dprintf", i32Type(), {i32Type(), ptrType()}, /*isVarArg=*/true), all);
    b.CreateCall(external("exit", voidType(), {i32Type()}), {b.getInt32(1)});
    b.CreateUnreachable();
}

llvm::Value* locationString(const SourceLocation& loc) {
    return getCodeGen().getBuilder().CreateGlobalString(
        loc.file + ":" + std::to_string(loc.line) + ":" + std::to_string(loc.column), "loc");
}

// Calls emit(i) in a loop for every i below count. The builder continues after the loop.
template <typename Emit>
void forEachIndex(llvm::Function* fn, llvm::IRBuilder<>& b, llvm::Value* count, Emit emit) {
    auto* before = b.GetInsertBlock();
    auto* cond = block(fn, "cond");
    auto* body = block(fn, "body");
    auto* after = block(fn, "after");
    b.CreateBr(cond);
    b.SetInsertPoint(cond);
    auto* i = b.CreatePHI(i64Type(), 2, "i");
    i->addIncoming(i64(0), before);
    b.CreateCondBr(b.CreateICmpULT(i, count), body, after);
    b.SetInsertPoint(body);
    emit(i);
    i->addIncoming(b.CreateAdd(i, i64(1)), body);
    b.CreateBr(cond);
    b.SetInsertPoint(after);
}

// AIDEV-NOTE: arrays of managed elements have their own versions of the helpers below that copy or release elements.

// void __array_drop[_managed](ptr array)
llvm::Function* dropHelper(bool elementsManaged) {
    return helper(elementsManaged ? "__array_drop_managed" : "__array_drop", voidType(), {ptrType()},
                  [&](llvm::Function* fn, llvm::IRBuilder<>& b) {
        auto* array = fn->getArg(0);
        auto* data = loadField(b, array, Data, "data");
        if (elementsManaged) {
            forEachIndex(fn, b, loadField(b, array, Length, "length"), [&](llvm::Value* i) {
                memory_runtime::release(b, b.CreateLoad(ptrType(), slotAt(b, data, i), "element"));
            });
        }
        memory_runtime::free(b, data);
        b.CreateRetVoid();
    });
}

// ptr __array_new[_managed](i64 length)
llvm::Function* newHelper(bool elementsManaged) {
    return helper(elementsManaged ? "__array_new_managed" : "__array_new", ptrType(), {i64Type()},
                  [&](llvm::Function* fn, llvm::IRBuilder<>& b) {
        auto* length = fn->getArg(0);
        auto* array = memory_runtime::allocate(b, kPayloadSize, dropHelper(elementsManaged), "array");
        auto* data = b.CreateCall(getCodeGen().getMallocDeclaration(), {b.CreateMul(length, i64(kSlotSize))}, "data");
        storeField(b, array, Data, data);
        storeField(b, array, Length, length);
        storeField(b, array, Capacity, length);
        b.CreateRet(array);
    });
}

// ptr __array_slot(ptr array, i64 index, ptr location)
llvm::Function* slotHelper() {
    return helper("__array_slot", ptrType(), {ptrType(), i64Type(), ptrType()},
                  [](llvm::Function* fn, llvm::IRBuilder<>& b) {
        auto* array = fn->getArg(0);
        auto* index = fn->getArg(1);
        auto* ok = block(fn, "ok");
        auto* fail = block(fn, "fail");
        auto* length = loadField(b, array, Length, "length");
        // Unsigned, so a negative index is out of range too
        b.CreateCondBr(b.CreateICmpULT(index, length), ok, fail);

        b.SetInsertPoint(ok);
        b.CreateRet(slotAt(b, loadField(b, array, Data, "data"), index));

        b.SetInsertPoint(fail);
        emitFailure(b, "%s: error: index %lld is out of range for an array of length %lld\n",
                    {fn->getArg(2), index, length});
    });
}

// ptr __array_unique[_managed](ptr slot)
llvm::Function* uniqueHelper(bool elementsManaged) {
    return helper(elementsManaged ? "__array_unique_managed" : "__array_unique", ptrType(), {ptrType()},
                  [&](llvm::Function* fn, llvm::IRBuilder<>& b) {
        auto* slot = fn->getArg(0);
        auto* copy = block(fn, "copy");
        auto* done = block(fn, "done");
        auto* array = b.CreateLoad(ptrType(), slot, "array");
        b.CreateCondBr(memory_runtime::isShared(b, array), copy, done);

        b.SetInsertPoint(done);
        b.CreateRet(array);

        b.SetInsertPoint(copy);
        auto* length = loadField(b, array, Length, "length");
        auto* newArray = b.CreateCall(newHelper(elementsManaged), {length}, "new_array");
        auto* newData = loadField(b, newArray, Data, "new_data");
        b.CreateMemCpy(newData, llvm::MaybeAlign(8), loadField(b, array, Data, "data"), llvm::MaybeAlign(8),
                       b.CreateMul(length, i64(kSlotSize)));
        if (elementsManaged) {
            // Both arrays now hold the same elements
            forEachIndex(fn, b, length, [&](llvm::Value* i) {
                memory_runtime::retain(b, b.CreateLoad(ptrType(), slotAt(b, newData, i), "element"));
            });
        }
        b.CreateStore(newArray, slot);
        memory_runtime::release(b, array);
        b.CreateRet(newArray);
    });
}

// ptr __array_append(ptr array)
llvm::Function* appendHelper() {
    return helper("__array_append", ptrType(), {ptrType()}, [](llvm::Function* fn, llvm::IRBuilder<>& b) {
        auto* array = fn->getArg(0);
        auto* grow = block(fn, "grow");
        auto* add = block(fn, "add");
        auto* length = loadField(b, array, Length, "length");
        auto* capacity = loadField(b, array, Capacity, "capacity");
        b.CreateCondBr(b.CreateICmpEQ(length, capacity), grow, add);

        b.SetInsertPoint(grow);
        auto* doubled = b.CreateMul(capacity, i64(2));
        auto* newCapacity = b.CreateSelect(b.CreateICmpULT(doubled, i64(kMinCapacity)), i64(kMinCapacity), doubled);
        // Only this array uses its data, so the old block can be released
        auto* newData = b.CreateCall(external("realloc", ptrType(), {ptrType(), i64Type()}),
                                     {loadField(b, array, Data, "data"), b.CreateMul(newCapacity, i64(kSlotSize))});
        storeField(b, array, Data, newData);
        storeField(b, array, Capacity, newCapacity);
        b.CreateBr(add);

        b.SetInsertPoint(add);
        storeField(b, array, Length, b.CreateAdd(length, i64(1)));
        b.CreateRet(slotAt(b, loadField(b, array, Data, "data"), length));
    });
}

// ptr __array_remove_last(ptr array, ptr location)
llvm::Function* removeLastHelper() {
    return helper("__array_remove_last", ptrType(), {ptrType(), ptrType()},
                  [](llvm::Function* fn, llvm::IRBuilder<>& b) {
        auto* array = fn->getArg(0);
        auto* ok = block(fn, "ok");
        auto* fail = block(fn, "fail");
        auto* length = loadField(b, array, Length, "length");
        b.CreateCondBr(b.CreateICmpEQ(length, i64(0)), fail, ok);

        b.SetInsertPoint(ok);
        auto* newLength = b.CreateSub(length, i64(1));
        storeField(b, array, Length, newLength);
        b.CreateRet(slotAt(b, loadField(b, array, Data, "data"), newLength));

        b.SetInsertPoint(fail);
        emitFailure(b, "%s: error: cannot pop from an empty array\n", {fn->getArg(1)});
    });
}
} // namespace

namespace array_runtime {
llvm::Value* create(uint64_t length, bool elementsManaged) {
    return getCodeGen().getBuilder().CreateCall(newHelper(elementsManaged), {i64(length)}, "array");
}

llvm::Value* length(llvm::Value* array) {
    return loadField(getCodeGen().getBuilder(), array, Length, "length");
}

llvm::Value* uncheckedSlot(llvm::Value* array, llvm::Value* index) {
    auto& b = getCodeGen().getBuilder();
    return slotAt(b, loadField(b, array, Data, "data"), index);
}

llvm::Value* checkedSlot(llvm::Value* array, llvm::Value* index, const SourceLocation& loc) {
    return getCodeGen().getBuilder().CreateCall(slotHelper(), {array, index, locationString(loc)}, "slot");
}

llvm::Value* makeUnique(llvm::Value* slot, bool elementsManaged) {
    return getCodeGen().getBuilder().CreateCall(uniqueHelper(elementsManaged), {slot}, "array");
}

llvm::Value* append(llvm::Value* array) {
    return getCodeGen().getBuilder().CreateCall(appendHelper(), {array}, "slot");
}

llvm::Value* removeLast(llvm::Value* array, const SourceLocation& loc) {
    return getCodeGen().getBuilder().CreateCall(removeLastHelper(), {array, locationString(loc)}, "slot");
}
} // namespace array_runtime

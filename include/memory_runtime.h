#pragma once
#include "llvm/IR/IRBuilder.h"
#include <cstdint>

// Reference-counted heap objects (specs/memory.md): arrays, closures and cells.
// AIDEV-NOTE: an object is a ptr to {i64 count, ptr drop} followed by its payload. The helper functions are added to
// the module on first use, so no call here changes the current basic block. All code goes to the given builder.
namespace memory_runtime {
constexpr uint64_t kHeaderSize = 16;

// New object with a count of 1 and an uninitialized payload. drop is null if the payload holds no other memory.
llvm::Value* allocate(llvm::IRBuilder<>& b, uint64_t payloadSize, llvm::Function* drop, const llvm::Twine& name);
// Address of the payload, or of an 8-byte field in it
llvm::Value* payload(llvm::IRBuilder<>& b, llvm::Value* object, uint64_t field = 0);

void retain(llvm::IRBuilder<>& b, llvm::Value* object);
// Frees the object if this was the last reference
void release(llvm::IRBuilder<>& b, llvm::Value* object);
// i1: more than one reference
llvm::Value* isShared(llvm::IRBuilder<>& b, llvm::Value* object);

// New function 'void name(ptr object)' to use as drop, without a body.
// It must release every object in the payload and free other memory, but not the object itself.
// AIDEV-NOTE: a drop function must not run user code: objects may be half released while it runs.
llvm::Function* createDrop(const llvm::Twine& name);
void free(llvm::IRBuilder<>& b, llvm::Value* memory);
}  // namespace memory_runtime

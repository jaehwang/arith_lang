#pragma once
#include "lexer.h"
#include <cstdint>

namespace llvm {
    class Value;
}

// Emits the array operations of specs/arrays.md, "Implementation: copy on write". Larger operations are calls to
// helper functions that are added to the module on first use, so no call here changes the current basic block.
// AIDEV-NOTE: "array" is a ptr to a header, "slot" a ptr to an 8-byte element slot or variable that holds a value.
// Callers load and store slots with the element's own type. A slot is only valid until the next change of its array.
namespace array_runtime {
// New unshared array of a constant length. The caller must fill all slots.
llvm::Value* create(uint64_t length);
llvm::Value* length(llvm::Value* array);
// Slot of an index known to be in range
llvm::Value* uncheckedSlot(llvm::Value* array, llvm::Value* index);
// Slot of any index; ends the program with an error at loc if it is out of range
llvm::Value* checkedSlot(llvm::Value* array, llvm::Value* index, const SourceLocation& loc);
// Must be called on every array that gets a second holder
void markShared(llvm::Value* array);
// Array held by a slot, replaced by a copy first if it is shared. Required before append, removeLast or an element store.
llvm::Value* makeUnique(llvm::Value* slot, bool elementsAreArrays);
// Appends an element and returns its uninitialized slot
llvm::Value* append(llvm::Value* array);
// Removes the last element and returns its old slot; ends the program with an error at loc if there is none
llvm::Value* removeLast(llvm::Value* array, const SourceLocation& loc);
}  // namespace array_runtime

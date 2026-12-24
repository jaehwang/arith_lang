#pragma once
#include "lexer.h"
#include <cstdint>

namespace llvm {
    class Value;
}

// Emits the array operations of specs/arrays.md, "Implementation: copy on write". An array is an object of
// memory_runtime.h. Larger operations are calls to
// helper functions that are added to the module on first use, so no call here changes the current basic block.
// AIDEV-NOTE: "array" is a ptr to an array object, "slot" a ptr to an 8-byte element slot or variable that holds a value.
// Callers load and store slots with the element's own type. A slot is only valid until the next change of its array.
namespace array_runtime {
// elementsManaged in the functions below: Type::isManaged() of the element type

// New array of a constant length with a count of 1. The caller must fill all slots; the array takes over the references.
llvm::Value* create(uint64_t length, bool elementsManaged);
llvm::Value* length(llvm::Value* array);
// Slot of an index known to be in range
llvm::Value* uncheckedSlot(llvm::Value* array, llvm::Value* index);
// Slot of any index; ends the program with an error at loc if it is out of range
llvm::Value* checkedSlot(llvm::Value* array, llvm::Value* index, const SourceLocation& loc);
// Array held by a slot, replaced by a copy first if it has other references. Required before append, removeLast or an
// element store.
llvm::Value* makeUnique(llvm::Value* slot, bool elementsManaged);
// Appends an element and returns its uninitialized slot, which takes over a reference
llvm::Value* append(llvm::Value* array);
// Removes the last element and returns its old slot, whose reference now belongs to the caller; ends the program
// with an error at loc if there is none
llvm::Value* removeLast(llvm::Value* array, const SourceLocation& loc);
}  // namespace array_runtime

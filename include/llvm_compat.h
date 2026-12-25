#pragma once
#include "llvm/IR/BasicBlock.h"

// Differences between the supported LLVM versions (20 and later) belong in this file.

// True if the block ends with a terminator (br, ret, ...), so nothing may be added to it.
// AIDEV-NOTE: never test getTerminator() for null: since LLVM 23 it asserts that the block has a terminator.
inline bool isTerminated(const llvm::BasicBlock& block) {
    return !block.empty() && block.back().isTerminator();
}

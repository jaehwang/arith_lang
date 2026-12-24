#include "array_ast.h"
#include <stdexcept>

// AIDEV-TODO: implement array code generation (specs/arrays.md)
llvm::Value* ArrayLiteralAST::codegen() { throw std::runtime_error("array literals are not implemented"); }
llvm::Value* IndexExprAST::codegen() { throw std::runtime_error("array indexing is not implemented"); }
llvm::Value* IndexAssignExprAST::codegen() { throw std::runtime_error("element assignment is not implemented"); }
llvm::Value* ForStmtAST::codegen() { throw std::runtime_error("for is not implemented"); }

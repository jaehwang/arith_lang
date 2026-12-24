#pragma once
#include "ast.h"
#include "types.h"
#include <memory>
#include <string>
#include <vector>

// Array nodes (specs/arrays.md).
// AIDEV-NOTE: the type checker sets every element type; codegen relies on them because strings, functions and
// arrays are all ptr values. It also guarantees that the target of a change (IndexAssignExprAST::getTarget(), first
// argument of push and pop) is a VariableExprAST inside zero or more IndexExprASTs, and that the variable is mutable.

// [e1, e2, ...]
class ArrayLiteralAST : public ExprAST {
    std::vector<std::unique_ptr<ExprAST>> elements;
    SourceLocation literal_location;  // location of '['
    Type element_type;
public:
    ArrayLiteralAST(std::vector<std::unique_ptr<ExprAST>> elements, SourceLocation loc)
        : elements(std::move(elements)), literal_location(std::move(loc)) {}
    llvm::Value* codegen() override;
    const std::vector<std::unique_ptr<ExprAST>>& getElements() const { return elements; }
    const SourceLocation& getLiteralLocation() const { return literal_location; }
    // Elements may be narrower numbers; codegen widens them to this type
    const Type& getElementType() const { return element_type; }
    void setElementType(Type type) { element_type = std::move(type); }
};

// array[index]
class IndexExprAST : public ExprAST {
    std::unique_ptr<ExprAST> array;
    std::unique_ptr<ExprAST> index;
    SourceLocation index_location;  // location of '['
    Type element_type;
public:
    IndexExprAST(std::unique_ptr<ExprAST> array, std::unique_ptr<ExprAST> index, SourceLocation loc)
        : array(std::move(array)), index(std::move(index)), index_location(std::move(loc)) {}
    llvm::Value* codegen() override;
    ExprAST* getArray() const { return array.get(); }
    ExprAST* getIndex() const { return index.get(); }
    const SourceLocation& getIndexLocation() const { return index_location; }
    const Type& getElementType() const { return element_type; }
    void setElementType(Type type) { element_type = std::move(type); }
};

// target[index] = value. Like AssignmentExprAST, only a statement or the body of a '=>' function.
class IndexAssignExprAST : public ExprAST {
    std::unique_ptr<IndexExprAST> target;
    std::unique_ptr<ExprAST> value;
    SourceLocation name_location;  // location of the variable name
public:
    IndexAssignExprAST(std::unique_ptr<IndexExprAST> target, std::unique_ptr<ExprAST> value, SourceLocation loc)
        : target(std::move(target)), value(std::move(value)), name_location(std::move(loc)) {}
    llvm::Value* codegen() override;  // the stored element
    IndexExprAST* getTarget() const { return target.get(); }
    ExprAST* getValue() const { return value.get(); }
    const SourceLocation& getNameLocation() const { return name_location; }
};

// for (name in iterable) { ... }
class ForStmtAST : public ASTNode {
    std::string var_name;
    SourceLocation var_location;
    std::unique_ptr<ExprAST> iterable;
    std::unique_ptr<ASTNode> body;
    SourceLocation for_location;
    Type element_type;
public:
    ForStmtAST(std::string var_name, SourceLocation var_location, std::unique_ptr<ExprAST> iterable,
               std::unique_ptr<ASTNode> body, SourceLocation loc)
        : var_name(std::move(var_name)), var_location(std::move(var_location)), iterable(std::move(iterable)),
          body(std::move(body)), for_location(std::move(loc)) {}
    llvm::Value* codegen() override;
    const std::string& getVarName() const { return var_name; }
    const SourceLocation& getVarLocation() const { return var_location; }
    ExprAST* getIterable() const { return iterable.get(); }
    ASTNode* getBody() const { return body.get(); }
    const SourceLocation& getForLocation() const { return for_location; }
    const Type& getElementType() const { return element_type; }
    void setElementType(Type type) { element_type = std::move(type); }
};

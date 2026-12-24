#pragma once
#include <memory>
#include <vector>
#include <string>
#include <map>
#include <optional>
#include "ast.h"
#include "types.h"

// Forward declarations for LLVM types
namespace llvm {
    class Function;
}

// FunctionParameter: a named parameter with optional mutability and type annotation
struct FunctionParameter {
    std::string name;
    bool is_mutable;
    SourceLocation location;
    std::optional<Type> type = std::nullopt;  // empty when not annotated
    bool in_cell = false;  // like AssignmentExprAST::isInCell()
};

// CapturedVariable: a variable explicitly captured by a closure
// AIDEV-NOTE: only mutable captures use mut() clause; immutable captures are auto-detected at codegen
struct CapturedVariable {
    std::string name;
    bool is_mutable_capture;  // true if declared via mut(var) clause
    SourceLocation location;
};

// ClosureContext: runtime capture storage for a closure instance
// AIDEV-NOTE: immutable captures store by-value doubles; mutable captures share heap via shared_ptr
struct ClosureContext {
    std::map<std::string, double> immutable_captures;
    std::map<std::string, std::shared_ptr<double>> mutable_captures;
};

// FunctionValue: runtime representation of a first-class function
struct FunctionValue {
    llvm::Function* llvm_function = nullptr;
    ClosureContext closure_context;
};

// FunctionLiteralAST: fn(params) => expr  OR  fn(params) mut(vars) -> type { stmts }
class FunctionLiteralAST : public ExprAST {
    std::vector<FunctionParameter> params;
    std::vector<CapturedVariable> captures;
    std::unique_ptr<ASTNode> body;
    bool is_expression_function;  // true for => form, false for { block } form
    SourceLocation fn_location;
    std::optional<Type> result_type;  // empty when not annotated
    Type signature;
public:
    FunctionLiteralAST(std::vector<FunctionParameter> params,
                       std::vector<CapturedVariable> captures,
                       std::unique_ptr<ASTNode> body,
                       bool is_expression_function,
                       SourceLocation loc,
                       std::optional<Type> result_type = std::nullopt)
        : params(std::move(params)), captures(std::move(captures)),
          body(std::move(body)), is_expression_function(is_expression_function),
          fn_location(std::move(loc)), result_type(std::move(result_type)) {
        std::vector<Type> paramTypes;
        for (const auto& p : this->params) paramTypes.push_back(p.type.value_or(TypeKind::Float));
        signature = Type::function(std::move(paramTypes), this->result_type.value_or(TypeKind::Float));
    }

    llvm::Value* codegen() override;

    const std::vector<FunctionParameter>& getParams() const { return params; }
    bool* inCellFlag(size_t param) { return &params[param].in_cell; }
    const std::vector<CapturedVariable>& getCaptures() const { return captures; }
    ASTNode* getBody() const { return body.get(); }
    bool isExpressionFunction() const { return is_expression_function; }
    const SourceLocation& getFnLocation() const { return fn_location; }
    const std::optional<Type>& getResultType() const { return result_type; }
    // AIDEV-NOTE: codegen relies on this. A result without an annotation is Float until the type checker infers it.
    const Type& getSignature() const { return signature; }
    void setSignature(Type type) { signature = std::move(type); }
};

// Array operations that are called like functions (specs/arrays.md)
enum class Builtin { None, Len, Push, Pop };

// FunctionCallAST: callee(arg1, arg2, ...)
class FunctionCallAST : public ExprAST {
    std::unique_ptr<ExprAST> callee;
    std::vector<std::unique_ptr<ExprAST>> args;
    SourceLocation call_location;
    Type signature;  // type of the callee
    Builtin builtin = Builtin::None;
    Type element_type;  // only for a builtin: element type of its array
public:
    FunctionCallAST(std::unique_ptr<ExprAST> callee,
                    std::vector<std::unique_ptr<ExprAST>> args,
                    SourceLocation loc)
        : callee(std::move(callee)), args(std::move(args)),
          call_location(std::move(loc)),
          signature(Type::function(std::vector<Type>(this->args.size(), TypeKind::Float), TypeKind::Float)) {}

    llvm::Value* codegen() override;

    ExprAST* getCallee() const { return callee.get(); }
    const std::vector<std::unique_ptr<ExprAST>>& getArgs() const { return args; }
    const SourceLocation& getCallLocation() const { return call_location; }
    void setSignature(Type type) { signature = std::move(type); }  // set by the type checker
    // AIDEV-NOTE: set by the type checker when the callee is an undeclared 'len', 'push' or 'pop'.
    // The callee and signature are then meaningless, and the first argument is the array.
    void setBuiltin(Builtin b, Type element) { builtin = b; element_type = std::move(element); }
    Builtin getBuiltin() const { return builtin; }
    const Type& getElementType() const { return element_type; }
};

// Returns true if varName is a free variable of fn (not a parameter, not an explicit capture,
// not locally declared in the body), including references made by nested functions.
bool functionBodyReferencesVar(const FunctionLiteralAST* fn, const std::string& varName);

// ReturnStmtAST: return; or return expr;
// AIDEV-NOTE: value is nullptr for bare return (void); checked at type-check in US-008
class ReturnStmtAST : public ASTNode {
    std::unique_ptr<ExprAST> value;  // nullptr for bare return
    SourceLocation return_location;
public:
    ReturnStmtAST(std::unique_ptr<ExprAST> value, SourceLocation loc)
        : value(std::move(value)), return_location(std::move(loc)) {}

    llvm::Value* codegen() override;

    ExprAST* getValue() const { return value.get(); }
    bool hasValue() const { return value != nullptr; }
    const SourceLocation& getReturnLocation() const { return return_location; }
};

#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>
#include <string>
#include "lexer.h"
#include "types.h"

namespace llvm {
    class Value;
}

// Variable assignment type classification
enum class AssignmentType {
    DECLARATION,     // First binding: x = 42 or mut x = 42
    REASSIGNMENT,    // Subsequent assignment: x = 43 (only valid for mutable)
    SHADOWING        // New immutable binding with same name
};

class ASTNode {
public:
    virtual ~ASTNode() = default;
    virtual llvm::Value* codegen() = 0;
};

class ExprAST : public ASTNode {
    Type type;
public:
    virtual ~ExprAST() = default;
    // Set by the type checker, except on assignments to a variable (getVariableType()) and on the target of an
    // element assignment (getElementType()). Float in tests that skip the type checker.
    // AIDEV-NOTE: ask returnsOwned() in codegen.h whether a value must be released, not this type alone.
    const Type& getType() const { return type; }
    void setType(Type t) { type = std::move(t); }
};

// AIDEV-NOTE: NumberExprAST is the Float (double) literal; integer literals use IntExprAST.
class NumberExprAST : public ExprAST {
    double val;
    SourceLocation literal_location; // location of number literal for diagnostics
public:
    NumberExprAST(double val) : val(val), literal_location{} {}
    NumberExprAST(double val, SourceLocation loc) : val(val), literal_location(std::move(loc)) {}
    llvm::Value* codegen() override;
    double getValue() const { return val; }
    const SourceLocation& getLiteralLocation() const { return literal_location; }
};

// Int literal (64-bit signed)
class IntExprAST : public ExprAST {
    std::int64_t val;
    SourceLocation literal_location;
public:
    IntExprAST(std::int64_t val, SourceLocation loc = {}) : val(val), literal_location(std::move(loc)) {}
    llvm::Value* codegen() override;
    std::int64_t getValue() const { return val; }
    const SourceLocation& getLiteralLocation() const { return literal_location; }
};

// Bool literal: true / false
class BoolExprAST : public ExprAST {
    bool val;
    SourceLocation literal_location;
public:
    BoolExprAST(bool val, SourceLocation loc = {}) : val(val), literal_location(std::move(loc)) {}
    llvm::Value* codegen() override;
    bool getValue() const { return val; }
    const SourceLocation& getLiteralLocation() const { return literal_location; }
};

enum class CastTarget { Int, Float, Bool };

// Explicit conversion: int(x), float(x), bool(x)
class TypeCastExprAST : public ExprAST {
    CastTarget target;
    std::unique_ptr<ExprAST> operand;
    SourceLocation cast_location; // location of the type name for diagnostics
public:
    TypeCastExprAST(CastTarget target, std::unique_ptr<ExprAST> operand, SourceLocation loc = {})
        : target(target), operand(std::move(operand)), cast_location(std::move(loc)) {}
    llvm::Value* codegen() override;
    CastTarget getTarget() const { return target; }
    ExprAST* getOperand() const { return operand.get(); }
    const SourceLocation& getCastLocation() const { return cast_location; }
};

class VariableExprAST : public ExprAST {
    std::string name;
    SourceLocation name_location{}; // location of identifier for diagnostics
public:
    VariableExprAST(const std::string& name) : name(name) {}
    VariableExprAST(const std::string& name, SourceLocation loc) : name(name), name_location(std::move(loc)) {}
    llvm::Value* codegen() override;
    const std::string& getName() const { return name; }
    const SourceLocation& getNameLocation() const { return name_location; }
};

class StringLiteralAST : public ExprAST {
    std::string value;
    SourceLocation literal_location; // location of string literal for diagnostics
public:
    StringLiteralAST(const std::string& value) : value(value), literal_location{} {}
    StringLiteralAST(const std::string& value, SourceLocation loc) : value(value), literal_location(std::move(loc)) {}
    llvm::Value* codegen() override;
    const std::string& getValue() const { return value; }
    const SourceLocation& getLiteralLocation() const { return literal_location; }
};

class UnaryExprAST : public ExprAST {
    char op;
    std::unique_ptr<ExprAST> operand;
    SourceLocation op_location; // location of operator for diagnostics
public:
    UnaryExprAST(char op, std::unique_ptr<ExprAST> operand)
        : op(op), operand(std::move(operand)), op_location{} {}
    UnaryExprAST(char op, std::unique_ptr<ExprAST> operand, SourceLocation loc)
        : op(op), operand(std::move(operand)), op_location(std::move(loc)) {}
    llvm::Value* codegen() override;
    char getOperator() const { return op; }
    ExprAST* getOperand() const { return operand.get(); }
    const SourceLocation& getOperatorLocation() const { return op_location; }
};

class BinaryExprAST : public ExprAST {
    char op;
    std::unique_ptr<ExprAST> lhs, rhs;
    SourceLocation op_location; // location of operator for diagnostics
public:
    BinaryExprAST(char op, std::unique_ptr<ExprAST> lhs, std::unique_ptr<ExprAST> rhs)
        : op(op), lhs(std::move(lhs)), rhs(std::move(rhs)), op_location{} {}
    BinaryExprAST(char op, std::unique_ptr<ExprAST> lhs, std::unique_ptr<ExprAST> rhs, SourceLocation loc)
        : op(op), lhs(std::move(lhs)), rhs(std::move(rhs)), op_location(std::move(loc)) {}
    llvm::Value* codegen() override;
    char getOperator() const { return op; }
    ExprAST* getLHS() const { return lhs.get(); }
    ExprAST* getRHS() const { return rhs.get(); }
    const SourceLocation& getOperatorLocation() const { return op_location; }
};

class AssignmentExprAST : public ExprAST {
    std::string varName;
    std::unique_ptr<ExprAST> value;
    bool is_mutable_declaration;
    AssignmentType assignment_type;
    SourceLocation name_location; // location of variable name for diagnostics
    std::optional<Type> declared_type;  // annotation of a mut declaration
    std::optional<Type> variable_type;
    bool in_cell = false;
public:
    AssignmentExprAST(const std::string& varName, std::unique_ptr<ExprAST> value)
        : varName(varName), value(std::move(value)), is_mutable_declaration(false), assignment_type(AssignmentType::DECLARATION), name_location{} {}
    AssignmentExprAST(const std::string& varName, std::unique_ptr<ExprAST> value,
                      SourceLocation loc)
        : varName(varName), value(std::move(value)), is_mutable_declaration(false), assignment_type(AssignmentType::DECLARATION), name_location(std::move(loc)) {}
    
    AssignmentExprAST(const std::string& varName, std::unique_ptr<ExprAST> value, 
                      bool is_mut, AssignmentType type)
    : varName(varName), value(std::move(value)), is_mutable_declaration(is_mut), assignment_type(type), name_location{} {}
    AssignmentExprAST(const std::string& varName, std::unique_ptr<ExprAST> value, 
                      bool is_mut, AssignmentType type, SourceLocation loc)
        : varName(varName), value(std::move(value)), is_mutable_declaration(is_mut), assignment_type(type), name_location(std::move(loc)) {}
    
    llvm::Value* codegen() override;
    const std::string& getVarName() const { return varName; }
    ExprAST* getValue() const { return value.get(); }
    bool isMutableDeclaration() const { return is_mutable_declaration; }
    AssignmentType getAssignmentType() const { return assignment_type; }
    const std::optional<Type>& getDeclaredType() const { return declared_type; }
    void setDeclaredType(Type type) { declared_type = std::move(type); }  // set by the parser
    // AIDEV-NOTE: type of the assigned variable, set by the type checker. Codegen needs it to tell arrays from
    // other ptr values and to widen 'mut x: float = 1;'. Empty in tests that skip the type checker.
    const std::optional<Type>& getVariableType() const { return variable_type; }
    void setVariableType(Type type) { variable_type = std::move(type); }
    // AIDEV-NOTE: true if this declares a variable that a mut() capture or an export shares, so that it needs a cell
    // (specs/memory.md). Set by the type checker through the pointer, because the capture comes after the declaration.
    bool isInCell() const { return in_cell; }
    bool* inCellFlag() { return &in_cell; }
    const SourceLocation& getNameLocation() const { return name_location; }
};

class PrintStmtAST : public ASTNode {
    std::unique_ptr<ExprAST> formatExpr;
    std::vector<std::unique_ptr<ExprAST>> args;
    SourceLocation print_location; // location of 'print' keyword for diagnostics
public:
    PrintStmtAST(std::unique_ptr<ExprAST> formatExpr) : formatExpr(std::move(formatExpr)), print_location{} {}
    PrintStmtAST(std::unique_ptr<ExprAST> formatExpr, std::vector<std::unique_ptr<ExprAST>> args) 
        : formatExpr(std::move(formatExpr)), args(std::move(args)), print_location{} {}
    PrintStmtAST(std::unique_ptr<ExprAST> formatExpr, SourceLocation loc)
        : formatExpr(std::move(formatExpr)), print_location(std::move(loc)) {}
    PrintStmtAST(std::unique_ptr<ExprAST> formatExpr, std::vector<std::unique_ptr<ExprAST>> args, SourceLocation loc) 
        : formatExpr(std::move(formatExpr)), args(std::move(args)), print_location(std::move(loc)) {}
    llvm::Value* codegen() override;
    ExprAST* getFormatExpr() const { return formatExpr.get(); }
    const std::vector<std::unique_ptr<ExprAST>>& getArgs() const { return args; }
    const SourceLocation& getPrintLocation() const { return print_location; }
    
    // Backward compatibility
    ExprAST* getExpr() const { return formatExpr.get(); }
};

class IfStmtAST : public ASTNode {
    std::unique_ptr<ExprAST> condition;
    std::unique_ptr<ASTNode> thenStmt;
    std::unique_ptr<ASTNode> elseStmt;
    SourceLocation if_location; // location of 'if' keyword for diagnostics
public:
    IfStmtAST(std::unique_ptr<ExprAST> condition, 
              std::unique_ptr<ASTNode> thenStmt,
              std::unique_ptr<ASTNode> elseStmt)
        : condition(std::move(condition)), 
          thenStmt(std::move(thenStmt)), 
          elseStmt(std::move(elseStmt)), if_location{} {}
    IfStmtAST(std::unique_ptr<ExprAST> condition, 
              std::unique_ptr<ASTNode> thenStmt,
              std::unique_ptr<ASTNode> elseStmt,
              SourceLocation loc)
        : condition(std::move(condition)), 
          thenStmt(std::move(thenStmt)), 
          elseStmt(std::move(elseStmt)), if_location(std::move(loc)) {}
    llvm::Value* codegen() override;
    ExprAST* getCondition() const { return condition.get(); }
    ASTNode* getThenStmt() const { return thenStmt.get(); }
    ASTNode* getElseStmt() const { return elseStmt.get(); }
    const SourceLocation& getIfLocation() const { return if_location; }
};

class WhileStmtAST : public ASTNode {
    std::unique_ptr<ExprAST> condition;
    std::unique_ptr<ASTNode> body;
    SourceLocation while_location; // location of 'while' keyword for diagnostics
public:
    WhileStmtAST(std::unique_ptr<ExprAST> condition, 
                 std::unique_ptr<ASTNode> body)
        : condition(std::move(condition)), 
          body(std::move(body)), while_location{} {}
    WhileStmtAST(std::unique_ptr<ExprAST> condition, 
                 std::unique_ptr<ASTNode> body,
                 SourceLocation loc)
        : condition(std::move(condition)), 
          body(std::move(body)), while_location(std::move(loc)) {}
    llvm::Value* codegen() override;
    ExprAST* getCondition() const { return condition.get(); }
    ASTNode* getBody() const { return body.get(); }
    const SourceLocation& getWhileLocation() const { return while_location; }
};

class BlockAST : public ASTNode {
    std::vector<std::unique_ptr<ASTNode>> statements;
public:
    BlockAST(std::vector<std::unique_ptr<ASTNode>> statements)
        : statements(std::move(statements)) {}
    llvm::Value* codegen() override;
    const std::vector<std::unique_ptr<ASTNode>>& getStatements() const { return statements; }
};

enum class ImportType { Named, Namespace, Default };

struct ImportedSymbol {
    std::string name;
    std::string alias;
    bool is_mutable = false;    // import { mut x }
    SourceLocation location{};  // location of the name for diagnostics

    const std::string& localName() const { return alias.empty() ? name : alias; }
};

class ImportStmtAST : public ASTNode {
    std::string moduleName;
    ImportType importType;
    std::vector<ImportedSymbol> symbols;
    std::string alias;
    SourceLocation location;
    std::string resolvedPath;  // ProgramAST::getModulePath() of the imported module
public:
    ImportStmtAST(std::string moduleName, ImportType importType, std::vector<ImportedSymbol> symbols, std::string alias, SourceLocation loc)
        : moduleName(std::move(moduleName)), importType(importType), symbols(std::move(symbols)), alias(std::move(alias)), location(std::move(loc)) {}
    
    llvm::Value* codegen() override { return nullptr; }
    
    const std::string& getModuleName() const { return moduleName; }
    ImportType getImportType() const { return importType; }
    const std::vector<ImportedSymbol>& getSymbols() const { return symbols; }
    const std::string& getAlias() const { return alias; }
    const std::string& getResolvedPath() const { return resolvedPath; }
    void setResolvedPath(std::string path) { resolvedPath = std::move(path); }  // set by ModuleResolver
    const SourceLocation& getLocation() const { return location; }
};

enum class ExportType { Named, Function, Default, Assignment };

struct ExportedSymbol {
    std::string name;
    std::string alias;
    SourceLocation location{};  // location of the name for diagnostics

    const std::string& publicName() const { return alias.empty() ? name : alias; }
};

class ExportStmtAST : public ASTNode {
    ExportType exportType;
    std::vector<ExportedSymbol> symbols;
    std::unique_ptr<ASTNode> declaration;
    SourceLocation location;
public:
    ExportStmtAST(ExportType exportType, std::vector<ExportedSymbol> symbols, std::unique_ptr<ASTNode> declaration, SourceLocation loc)
        : exportType(exportType), symbols(std::move(symbols)), declaration(std::move(declaration)), location(std::move(loc)) {}
    
    llvm::Value* codegen() override;
    
    ExportType getExportType() const { return exportType; }
    const std::vector<ExportedSymbol>& getSymbols() const { return symbols; }
    // Names this statement makes public, for both 'export x = 1;' and 'export { x };'
    std::vector<ExportedSymbol> getExportedNames() const {
        if (auto* assign = dynamic_cast<AssignmentExprAST*>(declaration.get())) {
            return {{assign->getVarName(), "", assign->getNameLocation()}};
        }
        return symbols;
    }
    ASTNode* getDeclaration() const { return declaration.get(); }
    const SourceLocation& getLocation() const { return location; }
};

// AIDEV-NOTE: ModuleResolver returns one outer ProgramAST whose statements are the modules, each a
// ProgramAST with a module path and its own scope. Exports stay in statements to keep source order.
class ProgramAST : public ASTNode {
    std::vector<std::unique_ptr<ImportStmtAST>> imports;
    std::vector<std::unique_ptr<ASTNode>> statements;
    std::string modulePath;
public:
    ProgramAST(std::vector<std::unique_ptr<ASTNode>> statements)
        : statements(std::move(statements)) {}
    ProgramAST(std::vector<std::unique_ptr<ImportStmtAST>> imports,
               std::vector<std::unique_ptr<ASTNode>> statements)
        : imports(std::move(imports)), statements(std::move(statements)) {}
    llvm::Value* codegen() override;
    
    const std::vector<std::unique_ptr<ImportStmtAST>>& getImports() const { return imports; }
    const std::vector<std::unique_ptr<ASTNode>>& getStatements() const { return statements; }
    // Identifies the module; empty unless loaded by ModuleResolver
    const std::string& getModulePath() const { return modulePath; }
    void setModulePath(std::string path) { modulePath = std::move(path); }
};

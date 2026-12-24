#pragma once
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Value.h"
#include "lexer.h"
#include "types.h"
#include <map>
#include <memory>
#include <vector>
#include <string>

class CodeGen {
private:
    std::unique_ptr<llvm::LLVMContext> context;
    std::unique_ptr<llvm::Module> module;
    std::unique_ptr<llvm::IRBuilder<>> builder;
        // Enhanced symbol representation with mutability & scope tracking
        struct Symbol {
                std::string name;
            llvm::Value* storage;      // address of the value: a stack alloca, or the payload of cell
            llvm::Type* type;          // type of the stored value
            llvm::Value* cell = nullptr; // object that holds the variable if closures or modules share it
                bool is_mutable;
                bool is_initialized;
                SourceLocation declaration_site;
                int scope_level;
            Type value_type;           // ptr values do not tell arrays from strings and functions

                Symbol() = default;
            Symbol(const std::string& n,
                   llvm::Value* a,
                   llvm::Type* t,
                             bool mut = false,
                             bool init = true,
                             SourceLocation loc = {},
                             int scope = 0,
                             Type valueType = {})
                : name(n), storage(a), type(t), is_mutable(mut), is_initialized(init),
                            declaration_site(loc), scope_level(scope), value_type(std::move(valueType)) {}
        };

        // Stack of scopes (innermost at back)
        std::vector<std::map<std::string, Symbol>> scopes;
    // References that the end of a scope releases (specs/memory.md), one entry per scope.
    // AIDEV-NOTE: separate from the symbols, because a scope also has borrowed names, and names can be declared twice.
    struct Owned {
        llvm::Value* value;
        bool is_storage;  // value is the address of the variable that holds the reference
    };
    struct OwnedScope {
        std::vector<Owned> references;
        bool is_function = false;
    };
    std::vector<OwnedScope> ownedScopes;
    std::vector<Owned> programOwned;  // variables of modules that have ended
    void releaseAll(const std::vector<Owned>& references);
    // Exported variables by module path and public name
    std::map<std::string, std::map<std::string, Symbol>> moduleExports;
    std::string sourceFileName;

    // AIDEV-NOTE: Self-referential function support — set to the variable name being assigned
    // to when generating a recursive function literal. FunctionLiteralAST::codegen() reads
    // this to bind the name to the closure argument inside the function body.
    std::string pendingSelfRefVar;

public:
    CodeGen(const std::string& moduleName, const std::string& sourceFile = "");
    
    llvm::LLVMContext& getContext() { return *context; }
    llvm::Module& getModule() { return *module; }
    llvm::IRBuilder<>& getBuilder() { return *builder; }

    // Scope management
    void enterScope(bool is_function = false);
    // Also releases what the scope owns, unless the current block has already returned
    void exitScope();
    // Ends the scope of a module. Its variables live until releaseProgram(), because other modules may use them.
    void exitModuleScope();
    void releaseProgram();
    // Hands a reference over to the current scope: a value, or the variable at the address storage
    void own(llvm::Value* value);
    void ownVariable(llvm::Value* storage);
    // For a return: releases what all scopes of the current function own, which stay open for the code after it
    void releaseFunction();

    // Variable APIs (enhanced)
    // Back-compat: createVariable declares an immutable variable in the current scope
    llvm::AllocaInst* createVariable(const std::string& name);
    // Declare variable with explicit mutability and location; type defaults to double (Float)
    llvm::AllocaInst* declareVariable(const std::string& name, bool is_mutable,
                                      const SourceLocation& loc = SourceLocation{},
                                      llvm::Type* type = nullptr, const Type& value_type = {});
    // AIDEV-NOTE: declaring does not make the scope the owner; call ownVariable() unless it is borrowed.
    // Lookup variable storage from innermost scope outward
    llvm::Value* getVariable(const std::string& name);
    llvm::Type* getVariableType(const std::string& name) const;
    Type getValueType(const std::string& name) const;
    bool isArrayVariable(const std::string& name) const { return getValueType(name).isArray(); }
    // Current value of a variable. AIDEV-NOTE: a caller that keeps an array it loads must mark it as shared.
    llvm::Value* loadVariable(const std::string& name, const SourceLocation& loc);
    // Declares a new variable in the current scope and initializes it with value, a reference that the scope then owns
    // if value_type is managed. AIDEV-NOTE: a variable in a cell can outlive its frame. The cell is allocated where the
    // variable is declared, so each loop iteration gets its own.
    void defineVariable(const std::string& name, bool is_mutable, const SourceLocation& loc, llvm::Value* value,
                        const Type& value_type, bool in_cell);
    // Cell of a variable. Throws if it has none: the type checker did not mark the declaration (isInCell()).
    llvm::Value* getCell(const std::string& name) const;
    // True if the variable keeps its value until its scope ends. A variable in a cell does not, even if its name is
    // read-only here: the module that exports it can change it.
    bool isConstant(const std::string& name) const;
    // Bind name in the current scope to a borrowed cell (a mut() capture)
    void bindCell(const std::string& name, llvm::Value* cell, llvm::Type* type, const SourceLocation& loc,
                  const Type& value_type);
    // AIDEV-NOTE: an import is bound to the storage of the exported variable, so modules share its value.
    // The type checker validates names and mutability first; unknown names here are internal errors.
    void exportVariable(const std::string& modulePath, const std::string& name, const std::string& publicName);
    void importVariable(const std::string& modulePath, const std::string& publicName,
                        const std::string& localName, bool is_mutable, const SourceLocation& loc);
    // Back-compat setter: sets/overwrites symbol in current scope as immutable
    void setVariable(const std::string& name, llvm::AllocaInst* alloca);

    // Symbol/introspection helpers
    bool canReassign(const std::string& name) const; // true if found and mutable
    bool canShadow(const std::string& name) const;   // always true (language allows)
    // Lookup helpers
    const Symbol* lookupNearestSymbol(const std::string& name) const;
    const Symbol* lookupCurrentSymbol(const std::string& name) const;

    // Convenience helpers for current scope to avoid exposing Symbol outside
    bool hasCurrentSymbol(const std::string& name) const;
    bool isCurrentSymbolMutable(const std::string& name) const;
    llvm::Value* getCurrentAlloca(const std::string& name) const;
    // Nearest-scope convenience helpers
    bool hasNearestSymbol(const std::string& name) const { return lookupNearestSymbol(name) != nullptr; }
    bool isNearestSymbolMutable(const std::string& name) const {
        auto* s = lookupNearestSymbol(name); return s ? s->is_mutable : false;
    }
    llvm::Value* getNearestAlloca(const std::string& name) const {
        auto* s = lookupNearestSymbol(name); return s ? s->storage : nullptr;
    }
    
    llvm::Function* getPrintfDeclaration();
    llvm::Function* getMallocDeclaration();

    // AIDEV-NOTE: Value types are identified by LLVM type:
    // i64=Int, double=Float, i1=Bool, ptr=String, array or function value (the type checker tells them apart).
    // Conversions throw std::runtime_error for non-numeric (ptr) values.
    llvm::Value* toInt(llvm::Value* v);    // Bool: 0/1, Float: truncate toward zero (saturating)
    llvm::Value* toFloat(llvm::Value* v);  // Bool: 0.0/1.0
    llvm::Value* toBool(llvm::Value* v);   // v != 0
    // Implicit conversion to a variable's type: widening only (Bool -> Int -> Float)
    llvm::Value* promoteTo(llvm::Value* v, llvm::Type* target);
    llvm::Type* toLLVMType(const Type& type);
    // LLVM type of the code behind a function value: the parameters followed by the closure
    llvm::FunctionType* toLLVMFunctionType(const Type& signature);
    
    // Self-referential function support (for recursive functions)
    void setPendingSelfRefVar(const std::string& name) { pendingSelfRefVar = name; }
    void clearPendingSelfRefVar() { pendingSelfRefVar.clear(); }
    const std::string& getPendingSelfRefVar() const { return pendingSelfRefVar; }

    void printModule();
    void writeObjectFile(const std::string& filename);
    void setSourceFileName(const std::string& filename);
};

class ASTNode;
class ExprAST;
// AIDEV-NOTE: the only test for whether the result of expr.codegen() is a reference that the caller must store, pass on
// or release. Assignments return a value that still belongs to the variable or element.
bool returnsOwned(const ExprAST& expr);

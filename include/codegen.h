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
            llvm::Value* storage;      // stack alloca, or heap slot once shared with a closure
            llvm::Type* type;          // type of the stored value
            llvm::Instruction* initStore = nullptr; // store that initializes the declaration
                bool is_mutable;
                bool is_initialized;
                SourceLocation declaration_site;
                int scope_level;
            bool is_array;             // ptr values do not tell arrays from strings and functions

                Symbol() = default;
            Symbol(const std::string& n,
                   llvm::Value* a,
                   llvm::Type* t,
                             bool mut = false,
                             bool init = true,
                             SourceLocation loc = {},
                             int scope = 0,
                             bool array = false)
                : name(n), storage(a), type(t), is_mutable(mut), is_initialized(init),
                            declaration_site(loc), scope_level(scope), is_array(array) {}
        };

        // Stack of scopes (innermost at back)
        std::vector<std::map<std::string, Symbol>> scopes;
    // Exported variables by module path and public name
    std::map<std::string, std::map<std::string, Symbol>> moduleExports;
    std::string sourceFileName;

    // AIDEV-NOTE: Self-referential function support — set to the variable name being assigned
    // to when generating a recursive function literal. FunctionLiteralAST::codegen() reads
    // this to reconstruct the closure self-bundle inside the inner function body.
    std::string pendingSelfRefVar;

public:
    CodeGen(const std::string& moduleName, const std::string& sourceFile = "");
    
    llvm::LLVMContext& getContext() { return *context; }
    llvm::Module& getModule() { return *module; }
    llvm::IRBuilder<>& getBuilder() { return *builder; }

    // Scope management
    void enterScope();
    void exitScope();

    // Variable APIs (enhanced)
    // Back-compat: createVariable declares an immutable variable in the current scope
    llvm::AllocaInst* createVariable(const std::string& name);
    // Declare variable with explicit mutability and location; type defaults to double (Float)
    llvm::AllocaInst* declareVariable(const std::string& name, bool is_mutable,
                                      const SourceLocation& loc = SourceLocation{},
                                      llvm::Type* type = nullptr, bool is_array = false);
    // Lookup variable storage from innermost scope outward
    llvm::Value* getVariable(const std::string& name);
    llvm::Type* getVariableType(const std::string& name) const;
    bool isArrayVariable(const std::string& name) const;
    // Current value of a variable. AIDEV-NOTE: a caller that keeps an array it loads must mark it as shared.
    llvm::Value* loadVariable(const std::string& name, const SourceLocation& loc);
    // Remember the store that initializes a variable declared in the current scope
    void setInitStore(const std::string& name, llvm::Instruction* store);
    // AIDEV-NOTE: moves a mutable variable to the heap so a closure can outlive its frame. The slot
    // is allocated where the variable is declared, so each loop iteration gets its own.
    llvm::Value* shareVariable(const std::string& name);
    // Bind name in the current scope to storage that already exists (a captured heap slot)
    void bindVariable(const std::string& name, llvm::Value* storage, llvm::Type* type, bool is_mutable,
                      const SourceLocation& loc, bool is_array);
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
    // LLVM type of the code behind a function value: the parameters followed by the env pointer
    llvm::FunctionType* toLLVMFunctionType(const Type& signature);
    
    // Self-referential function support (for recursive functions)
    void setPendingSelfRefVar(const std::string& name) { pendingSelfRefVar = name; }
    void clearPendingSelfRefVar() { pendingSelfRefVar.clear(); }
    const std::string& getPendingSelfRefVar() const { return pendingSelfRefVar; }

    void printModule();
    void writeObjectFile(const std::string& filename);
    void setSourceFileName(const std::string& filename);
};
#pragma once
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Value.h"
#include "lexer.h"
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
            llvm::AllocaInst* allocaInst;
                bool is_mutable;
                bool is_initialized;
                SourceLocation declaration_site;
                int scope_level;

                Symbol() = default;
            Symbol(const std::string& n,
                   llvm::AllocaInst* a,
                             bool mut = false,
                             bool init = true,
                             SourceLocation loc = {},
                             int scope = 0)
                : name(n), allocaInst(a), is_mutable(mut), is_initialized(init),
                            declaration_site(loc), scope_level(scope) {}
        };

        // Stack of scopes (innermost at back)
        std::vector<std::map<std::string, Symbol>> scopes;
    std::string sourceFileName;

    // AIDEV-NOTE: Mutable capture sync stack — one entry per function being generated.
    // Each entry is a list of {local_alloca, shared_heap_ptr} pairs. When a return
    // is emitted, emitMutCaptureSyncs() stores local values back to heap storage so
    // the shared state persists across closure calls.

    // AIDEV-NOTE: Self-referential function support — set to the variable name being assigned
    // to when generating a recursive function literal. FunctionLiteralAST::codegen() reads
    // this to reconstruct the closure self-bundle inside the inner function body.
    std::string pendingSelfRefVar;

public:
    struct MutCaptureSync {
        llvm::AllocaInst* localAlloca;  // mutable local alloca inside closure
        llvm::Value*      sharedPtr;    // pointer to shared 8-byte heap slot
    };
private:
    std::vector<std::vector<MutCaptureSync>> mutCaptureSyncStack;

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
                                      llvm::Type* type = nullptr);
    // Lookup variable alloca from innermost scope outward
    llvm::AllocaInst* getVariable(const std::string& name);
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
    llvm::AllocaInst* getCurrentAlloca(const std::string& name) const;
    // Nearest-scope convenience helpers
    bool hasNearestSymbol(const std::string& name) const { return lookupNearestSymbol(name) != nullptr; }
    bool isNearestSymbolMutable(const std::string& name) const {
        auto* s = lookupNearestSymbol(name); return s ? s->is_mutable : false;
    }
    llvm::AllocaInst* getNearestAlloca(const std::string& name) const {
        auto* s = lookupNearestSymbol(name); return s ? s->allocaInst : nullptr;
    }
    
    llvm::Function* getPrintfDeclaration();

    // AIDEV-NOTE: Value types are identified by LLVM type:
    // i64=Int, double=Float or function value, i1=Bool, ptr=String.
    // Conversions throw std::runtime_error for non-numeric (String) values.
    llvm::Value* toInt(llvm::Value* v);    // Bool: 0/1, Float: truncate toward zero (saturating)
    llvm::Value* toFloat(llvm::Value* v);  // Bool: 0.0/1.0
    llvm::Value* toBool(llvm::Value* v);   // v != 0
    // Implicit conversion to a variable's type: widening only (Bool -> Int -> Float)
    llvm::Value* promoteTo(llvm::Value* v, llvm::Type* target);
    
    // Mutable capture sync stack management
    void pushMutCaptureSyncs(std::vector<MutCaptureSync> syncs);
    void popMutCaptureSyncs();
    void emitMutCaptureSyncs();  // emit stores: local alloca → shared heap, top of stack

    // Self-referential function support (for recursive functions)
    void setPendingSelfRefVar(const std::string& name) { pendingSelfRefVar = name; }
    void clearPendingSelfRefVar() { pendingSelfRefVar.clear(); }
    const std::string& getPendingSelfRefVar() const { return pendingSelfRefVar; }

    void printModule();
    void writeObjectFile(const std::string& filename);
    void setSourceFileName(const std::string& filename);
};
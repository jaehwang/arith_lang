#include "codegen.h"
#include "array_ast.h"
#include "ast.h"
#include "function_ast.h"
#include "lexer.h"
#include "memory_runtime.h"
#include "parser.h" // for ParseError
#include "llvm/IR/Type.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/BasicBlock.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/Support/raw_ostream.h"
#include <stdexcept>
#include <vector>

static std::unique_ptr<CodeGen> codeGenInstance;

CodeGen::CodeGen(const std::string& moduleName, const std::string& sourceFile) : sourceFileName(sourceFile) {
    context = std::make_unique<llvm::LLVMContext>();
    module = std::make_unique<llvm::Module>(moduleName, *context);
    builder = std::make_unique<llvm::IRBuilder<>>(*context);
    // Initialize global scope
    scopes.emplace_back();
    ownedScopes.emplace_back();
    
    if (!sourceFileName.empty()) {
        module->setSourceFileName(sourceFileName);
    }
}

llvm::AllocaInst* CodeGen::createVariable(const std::string& name) {
    return declareVariable(name, /*is_mutable=*/false, SourceLocation{sourceFileName, 1, 1});
}

llvm::AllocaInst* CodeGen::declareVariable(const std::string& name, bool is_mutable,
                                           const SourceLocation& loc,
                                           llvm::Type* type, const Type& value_type) {
    if (!type) type = llvm::Type::getDoubleTy(*context);
    // Ensure we have a valid insertion point and function (unit tests may call without setup)
    llvm::Function* function = nullptr;
    if (auto* insertBB = builder->GetInsertBlock()) {
        function = insertBB->getParent();
    }
    if (!function) {
        // Create a private stub function and entry block for allocations
        auto* funcTy = llvm::FunctionType::get(llvm::Type::getDoubleTy(*context), /*isVarArg=*/false);
        function = llvm::Function::Create(
            funcTy,
            llvm::Function::InternalLinkage,
            "__init",
            *module
        );
        auto* entryBB = llvm::BasicBlock::Create(*context, "entry", function);
        builder->SetInsertPoint(entryBB);
    }
    llvm::IRBuilder<> tmpB(&function->getEntryBlock(), function->getEntryBlock().begin());
    llvm::AllocaInst* alloca = tmpB.CreateAlloca(type, nullptr, name);
    int scope_level = static_cast<int>(scopes.size()) - 1;
    scopes.back()[name] = Symbol{name, alloca, type, is_mutable, true, loc, scope_level, value_type};
    return alloca;
}

llvm::Value* CodeGen::getVariable(const std::string& name) {
    for (int i = static_cast<int>(scopes.size()) - 1; i >= 0; --i) {
        auto it = scopes[i].find(name);
    if (it != scopes[i].end()) return it->second.storage;
    }
    return nullptr;
}

void CodeGen::setVariable(const std::string& name, llvm::AllocaInst* alloca) {
    int scope_level = static_cast<int>(scopes.size()) - 1;
    scopes.back()[name] = Symbol{name, alloca, alloca->getAllocatedType(), /*is_mutable=*/false, true,
                                 SourceLocation{sourceFileName, 1, 1}, scope_level};
}

llvm::Type* CodeGen::getVariableType(const std::string& name) const {
    auto* s = lookupNearestSymbol(name);
    return s ? s->type : nullptr;
}

Type CodeGen::getValueType(const std::string& name) const {
    auto* s = lookupNearestSymbol(name);
    return s ? s->value_type : Type{};
}

llvm::Value* CodeGen::loadVariable(const std::string& name, const SourceLocation& loc) {
    auto* s = lookupNearestSymbol(name);
    // Propagate as ParseError with identifier location for better diagnostics
    if (!s) throw ParseError("cannot find value '" + name + "' in this scope", loc);
    return builder->CreateLoad(s->type, s->storage, name);
}

void CodeGen::setInitStore(const std::string& name, llvm::Instruction* store) {
    scopes.back().at(name).initStore = store;
}

llvm::Value* CodeGen::shareVariable(const std::string& name) {
    auto* sym = const_cast<Symbol*>(lookupNearestSymbol(name));
    if (!sym) return nullptr;
    auto* alloca = llvm::dyn_cast<llvm::AllocaInst>(sym->storage);
    if (!alloca) return sym->storage; // already on the heap

    llvm::IRBuilder<> declBuilder(sym->initStore ? sym->initStore : alloca->getNextNode());
    auto* size = llvm::ConstantInt::get(llvm::Type::getInt64Ty(*context), 8);
    auto* slot = declBuilder.CreateCall(getMallocDeclaration(), {size}, name + "_shared");
    alloca->replaceAllUsesWith(slot);
    alloca->eraseFromParent();
    sym->storage = slot;
    return slot;
}

void CodeGen::bindVariable(const std::string& name, llvm::Value* storage, llvm::Type* type,
                           bool is_mutable, const SourceLocation& loc, const Type& value_type) {
    int scope_level = static_cast<int>(scopes.size()) - 1;
    scopes.back()[name] = Symbol{name, storage, type, is_mutable, true, loc, scope_level, value_type};
}

void CodeGen::exportVariable(const std::string& modulePath, const std::string& name,
                             const std::string& publicName) {
    // A mut() capture in an importing module must not replace the storage recorded here,
    // so mutable variables move to the heap first
    if (isNearestSymbolMutable(name)) shareVariable(name);
    auto* sym = lookupNearestSymbol(name);
    if (!sym) throw std::runtime_error("exported variable '" + name + "' has no storage");
    moduleExports[modulePath][publicName] = *sym;
}

void CodeGen::importVariable(const std::string& modulePath, const std::string& publicName,
                             const std::string& localName, bool is_mutable, const SourceLocation& loc) {
    const auto& exports = moduleExports[modulePath];
    auto it = exports.find(publicName);
    if (it == exports.end()) {
        throw std::runtime_error("'" + publicName + "' is not exported by module '" + modulePath + "'");
    }
    bindVariable(localName, it->second.storage, it->second.type, is_mutable, loc, it->second.value_type);
}

void CodeGen::enterScope(bool is_function) {
    scopes.emplace_back();
    ownedScopes.emplace_back();
    ownedScopes.back().is_function = is_function;
}

void CodeGen::exitScope() {
    auto* block = builder->GetInsertBlock();
    if (block && !block->getTerminator()) releaseAll(ownedScopes.back().references);
    scopes.pop_back();
    ownedScopes.pop_back();
    if (scopes.empty()) {
        // Ensure there is always at least one scope to avoid edge cases
        scopes.emplace_back();
        ownedScopes.emplace_back();
    }
}

void CodeGen::exitModuleScope() {
    auto& references = ownedScopes.back().references;
    programOwned.insert(programOwned.end(), references.begin(), references.end());
    references.clear();
    exitScope();
}

void CodeGen::releaseProgram() {
    releaseAll(ownedScopes.back().references);
    ownedScopes.back().references.clear();
    releaseAll(programOwned);
    programOwned.clear();
}

void CodeGen::own(llvm::Value* value) { ownedScopes.back().references.push_back({value, false}); }

void CodeGen::ownVariable(llvm::Value* storage) { ownedScopes.back().references.push_back({storage, true}); }

void CodeGen::releaseFunction() {
    for (size_t i = ownedScopes.size(); i-- > 0;) {
        releaseAll(ownedScopes[i].references);
        if (ownedScopes[i].is_function) break;
    }
}

void CodeGen::releaseAll(const std::vector<Owned>& references) {
    for (auto it = references.rbegin(); it != references.rend(); ++it) {
        auto* value = it->is_storage ? builder->CreateLoad(builder->getPtrTy(), it->value, "owned") : it->value;
        memory_runtime::release(*builder, value);
    }
}

bool returnsOwned(const ExprAST& expr) {
    if (dynamic_cast<const AssignmentExprAST*>(&expr) || dynamic_cast<const IndexAssignExprAST*>(&expr)) return false;
    return expr.getType().isManaged();
}

// Releases the result of a statement that is only an expression
static void discardResult(const ASTNode* stmt, llvm::Value* result) {
    auto* expr = dynamic_cast<const ExprAST*>(stmt);
    if (expr && returnsOwned(*expr)) memory_runtime::release(codeGenInstance->getBuilder(), result);
}

bool CodeGen::canReassign(const std::string& name) const {
    for (int i = static_cast<int>(scopes.size()) - 1; i >= 0; --i) {
        auto it = scopes[i].find(name);
        if (it != scopes[i].end()) return it->second.is_mutable;
    }
    return false;
}

bool CodeGen::canShadow(const std::string& /*name*/) const {
    return true; // Language allows shadowing in inner scopes
}

const CodeGen::Symbol* CodeGen::lookupNearestSymbol(const std::string& name) const {
    for (int i = static_cast<int>(scopes.size()) - 1; i >= 0; --i) {
        auto it = scopes[i].find(name);
        if (it != scopes[i].end()) return &it->second;
    }
    return nullptr;
}

const CodeGen::Symbol* CodeGen::lookupCurrentSymbol(const std::string& name) const {
    if (scopes.empty()) return nullptr;
    auto it = scopes.back().find(name);
    if (it != scopes.back().end()) return &it->second;
    return nullptr;
}

bool CodeGen::hasCurrentSymbol(const std::string& name) const {
    return lookupCurrentSymbol(name) != nullptr;
}

bool CodeGen::isCurrentSymbolMutable(const std::string& name) const {
    auto* s = lookupCurrentSymbol(name);
    return s ? s->is_mutable : false;
}

llvm::Value* CodeGen::getCurrentAlloca(const std::string& name) const {
    auto* s = lookupCurrentSymbol(name);
    return s ? s->storage : nullptr;
}

llvm::Function* CodeGen::getPrintfDeclaration() {
    llvm::Function* printfFunc = module->getFunction("printf");
    if (!printfFunc) {
        llvm::FunctionType* printfType = llvm::FunctionType::get(
            llvm::Type::getInt32Ty(*context),
            {llvm::PointerType::getUnqual(*context)}, 
            true
        );
        printfFunc = llvm::Function::Create(
            printfType, 
            llvm::Function::ExternalLinkage, 
            "printf", 
            *module
        );
    }
    return printfFunc;
}

llvm::Function* CodeGen::getMallocDeclaration() {
    if (auto* fn = module->getFunction("malloc")) return fn;
    auto* mallocType = llvm::FunctionType::get(
        llvm::PointerType::getUnqual(*context), {llvm::Type::getInt64Ty(*context)}, /*isVarArg=*/false);
    return llvm::Function::Create(mallocType, llvm::Function::ExternalLinkage, "malloc", *module);
}

llvm::Value* CodeGen::toInt(llvm::Value* v) {
    auto* i64 = llvm::Type::getInt64Ty(*context);
    auto* ty = v->getType();
    if (ty == i64) return v;
    // Bool is unsigned: a signed extension would turn true into -1
    if (ty->isIntegerTy(1)) return builder->CreateZExt(v, i64, "booltoint");
    if (ty->isDoubleTy()) {
        // Plain fptosi is undefined for NaN and out-of-range values
        return builder->CreateIntrinsic(llvm::Intrinsic::fptosi_sat, {i64, ty}, {v}, nullptr, "floattoint");
    }
    throw std::runtime_error("cannot convert string to a number");
}

llvm::Value* CodeGen::toFloat(llvm::Value* v) {
    auto* f64 = llvm::Type::getDoubleTy(*context);
    auto* ty = v->getType();
    if (ty == f64) return v;
    if (ty->isIntegerTy(1)) return builder->CreateUIToFP(v, f64, "booltofloat");
    if (ty->isIntegerTy(64)) return builder->CreateSIToFP(v, f64, "inttofloat");
    throw std::runtime_error("cannot convert string to a number");
}

llvm::Value* CodeGen::toBool(llvm::Value* v) {
    auto* ty = v->getType();
    if (ty->isIntegerTy(1)) return v;
    if (ty->isIntegerTy(64)) {
        return builder->CreateICmpNE(v, llvm::ConstantInt::get(ty, 0), "tobool");
    }
    if (ty->isDoubleTy()) {
        return builder->CreateFCmpONE(v, llvm::ConstantFP::get(ty, 0.0), "tobool");
    }
    throw std::runtime_error("cannot convert string to a bool");
}

llvm::Value* CodeGen::promoteTo(llvm::Value* v, llvm::Type* target) {
    auto* ty = v->getType();
    if (ty == target) return v;
    if (target->isDoubleTy()) return toFloat(v);
    if (target->isIntegerTy(64) && ty->isIntegerTy(1)) return toInt(v);
    throw std::runtime_error("cannot assign a value of a different type without an explicit cast");
}

llvm::Type* CodeGen::toLLVMType(const Type& type) {
    switch (type.kind) {
        case TypeKind::Bool:  return llvm::Type::getInt1Ty(*context);
        case TypeKind::Int:   return llvm::Type::getInt64Ty(*context);
        case TypeKind::Float: return llvm::Type::getDoubleTy(*context);
        case TypeKind::String:
        case TypeKind::Function:
        case TypeKind::Array: break;
    }
    return llvm::PointerType::getUnqual(*context);
}

llvm::FunctionType* CodeGen::toLLVMFunctionType(const Type& signature) {
    std::vector<llvm::Type*> params;
    for (const auto& p : signature.params) params.push_back(toLLVMType(p));
    params.push_back(llvm::PointerType::getUnqual(*context));
    return llvm::FunctionType::get(toLLVMType(*signature.result), params, /*isVarArg=*/false);
}

void CodeGen::printModule() {
    module->print(llvm::outs(), nullptr);
}

void CodeGen::setSourceFileName(const std::string& filename) {
    sourceFileName = filename;
    if (module) {
        module->setSourceFileName(filename);
    }
}

llvm::Value* NumberExprAST::codegen() {
    return llvm::ConstantFP::get(codeGenInstance->getContext(), llvm::APFloat(val));
}

llvm::Value* IntExprAST::codegen() {
    return llvm::ConstantInt::getSigned(llvm::Type::getInt64Ty(codeGenInstance->getContext()), val);
}

llvm::Value* BoolExprAST::codegen() {
    return llvm::ConstantInt::getBool(codeGenInstance->getContext(), val);
}

llvm::Value* TypeCastExprAST::codegen() {
    llvm::Value* v = operand->codegen();
    if (!v) return nullptr;
    switch (target) {
        case CastTarget::Int:   return codeGenInstance->toInt(v);
        case CastTarget::Float: return codeGenInstance->toFloat(v);
        case CastTarget::Bool:  return codeGenInstance->toBool(v);
    }
    throw std::runtime_error("Invalid cast target");
}

llvm::Value* VariableExprAST::codegen() {
    llvm::Value* value = codeGenInstance->loadVariable(name, name_location);
    const Type type = codeGenInstance->getValueType(name);
    if (type.isManaged()) memory_runtime::retain(codeGenInstance->getBuilder(), value);
    return value;
}

llvm::Value* StringLiteralAST::codegen() {
    return codeGenInstance->getBuilder().CreateGlobalString(value, "str");
}

llvm::Value* UnaryExprAST::codegen() {
    llvm::Value* operandV = operand->codegen();
    if (!operandV) return nullptr;
    
    switch (op) {
        case '-':
            if (operandV->getType()->isDoubleTy()) {
                return codeGenInstance->getBuilder().CreateFNeg(operandV, "negtmp");
            }
            return codeGenInstance->getBuilder().CreateNeg(codeGenInstance->toInt(operandV), "negtmp");
        default:
            throw std::runtime_error("Invalid unary operator");
    }
}

llvm::Value* BinaryExprAST::codegen() {
    llvm::Value* l = lhs->codegen();
    llvm::Value* r = rhs->codegen();
    if (!l || !r) return nullptr;
    
    auto& builder = codeGenInstance->getBuilder();

    // Promote operands to a common type. '/' is always a Float division;
    // Bool operands are promoted to Int so that true > false holds.
    const bool useFloat = op == '/' || l->getType()->isDoubleTy() || r->getType()->isDoubleTy();
    l = useFloat ? codeGenInstance->toFloat(l) : codeGenInstance->toInt(l);
    r = useFloat ? codeGenInstance->toFloat(r) : codeGenInstance->toInt(r);

    switch (op) {
        case '+':
            return useFloat ? builder.CreateFAdd(l, r, "addtmp") : builder.CreateAdd(l, r, "addtmp");
        case '-':
            return useFloat ? builder.CreateFSub(l, r, "subtmp") : builder.CreateSub(l, r, "subtmp");
        case '*':
            return useFloat ? builder.CreateFMul(l, r, "multmp") : builder.CreateMul(l, r, "multmp");
        case '/':
            return builder.CreateFDiv(l, r, "divtmp");
        case TOK_LT:
            return useFloat ? builder.CreateFCmpOLT(l, r, "cmptmp") : builder.CreateICmpSLT(l, r, "cmptmp");
        case TOK_LTE:
            return useFloat ? builder.CreateFCmpOLE(l, r, "cmptmp") : builder.CreateICmpSLE(l, r, "cmptmp");
        case TOK_GT:
            return useFloat ? builder.CreateFCmpOGT(l, r, "cmptmp") : builder.CreateICmpSGT(l, r, "cmptmp");
        case TOK_GTE:
            return useFloat ? builder.CreateFCmpOGE(l, r, "cmptmp") : builder.CreateICmpSGE(l, r, "cmptmp");
        case TOK_EQ:
            return useFloat ? builder.CreateFCmpOEQ(l, r, "cmptmp") : builder.CreateICmpEQ(l, r, "cmptmp");
        case TOK_NEQ:
            return useFloat ? builder.CreateFCmpONE(l, r, "cmptmp") : builder.CreateICmpNE(l, r, "cmptmp");
        default:
            throw std::runtime_error("Invalid binary operator");
    }
}

llvm::Value* AssignmentExprAST::codegen() {
    // Detect self-referential function literal (recursive function):
    // if the RHS is a fn literal that references the LHS variable in its body,
    // set pendingSelfRefVar so FunctionLiteralAST::codegen() can build a self-bundle.
    bool isSelfRef = false;
    if (!is_mutable_declaration) {
        if (auto* fnLit = dynamic_cast<FunctionLiteralAST*>(value.get())) {
            if (functionBodyReferencesVar(fnLit, varName)) {
                isSelfRef = true;
                codeGenInstance->setPendingSelfRefVar(varName);
            }
        }
    }

    llvm::Value* val = value->codegen();

    if (isSelfRef) codeGenInstance->clearPendingSelfRefVar();

    if (!val) return nullptr;

    // Determine how to handle binding based on mutability and scope
    const bool isMutDecl = is_mutable_declaration;
    llvm::Value* target = nullptr;
    const Type valueType = variable_type.value_or(Type{});
    bool isNew = false;
    auto declare = [&] {
        isNew = true;
        auto* type = variable_type ? codeGenInstance->toLLVMType(*variable_type) : val->getType();
        return codeGenInstance->declareVariable(
            varName, isMutDecl, SourceLocation{codeGenInstance->getModule().getSourceFileName(), 1, 1}, type,
            valueType);
    };

    if (isMutDecl) {
        // Explicit mutable declaration: always create a new alloca in current scope
        target = declare();
    } else {
        // No 'mut'
        if (codeGenInstance->hasCurrentSymbol(varName) && codeGenInstance->isCurrentSymbolMutable(varName)) {
            // Mutation of existing mutable variable in current scope
            target = codeGenInstance->getCurrentAlloca(varName);
        } else if (codeGenInstance->hasCurrentSymbol(varName)) {
            // Shadowing: new immutable binding (redeclare in current scope)
            target = declare();
        } else {
            // Not present in current scope. If outer mutable exists, mutate it; otherwise, shadow with new immutable.
            if (codeGenInstance->hasNearestSymbol(varName) && codeGenInstance->isNearestSymbolMutable(varName)) {
                target = codeGenInstance->getNearestAlloca(varName);
            } else {
                target = declare();
            }
        }
    }

    // Existing mutable variables keep their type; the value is promoted to it
    val = codeGenInstance->promoteTo(val, codeGenInstance->getVariableType(varName));
    auto& builder = codeGenInstance->getBuilder();
    // AIDEV-NOTE: the old value is read only now, because evaluating the new one may have changed the variable
    llvm::Value* old = nullptr;
    if (valueType.isManaged() && !isNew) old = builder.CreateLoad(val->getType(), target, "old");
    auto* store = builder.CreateStore(val, target);
    if (old) memory_runtime::release(builder, old);
    // AIDEV-TODO: the scope should own the cell of a shared variable. Until cells are objects, its value leaks.
    if (valueType.isManaged() && isNew && !in_cell) codeGenInstance->ownVariable(target);
    if (isMutDecl) codeGenInstance->setInitStore(varName, store);
    return val;
}

llvm::Value* PrintStmtAST::codegen() {
    llvm::Function* printfFunc = codeGenInstance->getPrintfDeclaration();
    
    // Generate code for the format expression
    llvm::Value* formatVal = formatExpr->codegen();
    if (!formatVal) return nullptr;
    
    // Check if we have a format string with arguments
    StringLiteralAST* formatString = dynamic_cast<StringLiteralAST*>(formatExpr.get());
    
    if (formatString && !args.empty()) {
        // This is a format string with arguments - parse the format string
        std::string formatStr = formatString->getValue();
        std::vector<llvm::Value*> printfArgs;
        
        // Start with the format string itself
        printfArgs.push_back(formatVal);
        
        // Process each argument
        size_t argIndex = 0;
        std::string processedFormat;
        
        for (size_t i = 0; i < formatStr.length(); i++) {
            if (formatStr[i] == '%' && i + 1 < formatStr.length()) {
                if (formatStr[i + 1] == '%') {
                    // Literal % - just add both characters
                    processedFormat += "%%";
                    i++; // skip next character
                } else if (formatStr[i + 1] == 'f' || 
                          formatStr[i + 1] == 'g' || 
                          formatStr[i + 1] == 'e' || 
                          formatStr[i + 1] == 'd' ||
                          formatStr[i + 1] == 's') {
                    // Simple format specifier
                    if (argIndex < args.size()) {
                        llvm::Value* arg = args[argIndex]->codegen();
                        if (!arg) return nullptr;
                        
                        // Handle type conversions
                        if (formatStr[i + 1] == 'd') {
                            arg = codeGenInstance->toInt(arg);
                            processedFormat += "%lld";
                        } else if (formatStr[i + 1] == 's') {
                            // A ptr is a string here: the type checker rejects function values in print
                            if (!arg->getType()->isPointerTy()) {
                                throw std::runtime_error("%s format specifier requires a string argument");
                            }
                            processedFormat += "%s";
                        } else {
                            // Floating point formats (f, g, e)
                            arg = codeGenInstance->toFloat(arg);
                            processedFormat += '%';
                            processedFormat += formatStr[i + 1];
                        }
                        
                        printfArgs.push_back(arg);
                        argIndex++;
                    } else {
                        throw std::runtime_error("Not enough arguments for format string");
                    }
                    i++; // skip format character
                } else if (formatStr[i + 1] == '.' && i + 2 < formatStr.length() && 
                          std::isdigit(formatStr[i + 2])) {
                    // Handle precision specifiers like %.2f
                    size_t j = i + 2;
                    while (j < formatStr.length() && std::isdigit(formatStr[j])) j++;
                    
                    if (j < formatStr.length() && (formatStr[j] == 'f' || formatStr[j] == 'g' || formatStr[j] == 'e')) {
                        if (argIndex < args.size()) {
                            llvm::Value* arg = args[argIndex]->codegen();
                            if (!arg) return nullptr;
                            
                            // Copy the entire format specifier
                            arg = codeGenInstance->toFloat(arg);
                            processedFormat += formatStr.substr(i, j - i + 1);
                            printfArgs.push_back(arg);
                            argIndex++;
                        } else {
                            throw std::runtime_error("Not enough arguments for format string");
                        }
                        i = j; // skip to after format character
                    } else {
                        processedFormat += formatStr[i];
                    }
                } else {
                    processedFormat += formatStr[i];
                }
            } else {
                processedFormat += formatStr[i];
            }
        }
        
        if (argIndex < args.size()) {
            throw std::runtime_error("Too many arguments for format string");
        }
        
        // Create the processed format string and call printf (no automatic newline)
        llvm::Constant* finalFormatStr = codeGenInstance->getBuilder().CreateGlobalString(processedFormat);
        printfArgs[0] = finalFormatStr; // Replace the original format string
        
        return codeGenInstance->getBuilder().CreateCall(printfFunc, printfArgs, "printfcall");
        
    } else if (formatString) {
        // String literal without arguments - process %% and output with %s (no automatic newline)
        std::string str = formatString->getValue();
        
        // Process %% -> % in string literals
        std::string processedStr;
        for (size_t i = 0; i < str.length(); i++) {
            if (str[i] == '%' && i + 1 < str.length() && str[i + 1] == '%') {
                processedStr += '%';
                i++; // skip next %
            } else {
                processedStr += str[i];
            }
        }
        
        // Create processed string and use %s format
        llvm::Constant* processedStringVal = codeGenInstance->getBuilder().CreateGlobalString(processedStr, "str");
        llvm::Constant* formatStr = codeGenInstance->getBuilder().CreateGlobalString("%s");
        std::vector<llvm::Value*> printfArgs = {formatStr, processedStringVal};
        return codeGenInstance->getBuilder().CreateCall(printfFunc, printfArgs, "printfcall");
    } else {
        // Expression - pick the format from the value type (Float uses high precision)
        auto& builder = codeGenInstance->getBuilder();
        const char* format = "%.15f\n";
        if (formatVal->getType()->isIntegerTy(1)) {
            formatVal = builder.CreateSelect(formatVal, builder.CreateGlobalString("true"),
                                             builder.CreateGlobalString("false"), "boolstr");
            format = "%s\n";
        } else if (formatVal->getType()->isIntegerTy()) {
            format = "%lld\n";
        } else if (formatVal->getType()->isPointerTy()) {
            format = "%s";  // like string literals: no automatic newline
        }
        llvm::Constant* formatStr = builder.CreateGlobalString(format);
        std::vector<llvm::Value*> printfArgs = {formatStr, formatVal};
        return codeGenInstance->getBuilder().CreateCall(printfFunc, printfArgs, "printfcall");
    }
}

// Value of an if branch as a double for the merge PHI. Statement results without a numeric
// meaning (strings, printf's i32) become 0.0.
static llvm::Value* statementValueAsFloat(llvm::Value* v) {
    auto* ty = v->getType();
    if (ty->isDoubleTy() || ty->isIntegerTy(1) || ty->isIntegerTy(64)) return codeGenInstance->toFloat(v);
    return llvm::ConstantFP::get(codeGenInstance->getContext(), llvm::APFloat(0.0));
}

llvm::Value* IfStmtAST::codegen() {
    llvm::Value* condV = condition->codegen();
    if (!condV) return nullptr;
    
    condV = codeGenInstance->toBool(condV);
    
    llvm::Function* function = codeGenInstance->getBuilder().GetInsertBlock()->getParent();
    
    // Create blocks for then, else, and merge
    llvm::BasicBlock* thenBB = llvm::BasicBlock::Create(codeGenInstance->getContext(), "then", function);
    llvm::BasicBlock* elseBB = llvm::BasicBlock::Create(codeGenInstance->getContext(), "else");
    llvm::BasicBlock* mergeBB = llvm::BasicBlock::Create(codeGenInstance->getContext(), "ifcont");
    
    codeGenInstance->getBuilder().CreateCondBr(condV, thenBB, elseBB);
    
    // Emit then block
    codeGenInstance->getBuilder().SetInsertPoint(thenBB);
    llvm::Value* thenV = thenStmt->codegen();
    if (!thenV) return nullptr;
    
    // AIDEV-NOTE: a branch that already returned must not reach mergeBB or its PHI
    thenBB = codeGenInstance->getBuilder().GetInsertBlock();
    const bool thenFallsThrough = !thenBB->getTerminator();
    if (thenFallsThrough) {
        thenV = statementValueAsFloat(thenV);
        codeGenInstance->getBuilder().CreateBr(mergeBB);
    }
    
    // Emit else block
    function->insert(function->end(), elseBB);
    codeGenInstance->getBuilder().SetInsertPoint(elseBB);
    
    llvm::Value* elseV = nullptr;
    if (elseStmt) {
        elseV = elseStmt->codegen();
        if (!elseV) return nullptr;
    } else {
        elseV = llvm::ConstantFP::get(codeGenInstance->getContext(), llvm::APFloat(0.0));
    }
    
    elseBB = codeGenInstance->getBuilder().GetInsertBlock();
    const bool elseFallsThrough = !elseBB->getTerminator();
    if (elseFallsThrough) {
        elseV = statementValueAsFloat(elseV);
        codeGenInstance->getBuilder().CreateBr(mergeBB);
    }
    
    // Emit merge block
    function->insert(function->end(), mergeBB);
    codeGenInstance->getBuilder().SetInsertPoint(mergeBB);
    
    if (!thenFallsThrough && !elseFallsThrough) {
        // Unreachable merge block: a PHI without predecessors is not valid IR text
        return llvm::ConstantFP::get(codeGenInstance->getContext(), llvm::APFloat(0.0));
    }

    llvm::PHINode* pn = codeGenInstance->getBuilder().CreatePHI(
        llvm::Type::getDoubleTy(codeGenInstance->getContext()), 2, "iftmp"
    );
    if (thenFallsThrough) pn->addIncoming(thenV, thenBB);
    if (elseFallsThrough) pn->addIncoming(elseV, elseBB);
    
    return pn;
}

llvm::Value* WhileStmtAST::codegen() {
    llvm::Function* function = codeGenInstance->getBuilder().GetInsertBlock()->getParent();
    
    // Create blocks for loop condition, body, and after loop
    llvm::BasicBlock* condBB = llvm::BasicBlock::Create(codeGenInstance->getContext(), "loopcond", function);
    llvm::BasicBlock* loopBB = llvm::BasicBlock::Create(codeGenInstance->getContext(), "loop");
    llvm::BasicBlock* afterBB = llvm::BasicBlock::Create(codeGenInstance->getContext(), "afterloop");
    
    // Jump to condition block
    codeGenInstance->getBuilder().CreateBr(condBB);
    
    // Emit condition block
    codeGenInstance->getBuilder().SetInsertPoint(condBB);
    llvm::Value* condV = condition->codegen();
    if (!condV) return nullptr;
    
    condV = codeGenInstance->toBool(condV);
    
    codeGenInstance->getBuilder().CreateCondBr(condV, loopBB, afterBB);
    
    // Emit loop body
    function->insert(function->end(), loopBB);
    codeGenInstance->getBuilder().SetInsertPoint(loopBB);
    
    llvm::Value* bodyV = body->codegen();
    if (!bodyV) return nullptr;
    
    // Jump back to condition unless the body already returned
    if (!codeGenInstance->getBuilder().GetInsertBlock()->getTerminator()) {
        codeGenInstance->getBuilder().CreateBr(condBB);
    }
    
    // Emit after loop block
    function->insert(function->end(), afterBB);
    codeGenInstance->getBuilder().SetInsertPoint(afterBB);
    
    // Return a constant value for while loops
    return llvm::ConstantFP::get(codeGenInstance->getContext(), llvm::APFloat(0.0));
}

llvm::Value* BlockAST::codegen() {
    llvm::Value* lastValue = nullptr;
    // Enter lexical scope for block
    codeGenInstance->enterScope();
    for (const auto& stmt : statements) {
        lastValue = stmt->codegen();
        if (!lastValue) return nullptr;
        discardResult(stmt.get(), lastValue);
        // Stop emitting into this block if it was already terminated (e.g. by return)
        if (codeGenInstance->getBuilder().GetInsertBlock()->getTerminator()) {
            break;
        }
    }
    codeGenInstance->exitScope();
    // Return the last statement's value, or 0.0 if no statements
    return lastValue ? lastValue : llvm::ConstantFP::get(codeGenInstance->getContext(), llvm::APFloat(0.0));
}

llvm::Value* ExportStmtAST::codegen() {
    if (declaration) {
        return declaration->codegen();
    }
    return llvm::ConstantFP::get(codeGenInstance->getContext(), llvm::APFloat(0.0));
}

llvm::Value* ProgramAST::codegen() {
    const bool isModule = !modulePath.empty();
    if (isModule) codeGenInstance->enterScope();
    for (const auto& imp : imports) {
        for (const auto& sym : imp->getSymbols()) {
            codeGenInstance->importVariable(imp->getResolvedPath(), sym.name, sym.localName(),
                                            sym.is_mutable, sym.location);
        }
    }

    llvm::Value* lastValue = nullptr;
    for (const auto& stmt : statements) {
        lastValue = stmt->codegen();
        if (!lastValue) return nullptr;
        discardResult(stmt.get(), lastValue);
    }

    if (isModule) {
        for (const auto& stmt : statements) {
            auto* exp = dynamic_cast<ExportStmtAST*>(stmt.get());
            if (!exp) continue;
            for (const auto& sym : exp->getExportedNames()) {
                codeGenInstance->exportVariable(modulePath, sym.name, sym.publicName());
            }
        }
        codeGenInstance->exitModuleScope();
    } else {
        codeGenInstance->releaseProgram();
    }
    return lastValue ? lastValue : llvm::ConstantFP::get(codeGenInstance->getContext(), llvm::APFloat(0.0));
}

void initializeCodeGen(const std::string& moduleName, const std::string& sourceFile) {
    codeGenInstance = std::make_unique<CodeGen>(moduleName, sourceFile);
}

CodeGen& getCodeGen() {
    if (!codeGenInstance) {
        throw std::runtime_error("CodeGen not initialized");
    }
    return *codeGenInstance;
}
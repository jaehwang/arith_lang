#include "type_check.h"
#include "function_ast.h"
#include "array_ast.h"
#include "parse_error.h"
#include "types.h"
#include <stdexcept>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace {
struct SymbolInfo {
    bool is_mutable = false;
    bool is_parameter = false;  // true for function parameters
    std::string importedAs{};   // import list entry that would make it mutable, e.g. "mut x as y"; empty if not imported
    // Where this symbol was first declared/bound (for diagnostics)
    SourceLocation declLoc{};
    Type type;
    bool is_broken = false;     // its declaration has an error, so the type is unknown
    bool is_loop_variable = false;
    bool* in_cell = nullptr;    // flag of the declaration to set if the variable is shared; null if already in a cell

    void share() const { if (in_cell) *in_cell = true; }
};

// Thrown when an expression uses a broken symbol. The error was reported at the declaration, so the
// statement is skipped without another one.
struct BrokenSymbolUse {};

// An empty array literal where no type is known
struct UnknownElementType : ParseError {
    using ParseError::ParseError;
};

// What the return statements of one function return
struct Returns {
    struct Value {
        Type type;
        SourceLocation loc;
    };
    std::vector<Value> values;
    std::optional<SourceLocation> withoutValue;  // the last plain 'return;'
    bool hasBroken = false;                      // a return value has an error
    std::optional<Type> declared;                // from '-> type'
};

class TypeEnv {
public:
    void enterScope() { scopes.emplace_back(); }
    void exitScope() { if (!scopes.empty()) scopes.pop_back(); }

    void enterFunction(const std::optional<Type>& declaredResult) {
        enterScope();
        functionBases.push_back(scopes.size() - 1);
        returnStack.emplace_back();
        returnStack.back().declared = declaredResult;
    }
    Returns exitFunction() {
        Returns result = std::move(returnStack.back());
        returnStack.pop_back();
        functionBases.pop_back();
        exitScope();
        return result;
    }
    // Returns of the innermost function; only valid inside a function
    Returns& returns() { return returnStack.back(); }

    // True if name resolves to a variable outside the function being checked
    bool isOutsideCurrentFunction(const std::string& name) const {
        if (functionBases.empty()) return false;
        for (size_t i = scopes.size(); i-- > functionBases.back();) {
            if (scopes[i].count(name)) return false;
        }
        return true;
    }

    // Returns ptr to symbol if found in any scope (innermost outward)
    SymbolInfo* lookup(const std::string& name) {
        for (int i = static_cast<int>(scopes.size()) - 1; i >= 0; --i) {
            auto it = scopes[i].find(name);
            if (it != scopes[i].end()) return &it->second;
        }
        return nullptr;
    }

    // Returns ptr to symbol if found in current scope
    SymbolInfo* lookupCurrent(const std::string& name) {
        if (scopes.empty()) return nullptr;
        auto it = scopes.back().find(name);
        if (it != scopes.back().end()) return &it->second;
        return nullptr;
    }

    // Declare a symbol whose declaration has an error
    void declareBroken(const std::string& name, bool is_mutable, const SourceLocation& loc) {
        declare(name, is_mutable, loc, TypeKind::Float);
        scopes.back()[name].is_broken = true;
    }

    // Scopes and functions that are open at one moment
    struct Position {
        size_t scopeCount;
        size_t functionCount;
    };
    Position position() const { return {scopes.size(), functionBases.size()}; }

    // AIDEV-NOTE: an exception leaves the scopes and functions it passed through open. Every catch that
    // continues checking must call this first, or names resolve to variables of a function that has ended.
    void returnTo(const Position& p) {
        scopes.resize(p.scopeCount);
        functionBases.resize(p.functionCount);
        returnStack.resize(p.functionCount);
    }

    // Runs check. If it fails, records the error, leaves the scopes check entered and returns false.
    template <typename Check>
    bool guarded(Check check) {
        const Position start = position();
        try {
            check();
            return true;
        } catch (const ParseError& e) {
            errors.add(e);
        } catch (const BrokenSymbolUse&) {
        }
        returnTo(start);
        return false;
    }

    ErrorList errors;

    // Public names of each module checked so far, by module path
    std::map<std::string, std::map<std::string, SymbolInfo>> moduleExports;

    // Declare/overwrite in current scope (shadowing allowed)
    void declare(const std::string& name, bool is_mutable, const SourceLocation& loc,
                 Type type, bool isParam = false) {
        if (scopes.empty()) scopes.emplace_back();
        SymbolInfo info;
        info.is_mutable = is_mutable;
        info.is_parameter = isParam;
        info.declLoc = loc;
        info.type = std::move(type);
        scopes.back()[name] = info;
    }

private:
    std::vector<std::map<std::string, SymbolInfo>> scopes;
    std::vector<size_t> functionBases; // scope index where each enclosing function starts
    std::vector<Returns> returnStack;  // one entry per enclosing function
};

// Result type of + - * and unary minus. Bool operands count as Int.
TypeKind arithmeticType(const Type& l, const Type& r) {
    auto isIntLike = [](const Type& t) { return t.kind == TypeKind::Bool || t.kind == TypeKind::Int; };
    return isIntLike(l) && isIntLike(r) ? TypeKind::Int : TypeKind::Float;
}

// Only widening (bool -> int -> float) is implicit.
bool isAssignable(const Type& to, const Type& from) {
    if (to == from) return true;
    return to.isNumeric() && from.isNumeric() && from.kind < to.kind;
}

std::string mismatchHelp(const Type& expected, const Type& found) {
    std::string msg = "\nhelp: expected " + expected.toString() + ", found " + found.toString();
    if (expected.isNumeric() && found.isNumeric()) msg += "; convert with '" + expected.toString() + "(...)'";
    return msg;
}

void checkMutation(SymbolInfo& target, const Type& rhs, const AssignmentExprAST* assign) {
    if (!isAssignable(target.type, rhs)) {
        std::string msg = "mismatched types";
        if (!target.declLoc.file.empty()) {
            msg += "\nnote: expected due to first assignment: " + target.declLoc.file + ":" +
                   std::to_string(target.declLoc.line) + ":" + std::to_string(target.declLoc.column);
        }
        msg += mismatchHelp(target.type, rhs);
        if (target.type.isNumeric() && rhs.isNumeric()) {
            msg += " or declare '" + assign->getVarName() + "' as " + rhs.toString();
        }
        throw ParseError(msg, assign->getNameLocation());
    }
}

// Declares one name of an import statement in the current (module) scope
void bindImport(const ImportStmtAST& imp, const ImportedSymbol& sym, TypeEnv& env) {
    const auto& exports = env.moduleExports[imp.getResolvedPath()];
    auto it = exports.find(sym.name);
    if (it == exports.end()) {
        std::string msg = "'" + sym.name + "' is not exported by module '" + imp.getModuleName() + "'";
        std::string names;
        for (const auto& entry : exports) names += (names.empty() ? "" : ", ") + entry.first;
        if (!names.empty()) msg += "\nnote: available exports: " + names;
        throw ParseError(msg, sym.location);
    }
    if (sym.is_mutable && !it->second.is_mutable && !it->second.is_broken) {
        throw ParseError("cannot import '" + sym.name + "' as mutable\nhelp: it is not declared with 'mut' in module '" +
                             imp.getModuleName() + "'", sym.location);
    }
    if (env.lookupCurrent(sym.localName())) {
        throw ParseError("name '" + sym.localName() + "' imported multiple times\nhelp: use an alias: '" +
                             sym.name + " as other_name'", sym.location);
    }
    env.declare(sym.localName(), sym.is_mutable, sym.location, it->second.type);
    auto* info = env.lookupCurrent(sym.localName());
    info->importedAs = "mut " + sym.name + (sym.alias.empty() ? "" : " as " + sym.alias);
    info->is_broken = it->second.is_broken;
}

// Records what a module makes public. Runs at the end of the module, so an export list may come
// before the declarations it names.
void collectExports(const ProgramAST& module, TypeEnv& env) {
    auto& exports = env.moduleExports[module.getModulePath()];
    for (const auto& stmt : module.getStatements()) {
        auto* exp = dynamic_cast<ExportStmtAST*>(stmt.get());
        if (!exp) continue;
        for (const auto& sym : exp->getExportedNames()) {
            env.guarded([&] {
                auto* info = env.lookupCurrent(sym.name);
                if (!info) {
                    // Importers of this name need no error of their own
                    exports[sym.publicName()].is_broken = true;
                    throw ParseError("cannot export '" + sym.name + "': it is not declared in this module", sym.location);
                }
                if (info->is_mutable) info->share();
                if (!exports.emplace(sym.publicName(), *info).second) {
                    throw ParseError("name '" + sym.publicName() + "' exported multiple times", sym.location);
                }
            });
        }
    }
}

void rejectString(const Type& type, const char* message, const SourceLocation& loc) {
    if (type.kind == TypeKind::String) throw ParseError(message, loc);
}

void rejectFunction(const Type& type, const char* message, const SourceLocation& loc) {
    if (type.isFunction()) throw ParseError(message, loc);
}

void rejectArray(const Type& type, const char* message, const SourceLocation& loc) {
    if (type.isArray()) throw ParseError(message, loc);
}

// True if every path through node ends in a return. A loop is always assumed to end.
bool alwaysReturns(ASTNode* node) {
    if (dynamic_cast<ReturnStmtAST*>(node)) return true;
    if (auto* ifs = dynamic_cast<IfStmtAST*>(node)) {
        return alwaysReturns(ifs->getThenStmt()) && alwaysReturns(ifs->getElseStmt());
    }
    if (auto* block = dynamic_cast<BlockAST*>(node)) {
        for (const auto& stmt : block->getStatements()) {
            if (alwaysReturns(stmt.get())) return true;
        }
    }
    return false;
}

bool hasAnnotatedParam(const FunctionLiteralAST* fn) {
    for (const auto& p : fn->getParams()) {
        if (p.type) return true;
    }
    return false;
}

// Result type of a function whose body has been checked (rules: specs/types.md, "Result type")
Type resolveResultType(const FunctionLiteralAST* fn, const Returns& returns, bool isRecursive) {
    const auto& declared = fn->getResultType();
    Type result = declared.value_or(TypeKind::Float);
    if (declared) {
        for (const auto& v : returns.values) {
            if (!isAssignable(result, v.type)) {
                throw ParseError("mismatched types in function result" + mismatchHelp(result, v.type), v.loc);
            }
        }
    } else if (!returns.values.empty()) {
        result = returns.values.front().type;
        for (const auto& v : returns.values) {
            if (isAssignable(result, v.type)) continue;
            if (!isAssignable(v.type, result)) {
                std::string msg = "function returns values of different types\nhelp: found " + result.toString() +
                                  " and " + v.type.toString();
                // The recursive call itself was assumed to be a float
                if (isRecursive) msg += "; a recursive function may need '-> type' before its body";
                throw ParseError(msg, v.loc);
            }
            result = v.type;
        }
        if (result.isNumeric() && !hasAnnotatedParam(fn)) result = TypeKind::Float;
        if (!result.isNumeric() && isRecursive) {
            // Calls in the body were checked as if the result were a float
            throw ParseError("recursive function needs a result type\nhelp: add '-> " + result.toString() +
                                 "' before the function body", fn->getFnLocation());
        }
    }

    if (!result.isNumeric()) {
        const std::string message = "function must return a value of type " + result.toString();
        if (returns.withoutValue) throw ParseError(message, *returns.withoutValue);
        if (!fn->isExpressionFunction() && !alwaysReturns(fn->getBody())) {
            throw ParseError(message + " on every path", fn->getFnLocation());
        }
    }
    return result;
}

const Type* asPointer(const std::optional<Type>& type) { return type ? &*type : nullptr; }

void typeCheckNode(ASTNode* node, TypeEnv& env, const std::string& filename);
Type inferFunctionType(FunctionLiteralAST* fnLit, TypeEnv& env, const std::string& filename, bool isRecursive);
Type inferCallType(FunctionCallAST* call, TypeEnv& env, const std::string& filename);
Type inferLiteralType(ArrayLiteralAST* literal, TypeEnv& env, const std::string& filename, const Type* expected);
Type inferIndexType(IndexExprAST* index, TypeEnv& env, const std::string& filename);
Type inferElementAssignmentType(IndexAssignExprAST* assign, TypeEnv& env, const std::string& filename);

// Use inferExprType, which also stores the type in the expression
Type computeExprType(ExprAST* expr, TypeEnv& env, const std::string& filename, const Type* expected);

// Infer expression type and validate subexpressions.
// AIDEV-NOTE: expected is only a hint that array literals take their type from; the caller still checks the result
Type inferExprType(ExprAST* expr, TypeEnv& env, const std::string& filename, const Type* expected = nullptr) {
    if (!expr) return TypeKind::Float;
    Type type = computeExprType(expr, env, filename, expected);
    expr->setType(type);
    return type;
}

Type computeExprType(ExprAST* expr, TypeEnv& env, const std::string& filename, const Type* expected) {

    if (dynamic_cast<NumberExprAST*>(expr)) return TypeKind::Float;
    if (dynamic_cast<IntExprAST*>(expr)) return TypeKind::Int;
    if (dynamic_cast<BoolExprAST*>(expr)) return TypeKind::Bool;

    if (auto cast = dynamic_cast<TypeCastExprAST*>(expr)) {
        TypeKind target = cast->getTarget() == CastTarget::Int   ? TypeKind::Int
                         : cast->getTarget() == CastTarget::Float ? TypeKind::Float
                                                                  : TypeKind::Bool;
        auto t = inferExprType(cast->getOperand(), env, filename);
        if (!t.isNumeric()) {
            throw ParseError("cannot convert " + (t.isFunction() ? "function" : t.toString()) + " to " +
                                 Type(target).toString(), cast->getCastLocation());
        }
        return target;
    }

    if (auto var = dynamic_cast<VariableExprAST*>(expr)) {
        auto* info = env.lookup(var->getName());
        if (!info) {
            throw ParseError("cannot find value '" + var->getName() + "' in this scope", var->getNameLocation());
        }
        if (info->is_broken) throw BrokenSymbolUse{};
        return info->type;
    }

    if (auto str = dynamic_cast<StringLiteralAST*>(expr)) {
        (void)str;
        return TypeKind::String;
    }

    if (auto unary = dynamic_cast<UnaryExprAST*>(expr)) {
        auto t = inferExprType(unary->getOperand(), env, filename);
        if (t.kind == TypeKind::String) {
            throw ParseError("String literal cannot be used in unary operation", unary->getOperatorLocation());
        }
        rejectFunction(t, "function cannot be used in unary operation", unary->getOperatorLocation());
        rejectArray(t, "array cannot be used in unary operation", unary->getOperatorLocation());
        return arithmeticType(t, t);
    }

    if (auto bin = dynamic_cast<BinaryExprAST*>(expr)) {
        auto lt = inferExprType(bin->getLHS(), env, filename);
        auto rt = inferExprType(bin->getRHS(), env, filename);
        if (lt.kind == TypeKind::String) {
            throw ParseError("String literal cannot be used in binary operation (left operand)", bin->getOperatorLocation());
        }
        if (rt.kind == TypeKind::String) {
            throw ParseError("String literal cannot be used in binary operation (right operand)", bin->getOperatorLocation());
        }
        rejectFunction(lt, "function cannot be used in binary operation (left operand)", bin->getOperatorLocation());
        rejectFunction(rt, "function cannot be used in binary operation (right operand)", bin->getOperatorLocation());
        rejectArray(lt, "array cannot be used in binary operation (left operand)", bin->getOperatorLocation());
        rejectArray(rt, "array cannot be used in binary operation (right operand)", bin->getOperatorLocation());
        switch (bin->getOperator()) {
            case '+': case '-': case '*':
                return arithmeticType(lt, rt);
            case '/':
                return TypeKind::Float; // 1 / 2 == 0.5; use int(a / b) for a quotient
            default:
                return TypeKind::Bool;  // comparisons
        }
    }

    if (auto fnLit = dynamic_cast<FunctionLiteralAST*>(expr)) {
        return inferFunctionType(fnLit, env, filename, /*isRecursive=*/false);
    }

    if (auto call = dynamic_cast<FunctionCallAST*>(expr)) {
        return inferCallType(call, env, filename);
    }

    if (auto literal = dynamic_cast<ArrayLiteralAST*>(expr)) return inferLiteralType(literal, env, filename, expected);
    if (auto index = dynamic_cast<IndexExprAST*>(expr)) return inferIndexType(index, env, filename);
    if (auto assign = dynamic_cast<IndexAssignExprAST*>(expr)) return inferElementAssignmentType(assign, env, filename);

    return TypeKind::Float;
}

// Array literals, indexes and builtins (rules: specs/arrays.md)

Type inferLiteralType(ArrayLiteralAST* literal, TypeEnv& env, const std::string& filename, const Type* expected) {
    const auto& elements = literal->getElements();
    const SourceLocation& loc = literal->getLiteralLocation();

    if (expected && expected->isArray()) {
        const Type& element = *expected->element;
        for (size_t i = 0; i < elements.size(); ++i) {
            Type type = inferExprType(elements[i].get(), env, filename, &element);
            if (!isAssignable(element, type)) {
                throw ParseError("mismatched types in array element " + std::to_string(i + 1) +
                                     mismatchHelp(element, type), loc);
            }
        }
        literal->setElementType(element);
        return Type::array(element);
    }

    if (elements.empty()) {
        if (expected) {
            throw ParseError("mismatched types\nhelp: expected " + expected->toString() + ", found an empty array", loc);
        }
        throw UnknownElementType("cannot infer the element type of an empty array"
                                 "\nhelp: declare the type: 'mut name: [int] = [];'", loc);
    }

    Type element = inferExprType(elements.front().get(), env, filename);
    for (size_t i = 1; i < elements.size(); ++i) {
        Type type = inferExprType(elements[i].get(), env, filename);
        if (isAssignable(element, type)) continue;
        if (!isAssignable(type, element)) {
            throw ParseError("array elements have different types\nhelp: found " + element.toString() + " and " +
                                 type.toString(), loc);
        }
        element = type;
    }
    literal->setElementType(element);
    return Type::array(std::move(element));
}

// The error for a use of expr that needs an array
std::string notAnArrayMessage(const std::string& message, ExprAST* expr, const Type& found, TypeEnv& env) {
    std::string msg = message + found.toString();
    auto* var = dynamic_cast<VariableExprAST*>(expr);
    auto* symbol = var ? env.lookup(var->getName()) : nullptr;
    if (symbol && symbol->is_parameter) {
        msg += "\nhelp: annotate the parameter with an array type: '" + var->getName() + ": [float]'";
    }
    return msg;
}

Type inferIndexType(IndexExprAST* index, TypeEnv& env, const std::string& filename) {
    const SourceLocation& loc = index->getIndexLocation();
    Type array = inferExprType(index->getArray(), env, filename);
    if (!array.isArray()) {
        throw ParseError(notAnArrayMessage("cannot index a value of type ", index->getArray(), array, env), loc);
    }
    Type position = inferExprType(index->getIndex(), env, filename);
    if (position.kind != TypeKind::Int) {
        throw ParseError("array index must be an int" + mismatchHelp(TypeKind::Int, position), loc);
    }
    index->setElementType(*array.element);
    return *array.element;
}

// Checks that the array in target can be changed: a mutable variable, or an element of one.
// Call it after the type of target has been inferred.
void checkArrayChange(ExprAST* target, const char* operation, TypeEnv& env, const SourceLocation& loc) {
    while (auto* index = dynamic_cast<IndexExprAST*>(target)) target = index->getArray();
    auto* var = dynamic_cast<VariableExprAST*>(target);
    if (!var) {
        throw ParseError(std::string(operation) + " needs a variable or an element of one"
                         "\nhelp: store the array in a 'mut' variable first", loc);
    }

    const std::string& name = var->getName();
    const SymbolInfo& symbol = *env.lookup(name);
    if (symbol.is_mutable) {
        if (!env.isOutsideCurrentFunction(name)) return;
        throw ParseError("cannot change '" + name + "' from inside a function\nhelp: add 'mut(" + name +
                             ")' after the parameter list to modify it", var->getNameLocation());
    }
    std::string msg;
    if (!symbol.importedAs.empty()) {
        msg = "cannot change read-only import '" + name + "'\nhelp: import it as mutable: '" + symbol.importedAs + "'";
    } else if (symbol.is_loop_variable) {
        msg = "cannot change loop variable '" + name + "'\nhelp: copy it first: 'mut copy = " + name + ";'";
    } else if (symbol.is_parameter) {
        msg = "cannot change immutable parameter '" + name + "'\nhelp: consider declaring the parameter as mutable: 'mut " +
              name + "'";
    } else {
        msg = "cannot change immutable variable '" + name + "'\nhelp: consider making this binding mutable: 'mut " + name + "'";
    }
    throw ParseError(msg, var->getNameLocation());
}

Type inferElementAssignmentType(IndexAssignExprAST* assign, TypeEnv& env, const std::string& filename) {
    Type element = inferIndexType(assign->getTarget(), env, filename);
    checkArrayChange(assign->getTarget(), "an element assignment", env, assign->getNameLocation());
    Type value = inferExprType(assign->getValue(), env, filename, &element);
    if (!isAssignable(element, value)) {
        throw ParseError("mismatched types in element assignment" + mismatchHelp(element, value), assign->getNameLocation());
    }
    return element;
}

// len, push or pop if the callee has that name and no variable hides it
Builtin findBuiltin(ExprAST* callee, TypeEnv& env) {
    auto* var = dynamic_cast<VariableExprAST*>(callee);
    if (!var || env.lookup(var->getName())) return Builtin::None;
    if (var->getName() == "len") return Builtin::Len;
    if (var->getName() == "push") return Builtin::Push;
    if (var->getName() == "pop") return Builtin::Pop;
    return Builtin::None;
}

Type inferBuiltinCallType(FunctionCallAST* call, Builtin builtin, TypeEnv& env, const std::string& filename) {
    const std::string quoted = builtin == Builtin::Len ? "'len'" : builtin == Builtin::Push ? "'push'" : "'pop'";
    const SourceLocation& loc = call->getCallLocation();
    const auto& args = call->getArgs();
    const size_t arity = builtin == Builtin::Push ? 2 : 1;
    if (args.size() != arity) {
        throw ParseError(quoted + " expects " + std::to_string(arity) + " argument(s) but " +
                             std::to_string(args.size()) + " were provided", loc);
    }

    ExprAST* target = args[0].get();
    Type array = inferExprType(target, env, filename);
    if (!array.isArray()) {
        throw ParseError(notAnArrayMessage(quoted + " needs an array, found ", target, array, env), loc);
    }
    const Type& element = *array.element;
    if (builtin != Builtin::Len) checkArrayChange(target, quoted.c_str(), env, loc);
    if (builtin == Builtin::Push) {
        Type value = inferExprType(args[1].get(), env, filename, &element);
        if (!isAssignable(element, value)) {
            throw ParseError("mismatched types in argument 2" + mismatchHelp(element, value), loc);
        }
    }
    call->setBuiltin(builtin, element);
    return builtin == Builtin::Pop ? element : Type(TypeKind::Int);
}

// isRecursive: the body refers to the variable the function is being assigned to
Type inferFunctionType(FunctionLiteralAST* fnLit, TypeEnv& env, const std::string& filename, bool isRecursive) {
    if (isRecursive && hasAnnotatedParam(fnLit) && !fnLit->getResultType()) {
        throw ParseError("recursive function needs a result type"
                         "\nhelp: add '-> type' before the function body", fnLit->getFnLocation());
    }

    // Check for duplicate parameter names
    std::set<std::string> seenNames;
    for (const auto& p : fnLit->getParams()) {
        if (!seenNames.insert(p.name).second) {
            throw ParseError("duplicate parameter name '" + p.name + "'", p.location);
        }
    }

    // Validate captures: each must exist in outer scope and be mutable
    std::vector<std::pair<std::string, SymbolInfo>> captured;
    for (const auto& cap : fnLit->getCaptures()) {
        // seenNames also collects capture names, so mut(c, c) is caught too
        if (!seenNames.insert(cap.name).second) {
            throw ParseError("captured variable '" + cap.name +
                                 "' has the same name as a parameter or another capture",
                             cap.location);
        }
        auto* info = env.lookup(cap.name);
        if (!info) {
            throw ParseError(
                "captured variable '" + cap.name + "' is not declared in the enclosing scope",
                cap.location);
        }
        if (info->is_broken) {
            captured.emplace_back(cap.name, *info);
            continue;
        }
        if (!info->is_mutable && !info->importedAs.empty()) {
            throw ParseError("captured variable '" + cap.name + "' is a read-only import\nhelp: import it as mutable: '" +
                                 info->importedAs + "'", cap.location);
        }
        if (!info->is_mutable) {
            throw ParseError(
                "captured variable '" + cap.name + "' must be declared mutable; consider 'mut " + cap.name + "'",
                cap.location);
        }
        if (env.isOutsideCurrentFunction(cap.name)) {
            throw ParseError(
                "captured variable '" + cap.name + "' must also be captured by the enclosing function"
                "\nhelp: add 'mut(" + cap.name + ")' to the enclosing function",
                cap.location);
        }
        info->share();
        captured.emplace_back(cap.name, *info);
    }

    // Type-check body in function scope with params declared
    env.enterFunction(fnLit->getResultType());
    for (const auto& [name, info] : captured) {
        env.declare(name, /*is_mutable=*/true, info.declLoc, info.type);
        env.lookupCurrent(name)->is_broken = info.is_broken;
    }
    for (size_t i = 0; i < fnLit->getParams().size(); ++i) {
        const auto& p = fnLit->getParams()[i];
        env.declare(p.name, p.is_mutable, p.location, p.type.value_or(TypeKind::Float), /*isParam=*/true);
        env.lookupCurrent(p.name)->in_cell = fnLit->inCellFlag(i);
    }
    auto* bodyExpr = dynamic_cast<ExprAST*>(fnLit->getBody());
    if (bodyExpr && !dynamic_cast<AssignmentExprAST*>(bodyExpr)) {
        Type type = inferExprType(bodyExpr, env, filename, asPointer(fnLit->getResultType()));
        env.returns().values.push_back({std::move(type), fnLit->getFnLocation()});
    } else {
        typeCheckNode(fnLit->getBody(), env, filename);
        if (auto* assign = dynamic_cast<AssignmentExprAST*>(bodyExpr)) {
            // The result is the assigned value, converted to the type of the variable
            auto* target = env.lookup(assign->getVarName());
            if (target->is_broken) throw BrokenSymbolUse{};
            env.returns().values.push_back({target->type, assign->getNameLocation()});
        }
    }
    Returns returns = env.exitFunction();
    if (returns.hasBroken && !fnLit->getResultType()) throw BrokenSymbolUse{};  // result type is unknown

    Type signature = Type::function(fnLit->getSignature().params, resolveResultType(fnLit, returns, isRecursive));
    fnLit->setSignature(signature);
    return signature;
}

Type inferCallType(FunctionCallAST* call, TypeEnv& env, const std::string& filename) {
    const Builtin builtin = findBuiltin(call->getCallee(), env);
    if (builtin != Builtin::None) return inferBuiltinCallType(call, builtin, env, filename);

    Type callee = inferExprType(call->getCallee(), env, filename);
    if (!callee.isFunction()) {
        std::string msg = "cannot call a value of type " + callee.toString();
        auto* var = dynamic_cast<VariableExprAST*>(call->getCallee());
        auto* symbol = var ? env.lookup(var->getName()) : nullptr;
        if (symbol && symbol->is_parameter) {
            Type suggestion = Type::function(std::vector<Type>(call->getArgs().size(), TypeKind::Float), TypeKind::Float);
            msg += "\nhelp: annotate the parameter with a function type: '" + var->getName() + ": " +
                   suggestion.toString() + "'";
        }
        throw ParseError(msg, call->getCallLocation());
    }

    const auto& args = call->getArgs();
    if (args.size() != callee.params.size()) {
        throw ParseError("function expects " + std::to_string(callee.params.size()) + " argument(s) but " +
                             std::to_string(args.size()) + " were provided", call->getCallLocation());
    }
    for (size_t i = 0; i < args.size(); ++i) {
        Type arg = inferExprType(args[i].get(), env, filename, &callee.params[i]);
        if (!isAssignable(callee.params[i], arg)) {
            throw ParseError("mismatched types in argument " + std::to_string(i + 1) +
                                 mismatchHelp(callee.params[i], arg), call->getCallLocation());
        }
    }
    call->setSignature(callee);
    return *callee.result;
}

void checkCondition(const Type& type, const SourceLocation& loc) {
    rejectString(type, "condition cannot be a string", loc);
    rejectFunction(type, "condition cannot be a function", loc);
    rejectArray(type, "condition cannot be an array", loc);
}

void typeCheckExpr(ExprAST* expr, TypeEnv& env, const std::string& filename) {
    (void)inferExprType(expr, env, filename);
}

// Checks one statement of a block or program. After an error, checking continues with the next statement;
// what the failed one declares is marked as broken so that its uses do not cause more errors.
void checkStatement(ASTNode* stmt, TypeEnv& env, const std::string& filename) {
    if (env.guarded([&] { typeCheckNode(stmt, env, filename); })) return;

    if (dynamic_cast<ReturnStmtAST*>(stmt)) {
        env.returns().hasBroken = true;
        return;
    }
    if (auto* exp = dynamic_cast<ExportStmtAST*>(stmt)) stmt = exp->getDeclaration();
    auto* assign = dynamic_cast<AssignmentExprAST*>(stmt);
    if (!assign) return;

    const std::string& name = assign->getVarName();
    const SourceLocation& loc = assign->getNameLocation();
    auto isDeclaration = [&] {
        if (assign->isMutableDeclaration()) return true;
        if (auto* current = env.lookupCurrent(name)) {
            // A recursive function is declared before its body is checked
            return current->declLoc.file == loc.file && current->declLoc.line == loc.line &&
                   current->declLoc.column == loc.column;
        }
        auto* outer = env.lookup(name);
        return !outer || (!outer->is_mutable && !outer->is_parameter);
    };
    if (isDeclaration()) env.declareBroken(name, assign->isMutableDeclaration(), loc);
}

void typeCheckNode(ASTNode* node, TypeEnv& env, const std::string& filename) {
    if (!node) return;

    // Expression-only nodes
    if (auto expr = dynamic_cast<ExprAST*>(node)) {
        // Handle assignments specially
        if (auto assign = dynamic_cast<AssignmentExprAST*>(expr)) {
            const std::string& name = assign->getVarName();
            bool isMutDecl = assign->isMutableDeclaration();

            // Detect self-referential function literal (recursive function):
            // if RHS is a fn literal that references the LHS name in its body,
            // pre-declare name as Function in the current scope so the body can see it.
            // An outer mutable variable is assigned instead, so it takes the normal flow below.
            auto* existing = env.lookup(name);
            if (!isMutDecl && !env.lookupCurrent(name) && !(existing && existing->is_mutable)) {
                if (auto* fnLit = dynamic_cast<FunctionLiteralAST*>(assign->getValue())) {
                    if (functionBodyReferencesVar(fnLit, name)) {
                        env.declare(name, /*is_mutable=*/false, assign->getNameLocation(),
                                    fnLit->getSignature());
                        assign->setVariableType(inferFunctionType(fnLit, env, filename, /*isRecursive=*/true));
                        fnLit->setType(*assign->getVariableType());
                        return;  // declaration already in place; skip normal flow
                    }
                }
            }

            // First infer RHS expression type (validates subexpressions)
            // An array literal takes its type from the annotation or from the variable it is assigned to.
            const bool isBrokenTarget = !isMutDecl && existing && existing->is_broken;
            std::optional<Type> expected = assign->getDeclaredType();
            if (!isMutDecl && existing && existing->is_mutable && !isBrokenTarget) expected = existing->type;
            Type rhsType;
            const TypeEnv::Position start = env.position();
            try {
                rhsType = inferExprType(assign->getValue(), env, filename, asPointer(expected));
            } catch (const UnknownElementType&) {
                env.returnTo(start);
                if (isBrokenTarget) return;  // the declaration would have given the type
                // If the variable cannot be assigned at all, the checks below report that instead
                const bool isReadOnly = !isMutDecl && existing && !existing->is_mutable &&
                                        (existing->is_parameter || env.lookupCurrent(name));
                if (!isReadOnly) throw;
                rhsType = existing->type;
            }
            if (isBrokenTarget) return;  // nothing to check the value against

            if (isMutDecl) {
                if (const auto& declared = assign->getDeclaredType()) {
                    if (!isAssignable(*declared, rhsType)) {
                        throw ParseError("mismatched types" + mismatchHelp(*declared, rhsType), assign->getNameLocation());
                    }
                    rhsType = *declared;
                }
                // Explicit mutable declaration always declares in current scope
                env.declare(name, /*is_mutable=*/true, assign->getNameLocation(),
                            rhsType);
                env.lookupCurrent(name)->in_cell = assign->inCellFlag();
            } else {
                // No 'mut' keyword: check existing bindings
                if (auto* cur = env.lookupCurrent(name)) {
                    if (cur->is_mutable) {
                        // Mutation allowed, but type must match
                        checkMutation(*cur, rhsType, assign);
                    } else {
                        // Reassignment to an immutable variable in the same scope
                        if (!cur->importedAs.empty()) {
                            throw ParseError("cannot assign to read-only import '" + name +
                                                 "'\nhelp: import it as mutable: '" + cur->importedAs + "'",
                                             assign->getNameLocation());
                        }
                        const auto& firstLoc = cur->declLoc;
                        std::string msg = "Cannot reassign to immutable variable '" + name + "'";
                        if (!firstLoc.file.empty()) {
                            msg += std::string("\n") +
                                   "note: first assignment here: " + firstLoc.file + ":" +
                                   std::to_string(firstLoc.line) + ":" + std::to_string(firstLoc.column);
                        }
                        msg += std::string("\n") + "help: consider making this binding mutable: 'mut " + name + "'";
                        throw ParseError(msg, assign->getNameLocation());
                    }
                } else {
                    // Not in current scope — check nearest outer binding
                    if (auto* nearest = env.lookup(name)) {
                        if (nearest->is_mutable) {
                            if (env.isOutsideCurrentFunction(name)) {
                                throw ParseError(
                                    "cannot assign to '" + name + "' from inside a function"
                                    "\nhelp: add 'mut(" + name + ")' after the parameter list to modify it, or use 'mut " +
                                    name + " = ...' for a new local variable",
                                    assign->getNameLocation());
                            }
                            // Cross-scope mutation allowed — enforce type consistency
                            checkMutation(*nearest, rhsType, assign);
                        } else if (nearest->is_parameter) {
                            // Reassigning an immutable parameter is an error
                            const auto& firstLoc = nearest->declLoc;
                            std::string msg = "Cannot reassign to immutable parameter '" + name + "'";
                            if (!firstLoc.file.empty()) {
                                msg += std::string("\n") +
                                       "note: parameter declared here: " + firstLoc.file + ":" +
                                       std::to_string(firstLoc.line) + ":" + std::to_string(firstLoc.column);
                            }
                            msg += std::string("\n") + "help: consider declaring the parameter as mutable: 'mut " + name + "'";
                            throw ParseError(msg, assign->getNameLocation());
                        } else {
                            // Shadow with new immutable declaration in current scope
                            env.declare(name, /*is_mutable=*/false, assign->getNameLocation(),
                                        rhsType);
                        }
                    } else {
                        // New immutable declaration in current scope
                        env.declare(name, /*is_mutable=*/false, assign->getNameLocation(),
                                    rhsType);
                    }
                }
            }
            assign->setVariableType(env.lookup(name)->type);
            return;
        }

        // All other expressions
        typeCheckExpr(expr, env, filename);
        return;
    }

    // Print statement
    if (auto print = dynamic_cast<PrintStmtAST*>(node)) {
        auto check = [&](ExprAST* value) {
            const Type type = inferExprType(value, env, filename);
            rejectFunction(type, "cannot print a function\nhelp: call it to print its result", print->getPrintLocation());
            rejectArray(type, "cannot print an array\nhelp: print its elements: 'for (x in a) { print x; }'",
                        print->getPrintLocation());
        };
        check(print->getFormatExpr());
        for (const auto& arg : print->getArgs()) check(arg.get());
        return;
    }

    // If statement (blocks handle scoping)
    if (auto ifs = dynamic_cast<IfStmtAST*>(node)) {
        env.guarded([&] {
            checkCondition(inferExprType(ifs->getCondition(), env, filename), ifs->getIfLocation());
        });
        // then
        env.enterScope();
        typeCheckNode(ifs->getThenStmt(), env, filename);
        env.exitScope();
        // else
        env.enterScope();
        typeCheckNode(ifs->getElseStmt(), env, filename);
        env.exitScope();
        return;
    }

    // While statement
    if (auto wh = dynamic_cast<WhileStmtAST*>(node)) {
        env.guarded([&] {
            checkCondition(inferExprType(wh->getCondition(), env, filename), wh->getWhileLocation());
        });
        env.enterScope();
        typeCheckNode(wh->getBody(), env, filename);
        env.exitScope();
        return;
    }

    // For statement: the variable has a scope of its own around the block
    if (auto loop = dynamic_cast<ForStmtAST*>(node)) {
        const bool isValid = env.guarded([&] {
            Type array = inferExprType(loop->getIterable(), env, filename);
            if (!array.isArray()) {
                throw ParseError(notAnArrayMessage("'for' needs an array, found ", loop->getIterable(), array, env),
                                 loop->getForLocation());
            }
            loop->setElementType(*array.element);
        });
        env.enterScope();
        if (isValid) {
            env.declare(loop->getVarName(), /*is_mutable=*/false, loop->getVarLocation(), loop->getElementType());
            env.lookupCurrent(loop->getVarName())->is_loop_variable = true;
        } else {
            env.declareBroken(loop->getVarName(), /*is_mutable=*/false, loop->getVarLocation());
        }
        typeCheckNode(loop->getBody(), env, filename);
        env.exitScope();
        return;
    }

    // Return statement: validate the return expression if present
    if (auto ret = dynamic_cast<ReturnStmtAST*>(node)) {
        if (ret->hasValue()) {
            const std::optional<Type> declared = env.returns().declared;  // a nested function moves the original
            Type type = inferExprType(ret->getValue(), env, filename, asPointer(declared));
            env.returns().values.push_back({std::move(type), ret->getReturnLocation()});
        } else {
            env.returns().withoutValue = ret->getReturnLocation();
        }
        return;
    }

    // Block: own scope
    if (auto block = dynamic_cast<BlockAST*>(node)) {
        env.enterScope();
        for (const auto& stmt : block->getStatements()) {
            checkStatement(stmt.get(), env, filename);
        }
        env.exitScope();
        return;
    }

    // Export: the declaration belongs to the module scope; collectExports makes it public
    if (auto exp = dynamic_cast<ExportStmtAST*>(node)) {
        if (exp->getDeclaration()) typeCheckNode(exp->getDeclaration(), env, filename);
        return;
    }

    // Program: global scope. Each module is a program of its own and sees only what it imports.
    if (auto program = dynamic_cast<ProgramAST*>(node)) {
        env.enterScope();
        for (const auto& imp : program->getImports()) {
            for (const auto& sym : imp->getSymbols()) {
                const bool bound = env.guarded([&] { bindImport(*imp, sym, env); });
                if (!bound && !env.lookupCurrent(sym.localName())) {
                    env.declareBroken(sym.localName(), sym.is_mutable, sym.location);
                }
            }
        }
        for (const auto& stmt : program->getStatements()) {
            checkStatement(stmt.get(), env, filename);
        }
        if (!program->getModulePath().empty()) collectExports(*program, env);
        env.exitScope();
        return;
    }
}
} // namespace


void typeCheck(ASTNode* node, const std::string& filename) {
    TypeEnv env;
    env.guarded([&] { typeCheckNode(node, env, filename); });
    env.errors.throwIfAny();
}

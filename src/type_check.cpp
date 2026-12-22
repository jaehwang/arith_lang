#include "type_check.h"
#include "function_ast.h"
#include "parser.h" // for ParseError and SourceLocation
#include "types.h"
#include <stdexcept>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {
// AIDEV-TODO: parameters and results are always Float until phase 4 of plans/function-types.md
Type signatureOf(const FunctionLiteralAST* fn) {
    return Type::function(std::vector<Type>(fn->getParams().size(), TypeKind::Float), TypeKind::Float);
}

struct SymbolInfo {
    bool is_mutable = false;
    bool is_parameter = false;  // true for function parameters
    // Where this symbol was first declared/bound (for diagnostics)
    SourceLocation declLoc{};
    Type type;
};

class TypeEnv {
public:
    void enterScope() { scopes.emplace_back(); }
    void exitScope() { if (!scopes.empty()) scopes.pop_back(); }

    void enterFunction() { enterScope(); functionBases.push_back(scopes.size() - 1); }
    void exitFunction() { functionBases.pop_back(); exitScope(); }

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
};

const char* toTypeName(TypeKind t) {
    if (t == TypeKind::Bool) return "bool";
    if (t == TypeKind::Int) return "int";
    if (t == TypeKind::Float) return "float";
    if (t == TypeKind::String) return "string";
    return "function";
}

// Result type of + - * and unary minus. Bool operands count as Int; function values
// are encoded as doubles, so they behave as Float.
TypeKind arithmeticType(const Type& l, const Type& r) {
    auto isIntLike = [](const Type& t) { return t.kind == TypeKind::Bool || t.kind == TypeKind::Int; };
    return isIntLike(l) && isIntLike(r) ? TypeKind::Int : TypeKind::Float;
}

// A mutable binding keeps its type. Only widening (bool -> int -> float) is implicit.
// Signatures are not compared yet.
bool isAssignable(const Type& to, const Type& from) {
    if (to.kind == from.kind) return true;
    return to.isNumeric() && from.isNumeric() && from.kind < to.kind;
}

void checkMutation(SymbolInfo& target, const Type& rhs, const AssignmentExprAST* assign) {
    if (!isAssignable(target.type, rhs)) {
        std::string msg = "mismatched types";
        if (!target.declLoc.file.empty()) {
            msg += "\nnote: expected due to first assignment: " + target.declLoc.file + ":" +
                   std::to_string(target.declLoc.line) + ":" + std::to_string(target.declLoc.column);
        }
        msg += std::string("\nhelp: expected ") + toTypeName(target.type.kind) + ", found " + toTypeName(rhs.kind);
        if (target.type.isNumeric() && rhs.isNumeric()) {
            msg += std::string("; convert with '") + toTypeName(target.type.kind) + "(...)' or declare '" +
                   assign->getVarName() + "' as " + toTypeName(rhs.kind);
        }
        throw ParseError(msg, assign->getNameLocation());
    }
    if (rhs.isFunction()) target.type = rhs;  // the new function may take other parameters
}

void rejectString(const Type& type, const char* message, const SourceLocation& loc) {
    if (type.kind == TypeKind::String) throw ParseError(message, loc);
}

void typeCheckNode(ASTNode* node, TypeEnv& env, const std::string& filename);

// Infer expression type and validate subexpressions
Type inferExprType(ExprAST* expr, TypeEnv& env, const std::string& filename) {
    if (!expr) return TypeKind::Float;

    if (dynamic_cast<NumberExprAST*>(expr)) return TypeKind::Float;
    if (dynamic_cast<IntExprAST*>(expr)) return TypeKind::Int;
    if (dynamic_cast<BoolExprAST*>(expr)) return TypeKind::Bool;

    if (auto cast = dynamic_cast<TypeCastExprAST*>(expr)) {
        TypeKind target = cast->getTarget() == CastTarget::Int   ? TypeKind::Int
                         : cast->getTarget() == CastTarget::Float ? TypeKind::Float
                                                                  : TypeKind::Bool;
        auto t = inferExprType(cast->getOperand(), env, filename);
        if (!t.isNumeric()) {
            throw ParseError(std::string("cannot convert ") + toTypeName(t.kind) + " to " + toTypeName(target),
                             cast->getCastLocation());
        }
        return target;
    }

    if (auto var = dynamic_cast<VariableExprAST*>(expr)) {
        auto* info = env.lookup(var->getName());
        if (!info) {
            throw ParseError("cannot find value '" + var->getName() + "' in this scope", var->getNameLocation());
        }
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
        // AIDEV-TODO: remove in phase 4 of plans/function-types.md, when annotations take effect
        const char* unsupported = "type annotations are not supported yet";
        for (const auto& p : fnLit->getParams()) {
            if (p.type) throw ParseError(unsupported, p.location);
        }
        if (fnLit->getResultType()) throw ParseError(unsupported, fnLit->getFnLocation());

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
            captured.emplace_back(cap.name, *info);
        }

        // Type-check body in function scope with params declared
        env.enterFunction();
        for (const auto& [name, info] : captured) {
            env.declare(name, /*is_mutable=*/true, info.declLoc, info.type);
        }
        for (const auto& p : fnLit->getParams()) {
            env.declare(p.name, p.is_mutable, p.location, TypeKind::Float, /*isParam=*/true);
        }
        auto* bodyExpr = dynamic_cast<ExprAST*>(fnLit->getBody());
        if (bodyExpr && !dynamic_cast<AssignmentExprAST*>(bodyExpr)) {
            rejectString(inferExprType(bodyExpr, env, filename), "function cannot return a string",
                         fnLit->getFnLocation());
        } else {
            typeCheckNode(fnLit->getBody(), env, filename);
        }
        env.exitFunction();

        return signatureOf(fnLit);
    }

    if (auto call = dynamic_cast<FunctionCallAST*>(expr)) {
        // Infer callee type and check arity if known
        Type calleeType = inferExprType(call->getCallee(), env, filename);
        // Float is allowed: function values received as parameters or results are typed float
        if (!calleeType.isFunction() && calleeType.kind != TypeKind::Float) {
            throw ParseError(std::string("cannot call a value of type ") + toTypeName(calleeType.kind),
                             call->getCallLocation());
        }
        if (calleeType.isFunction()) {
            int expected = static_cast<int>(calleeType.params.size());
            int actual = static_cast<int>(call->getArgs().size());
            if (actual != expected) {
                throw ParseError(
                    "function expects " + std::to_string(expected) +
                    " argument(s) but " + std::to_string(actual) + " were provided",
                    call->getCallLocation());
            }
        }
        // Type-check arguments
        for (const auto& arg : call->getArgs()) {
            rejectString(inferExprType(arg.get(), env, filename), "string cannot be passed to a function",
                         call->getCallLocation());
        }
        return calleeType.isFunction() ? *calleeType.result : Type(TypeKind::Float);
    }

    return TypeKind::Float;
}

void typeCheckExpr(ExprAST* expr, TypeEnv& env, const std::string& filename) {
    (void)inferExprType(expr, env, filename);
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
            if (!isMutDecl && !env.lookupCurrent(name)) {
                if (auto* fnLit = dynamic_cast<FunctionLiteralAST*>(assign->getValue())) {
                    if (functionBodyReferencesVar(fnLit, name)) {
                        env.declare(name, /*is_mutable=*/false, assign->getNameLocation(),
                                    signatureOf(fnLit));
                        inferExprType(assign->getValue(), env, filename);
                        return;  // declaration already in place; skip normal flow
                    }
                }
            }

            // First infer RHS expression type (validates subexpressions)
            Type rhsType = inferExprType(assign->getValue(), env, filename);

            if (isMutDecl) {
                // Explicit mutable declaration always declares in current scope
                env.declare(name, /*is_mutable=*/true, assign->getNameLocation(),
                            rhsType);
            } else {
                // No 'mut' keyword: check existing bindings
                if (auto* cur = env.lookupCurrent(name)) {
                    if (cur->is_mutable) {
                        // Mutation allowed, but type must match
                        checkMutation(*cur, rhsType, assign);
                    } else {
                        // Reassignment to an immutable variable in the same scope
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
            return;
        }

        // All other expressions
        typeCheckExpr(expr, env, filename);
        return;
    }

    // Print statement
    if (auto print = dynamic_cast<PrintStmtAST*>(node)) {
        typeCheckExpr(print->getFormatExpr(), env, filename);
        for (const auto& arg : print->getArgs()) {
            typeCheckExpr(arg.get(), env, filename);
        }
        return;
    }

    // If statement (blocks handle scoping)
    if (auto ifs = dynamic_cast<IfStmtAST*>(node)) {
        rejectString(inferExprType(ifs->getCondition(), env, filename), "condition cannot be a string",
                     ifs->getIfLocation());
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
        rejectString(inferExprType(wh->getCondition(), env, filename), "condition cannot be a string",
                     wh->getWhileLocation());
        env.enterScope();
        typeCheckNode(wh->getBody(), env, filename);
        env.exitScope();
        return;
    }

    // Return statement: validate the return expression if present
    if (auto ret = dynamic_cast<ReturnStmtAST*>(node)) {
        if (ret->hasValue()) {
            rejectString(inferExprType(ret->getValue(), env, filename), "function cannot return a string",
                         ret->getReturnLocation());
        }
        return;
    }

    // Block: own scope
    if (auto block = dynamic_cast<BlockAST*>(node)) {
        env.enterScope();
        for (const auto& stmt : block->getStatements()) {
            typeCheckNode(stmt.get(), env, filename);
        }
        env.exitScope();
        return;
    }

    // Program: global scope
    // Program: global scope
    if (auto program = dynamic_cast<ProgramAST*>(node)) {
        env.enterScope();
        for (const auto& exp : program->getExports()) {
            if (exp->getDeclaration()) {
                typeCheckNode(exp->getDeclaration(), env, filename);
            }
        }
        for (const auto& stmt : program->getStatements()) {
            typeCheckNode(stmt.get(), env, filename);
        }
        env.exitScope();
        return;
    }
}
} // namespace


void typeCheck(ASTNode* node, const std::string& filename) {
    TypeEnv env;
    typeCheckNode(node, env, filename);
}

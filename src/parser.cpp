#include "parser.h"
#include "function_ast.h"
#include "array_ast.h"
#include <stdexcept>
#include <utility>

Parser::Parser(Lexer& lexer) : lexer(lexer), currentToken(TOK_EOF), previousToken(TOK_EOF) {
    // Comparison operators (lowest precedence)
    binOpPrecedence[TOK_EQ] = 5;
    binOpPrecedence[TOK_NEQ] = 5;
    binOpPrecedence[TOK_LT] = 5;
    binOpPrecedence[TOK_LTE] = 5;
    binOpPrecedence[TOK_GT] = 5;
    binOpPrecedence[TOK_GTE] = 5;
    
    // Arithmetic operators
    binOpPrecedence['+'] = 10;
    binOpPrecedence['-'] = 10;
    binOpPrecedence['*'] = 40;
    binOpPrecedence['/'] = 40;
    
    getNextToken();
}

void Parser::getNextToken() {
    previousToken = currentToken;
    ++tokensRead;
    try {
        currentToken = lexer.getNextToken();
    } catch (const ParseError& e) {
        // Reported by errorAt() once the parser reaches this token
        lexerError = e;
        currentToken = Token(TOK_ERROR, "", 0.0, SourceRange{e.loc, e.loc});
    }
}

void Parser::report(const ParseError& e) {
    // At the end of the file, one missing token makes every enclosing construct incomplete
    if (currentToken.type == TOK_EOF) {
        if (reportedAtEof) return;
        reportedAtEof = true;
    }
    // Every 'm.x' would fail again after an unsupported 'import * as m'
    if (currentToken.type == TOK_ERROR && namespaceAliases.count(previousToken.value) &&
        std::string(e.what()) == "Unknown character: .") return;
    if (lastErrorLoc && lastErrorLoc->line == e.loc.line && lastErrorLoc->column == e.loc.column) return;
    lastErrorLoc = e.loc;
    errors.add(e);
}

// Keywords that can only appear at the start of a statement
bool Parser::isStatementKeyword() const {
    switch (currentToken.type) {
        case TOK_PRINT: case TOK_IF: case TOK_WHILE: case TOK_FOR: case TOK_RETURN: case TOK_IMPORT: case TOK_EXPORT:
            return true;
        case TOK_MUT:  // also used in parameter lists and capture clauses
            return currentToken.range.start.line > previousToken.range.end.line;
        default:
            return false;
    }
}

// Skips the rest of a broken statement: up to and including its ';', or up to a token that must
// belong to something else (the '}' of the enclosing block, or a new statement).
// AIDEV-NOTE: always consumes a token if the statement has not consumed any, or parsing would never end
void Parser::synchronize(size_t statementStart) {
    int depth = 0;  // braces opened while skipping
    const bool inNameList = std::exchange(parsingNameList, false);  // its '}' is part of the statement
    while (currentToken.type != TOK_EOF) {
        const bool progressed = tokensRead != statementStart;
        if (progressed && depth == 0 &&
            ((currentToken.type == TOK_RBRACE && !inNameList) || isStatementKeyword())) return;

        const TokenType skipped = currentToken.type;
        getNextToken();
        if (skipped == TOK_ERROR && depth == 0 && currentToken.type == TOK_IDENTIFIER &&
            currentToken.range.start.line > previousToken.range.end.line) return;  // an unterminated string took the ';'
        if (skipped == TOK_LBRACE) {
            ++depth;
        } else if (skipped == TOK_RBRACE && !(inNameList && depth == 0)) {
            if (depth == 0) return;  // a stray '}' at the top level
            // After a skipped body, only these continue the statement
            if (--depth == 0 && currentToken.type != TOK_SEMICOLON && currentToken.type != TOK_ELSE &&
                currentToken.type != TOK_COMMA && currentToken.type != TOK_RPAREN && currentToken.type != TOK_FROM &&
                currentToken.type != TOK_RBRACKET && currentToken.type != TOK_LBRACE) return;
        } else if (skipped == TOK_SEMICOLON && depth == 0) {
            return;
        }
    }
}

// After an error, a '}' or 'else' that belongs to nothing is a leftover of the broken statement
bool Parser::skipLeftover() {
    if (errors.empty()) return false;
    if (currentToken.type == TOK_RBRACE) {
        getNextToken();
        if (currentToken.type == TOK_SEMICOLON) getNextToken();
        return true;
    }
    if (currentToken.type == TOK_ELSE) {
        getNextToken();
        if (currentToken.type == TOK_LBRACE) parseRecovering([this] { parseBlock(); });
        return true;
    }
    return false;
}

// Runs parse for one statement. Reports its error, if any, and moves on to the next statement.
template <typename ParseFn>
void Parser::parseRecovering(ParseFn parse) {
    const size_t start = tokensRead;
    try {
        parse();
    } catch (const ParseError& e) {
        report(e);
        synchronize(start);
    }
}

// A missing ';' is reported without skipping when the next statement clearly starts here
void Parser::expectSemicolon(const std::string& message) {
    if (currentToken.type == TOK_SEMICOLON) {
        getNextToken();
        return;
    }
    // Point to where ';' should be: end of the previous token
    const SourceLocation& loc = previousToken.range.end;
    const bool onNewLine = currentToken.range.start.line > loc.line;
    if (isStatementKeyword() || currentToken.type == TOK_RBRACE || currentToken.type == TOK_EOF ||
        (onNewLine && currentToken.type == TOK_IDENTIFIER)) {
        report(ParseError(message, loc));
        return;
    }
    errorAt(message, loc);
}

int Parser::getTokenPrecedence() {
    auto it = binOpPrecedence.find(currentToken.type);
    if (it == binOpPrecedence.end()) return -1;
    
    int tokPrec = it->second;
    if (tokPrec <= 0) return -1;
    return tokPrec;
}

std::unique_ptr<ExprAST> Parser::parseNumberExpr() {
    SourceLocation loc = currentToken.range.start;
    std::unique_ptr<ExprAST> result;
    if (currentToken.type == TOK_INT) {
        result = std::make_unique<IntExprAST>(currentToken.intValue, loc);
    } else {
        result = std::make_unique<NumberExprAST>(currentToken.numValue, loc);
    }
    getNextToken();
    return result;
}

std::unique_ptr<ExprAST> Parser::parseBoolExpr() {
    auto result = std::make_unique<BoolExprAST>(currentToken.type == TOK_TRUE, currentToken.range.start);
    getNextToken();
    return result;
}

std::unique_ptr<ExprAST> Parser::parseParenExpr() {
    getNextToken(); // consume '('
    auto v = parseExpression();
    if (!v) return nullptr;
    
    if (currentToken.type != TOK_RPAREN)
        errorHere("Expected ')'");
    
    getNextToken(); // consume ')'
    return v;
}

std::unique_ptr<ExprAST> Parser::parseIdentifierExpr() {
    std::string idName = currentToken.value;
    SourceLocation idLoc = currentToken.range.start;
    getNextToken();
    // AIDEV-NOTE: int/float/bool are not reserved words; they are casts only when directly called.
    if (currentToken.type == TOK_LPAREN) {
        if (idName == "int") return parseTypeCast(CastTarget::Int, idLoc);
        if (idName == "float") return parseTypeCast(CastTarget::Float, idLoc);
        if (idName == "bool") return parseTypeCast(CastTarget::Bool, idLoc);
    }
    return std::make_unique<VariableExprAST>(idName, idLoc);
}

std::unique_ptr<ExprAST> Parser::parseTypeCast(CastTarget target, const SourceLocation& loc) {
    getNextToken(); // consume '('
    auto operand = parseExpression();
    if (!operand) return nullptr;
    if (currentToken.type != TOK_RPAREN)
        errorHere("Expected ')' after type cast operand");
    getNextToken(); // consume ')'
    return std::make_unique<TypeCastExprAST>(target, std::move(operand), loc);
}

std::unique_ptr<ExprAST> Parser::parseStringLiteral() {
    std::string strValue = currentToken.value;
    getNextToken();
    return std::make_unique<StringLiteralAST>(strValue, currentToken.range.start);
}

std::unique_ptr<ExprAST> Parser::parsePostfixExpr() {
    auto expr = parsePrimary();
    if (!expr) return nullptr;

    while (currentToken.type == TOK_LPAREN || currentToken.type == TOK_LBRACKET) {
        expr = currentToken.type == TOK_LPAREN ? parseFunctionCall(std::move(expr)) : parseIndex(std::move(expr));
        if (!expr) return nullptr;
    }

    return expr;
}

std::unique_ptr<ExprAST> Parser::parseFunctionCall(std::unique_ptr<ExprAST> callee) {
    SourceLocation callLoc = currentToken.range.start; // location of '('
    getNextToken(); // consume '('

    std::vector<std::unique_ptr<ExprAST>> args;
    if (currentToken.type != TOK_RPAREN) {
        auto arg = parseExpression();
        if (!arg) return nullptr;
        args.push_back(std::move(arg));

        while (currentToken.type == TOK_COMMA) {
            getNextToken(); // consume ','
            auto arg = parseExpression();
            if (!arg) return nullptr;
            args.push_back(std::move(arg));
        }
    }

    if (currentToken.type != TOK_RPAREN)
        errorHere("Expected ')' after function call arguments");
    getNextToken(); // consume ')'

    return std::make_unique<FunctionCallAST>(std::move(callee), std::move(args), callLoc);
}

std::unique_ptr<ExprAST> Parser::parseIndex(std::unique_ptr<ExprAST> array) {
    SourceLocation loc = currentToken.range.start;
    getNextToken(); // consume '['
    auto index = parseExpression();
    if (!index) return nullptr;
    if (currentToken.type != TOK_RBRACKET)
        errorHere("Expected ']' after index");
    getNextToken(); // consume ']'
    return std::make_unique<IndexExprAST>(std::move(array), std::move(index), loc);
}

std::unique_ptr<ExprAST> Parser::parseArrayLiteral() {
    SourceLocation loc = currentToken.range.start;
    getNextToken(); // consume '['

    std::vector<std::unique_ptr<ExprAST>> elements;
    while (currentToken.type != TOK_RBRACKET) {
        auto element = parseExpression();
        if (!element) return nullptr;
        elements.push_back(std::move(element));

        if (currentToken.type == TOK_COMMA) {
            getNextToken(); // consume ','
            if (currentToken.type == TOK_RBRACKET)
                errorHere("Trailing comma in array literal");
        } else if (currentToken.type != TOK_RBRACKET) {
            errorHere("Expected ',' or ']' in array literal");
        }
    }
    getNextToken(); // consume ']'
    return std::make_unique<ArrayLiteralAST>(std::move(elements), loc);
}

std::unique_ptr<ExprAST> Parser::parseUnaryExpr() {
    if (currentToken.type == TOK_MINUS) {
        char op = '-';
        SourceLocation opLoc = currentToken.range.start;
        getNextToken(); // consume the unary operator
        auto operand = parsePostfixExpr();
        if (!operand) return nullptr;
        return std::make_unique<UnaryExprAST>(op, std::move(operand), opLoc);
    }

    return parsePostfixExpr();
}

// type ::= "int" | "float" | "bool" | "string" | "fn" "(" types? ")" "->" type | "[" type "]"
Type Parser::parseType() {
    if (currentToken.type == TOK_IDENTIFIER) {
        const std::string name = currentToken.value;
        Type type;
        if (name == "int") type = TypeKind::Int;
        else if (name == "float") type = TypeKind::Float;
        else if (name == "bool") type = TypeKind::Bool;
        else if (name == "string") type = TypeKind::String;
        else errorHere("unknown type '" + name + "'\nhelp: use int, float, bool, string, fn(...) -> ... or [...]");
        getNextToken(); // consume type name
        return type;
    }

    if (currentToken.type == TOK_LBRACKET) {
        getNextToken(); // consume '['
        Type element = parseType();
        if (currentToken.type != TOK_RBRACKET)
            errorHere("Expected ']' after element type");
        getNextToken(); // consume ']'
        return Type::array(std::move(element));
    }

    if (currentToken.type != TOK_FN)
        errorHere("Expected a type");
    getNextToken(); // consume 'fn'
    if (currentToken.type != TOK_LPAREN)
        errorHere("Expected '(' after 'fn' in function type");
    getNextToken(); // consume '('

    std::vector<Type> params;
    if (currentToken.type != TOK_RPAREN) {
        params.push_back(parseType());
        while (currentToken.type == TOK_COMMA) {
            getNextToken(); // consume ','
            params.push_back(parseType());
        }
    }
    if (currentToken.type != TOK_RPAREN)
        errorHere("Expected ')' after parameter types");
    getNextToken(); // consume ')'

    if (currentToken.type != TOK_RETURN_TYPE)
        errorHere("Expected '->' and a result type in function type");
    getNextToken(); // consume '->'
    return Type::function(std::move(params), parseType());
}

std::unique_ptr<ExprAST> Parser::parseFunctionLiteral() {
    SourceLocation fnLoc = currentToken.range.start;
    getNextToken(); // consume 'fn'

    if (currentToken.type != TOK_LPAREN)
        errorHere("Expected '(' after 'fn'");
    getNextToken(); // consume '('

    // Parse a single parameter: [mut] identifier [: type]
    auto parseOneParam = [&]() -> FunctionParameter {
        bool is_mutable = false;
        if (currentToken.type == TOK_MUT) {
            is_mutable = true;
            getNextToken(); // consume 'mut'
        }
        if (currentToken.type != TOK_IDENTIFIER)
            errorHere("Expected parameter name in function parameter list");
        FunctionParameter p{currentToken.value, is_mutable, currentToken.range.start};
        getNextToken(); // consume identifier
        if (currentToken.type == TOK_COLON) {
            getNextToken(); // consume ':'
            p.type = parseType();
        }
        return p;
    };

    std::vector<FunctionParameter> params;
    if (currentToken.type != TOK_RPAREN) {
        params.push_back(parseOneParam());

        while (currentToken.type == TOK_COMMA) {
            getNextToken(); // consume ','

            if (currentToken.type == TOK_RPAREN)
                errorHere("Trailing comma in parameter list");

            params.push_back(parseOneParam());
        }
    }

    if (currentToken.type != TOK_RPAREN)
        errorHere("Expected ')' after function parameters");
    getNextToken(); // consume ')'

    // Parse optional capture clause: mut(var1, var2, ...)
    std::vector<CapturedVariable> captures;
    if (currentToken.type == TOK_MUT)
        captures = parseCaptureClause();

    std::optional<Type> resultType;
    if (currentToken.type == TOK_RETURN_TYPE) {
        getNextToken(); // consume '->'
        resultType = parseType();
    }

    if (currentToken.type == TOK_ARROW) {
        getNextToken(); // consume '=>'

        auto bodyExpr = parseAssignment();
        if (!bodyExpr) return nullptr;

        return std::make_unique<FunctionLiteralAST>(
            std::move(params),
            std::move(captures),
            std::move(bodyExpr),
            true,
            fnLoc,
            std::move(resultType)
        );
    } else if (currentToken.type == TOK_LBRACE) {
        struct DepthGuard {
            int& depth;
            explicit DepthGuard(int& d) : depth(d) { ++depth; }
            ~DepthGuard() { --depth; }
        } guard(functionDepth);
        auto body = parseBlock();
        return std::make_unique<FunctionLiteralAST>(
            std::move(params),
            std::move(captures),
            std::move(body),
            false,
            fnLoc,
            std::move(resultType)
        );
    } else {
        errorHere("Expected '=>' or '{' after function parameters");
    }
}

std::vector<CapturedVariable> Parser::parseCaptureClause() {
    // currentToken is 'mut'; next must be '(' to form a capture clause
    getNextToken(); // consume 'mut'

    if (currentToken.type != TOK_LPAREN)
        errorHere("Expected '(' after 'mut' in capture clause");
    getNextToken(); // consume '('

    std::vector<CapturedVariable> captures;
    if (currentToken.type != TOK_RPAREN) {
        if (currentToken.type != TOK_IDENTIFIER)
            errorHere("Expected variable name in capture clause");
        captures.push_back({currentToken.value, true, currentToken.range.start});
        getNextToken(); // consume identifier

        while (currentToken.type == TOK_COMMA) {
            getNextToken(); // consume ','
            if (currentToken.type == TOK_RPAREN)
                errorHere("Trailing comma in capture clause");
            if (currentToken.type != TOK_IDENTIFIER)
                errorHere("Expected variable name in capture clause");
            captures.push_back({currentToken.value, true, currentToken.range.start});
            getNextToken(); // consume identifier
        }
    }

    if (currentToken.type != TOK_RPAREN)
        errorHere("Expected ')' after capture clause");
    getNextToken(); // consume ')'

    return captures;
}

std::unique_ptr<ASTNode> Parser::parseReturnStatement() {
    SourceLocation retLoc = currentToken.range.start;
    // After an error, the function around this statement may just have ended too early
    if (functionDepth == 0 && errors.empty())
        errorHere("'return' outside of function body");
    getNextToken(); // consume 'return'

    // bare return (no value)
    if (currentToken.type == TOK_SEMICOLON) {
        getNextToken(); // consume ';'
        return std::make_unique<ReturnStmtAST>(nullptr, retLoc);
    }

    auto value = parseExpression();
    if (!value) return nullptr;

    expectSemicolon("Expected ';' after return statement");

    return std::make_unique<ReturnStmtAST>(std::move(value), retLoc);
}

std::unique_ptr<ExprAST> Parser::parsePrimary() {
    switch (currentToken.type) {
        case TOK_IDENTIFIER:
            return parseIdentifierExpr();
        case TOK_INT:
        case TOK_FLOAT:
            return parseNumberExpr();
        case TOK_TRUE:
        case TOK_FALSE:
            return parseBoolExpr();
        case TOK_STRING:
            return parseStringLiteral();
        case TOK_LPAREN:
            return parseParenExpr();
        case TOK_MINUS:
            return parseUnaryExpr();
        case TOK_FN:
            return parseFunctionLiteral();
        case TOK_LBRACKET:
            return parseArrayLiteral();
        default:
            errorHere("Unknown token when expecting an expression");
    }
}

std::unique_ptr<ExprAST> Parser::parseBinOpRHS(int exprPrec, std::unique_ptr<ExprAST> lhs) {
    while (true) {
        int tokPrec = getTokenPrecedence();
        
        if (tokPrec < exprPrec)
            return lhs;
        
        int binOp = currentToken.type;
        SourceLocation opLoc = currentToken.range.start;
        getNextToken();
        
        auto rhs = parseUnaryExpr();
        if (!rhs) return nullptr;
        
        int nextPrec = getTokenPrecedence();
        if (tokPrec < nextPrec) {
            rhs = parseBinOpRHS(tokPrec + 1, std::move(rhs));
            if (!rhs) return nullptr;
        }
        
        lhs = std::make_unique<BinaryExprAST>(binOp, std::move(lhs), std::move(rhs), opLoc);
    }
}

// The variable in 'a[i][j]', or nullptr if the array is not a variable
static VariableExprAST* indexedVariable(ExprAST* expr) {
    while (auto* index = dynamic_cast<IndexExprAST*>(expr)) expr = index->getArray();
    return dynamic_cast<VariableExprAST*>(expr);
}

// Parses an assignment or an expression. Only a statement and the body of a '=>' function may be an
// assignment; every other place uses parseExpression().
std::unique_ptr<ExprAST> Parser::parseAssignment() {
    auto lhs = parseUnaryExpr();
    if (!lhs) return nullptr;
    
    // Check if this is an assignment
    if (currentToken.type == TOK_ASSIGN) {
        auto* element = dynamic_cast<IndexExprAST*>(lhs.get());
        if (auto* array = element ? indexedVariable(element) : nullptr) {
            SourceLocation nameLoc = array->getNameLocation();
            getNextToken(); // consume '='
            auto value = parseExpression();
            if (!value) return nullptr;
            lhs.release();
            return std::make_unique<IndexAssignExprAST>(std::unique_ptr<IndexExprAST>(element), std::move(value), nameLoc);
        }

        // lhs must be a variable for assignment
        auto* varExpr = dynamic_cast<VariableExprAST*>(lhs.get());
        if (!varExpr) {
            // Point to the start of the LHS (previous token)
            errorAt("Invalid assignment target", previousToken.range.start);
        }
        
        std::string varName = varExpr->getName();
        // location of variable name is in previousToken (identifier) when '=' is current
        SourceLocation nameLoc = previousToken.range.start;
        getNextToken(); // consume '='
        
        auto rhs = parseExpression();
        if (!rhs) return nullptr;
        
        return std::make_unique<AssignmentExprAST>(varName, std::move(rhs), nameLoc);
    }
    
    // Not an assignment, parse as regular expression
    return parseBinOpRHS(0, std::move(lhs));
}

std::unique_ptr<ExprAST> Parser::parseExpression() {
    auto lhs = parseUnaryExpr();
    if (!lhs) return nullptr;
    auto expr = parseBinOpRHS(0, std::move(lhs));
    if (expr && currentToken.type == TOK_ASSIGN) {
        errorHere("assignment is not allowed inside an expression"
                  "\nhelp: use '==' to compare, or assign in a separate statement");
    }
    return expr;
}

std::unique_ptr<ASTNode> Parser::parseStatement() {
    switch (currentToken.type) {
        case TOK_PRINT:
            return parsePrintStatement();
        case TOK_IF:
            return parseIfStatement();
        case TOK_WHILE:
            return parseWhileStatement();
        case TOK_FOR:
            return parseForStatement();
        case TOK_RETURN:
            return parseReturnStatement();
        case TOK_MUT: {
            // Handle mutable variable declaration: mut x = value; or mut x: type = value;
            getNextToken(); // consume 'mut'
            
            if (currentToken.type != TOK_IDENTIFIER) {
                errorHere("Expected variable name after 'mut'");
            }
            
            std::string varName = currentToken.value;
            SourceLocation nameLoc = currentToken.range.start;
            getNextToken(); // consume identifier
            
            std::optional<Type> declaredType;
            if (currentToken.type == TOK_COLON) {
                getNextToken(); // consume ':'
                declaredType = parseType();
            }
            
            if (currentToken.type != TOK_ASSIGN) {
                errorHere("Expected '=' after variable name in mutable declaration");
            }
            getNextToken(); // consume '='
            
            auto value = parseExpression();
            if (!value) return nullptr;
            
            // Semicolon is required
            expectSemicolon("Expected ';' after mutable variable declaration");
            
            auto declaration = std::make_unique<AssignmentExprAST>(varName, std::move(value), true,
                                                                   AssignmentType::DECLARATION, nameLoc);
            if (declaredType) declaration->setDeclaredType(std::move(*declaredType));
            return declaration;
        }
        default: {
            auto expr = parseAssignment();
            if (!expr) return nullptr;
            
            if (currentToken.type == TOK_COLON && dynamic_cast<VariableExprAST*>(expr.get())) {
                errorHere("only 'mut' declarations can have a type\nhelp: remove the type, or declare the variable with 'mut'");
            }
            
            // Semicolon is required for expression statements
            expectSemicolon("Expected ';' after expression statement");
            
            return expr;
        }
    }
}

std::unique_ptr<ASTNode> Parser::parsePrintStatement() {
    SourceLocation printLoc = currentToken.range.start;
    getNextToken(); // consume 'print'
    
    auto firstExpr = parseExpression();
    if (!firstExpr) return nullptr;
    
    // Check if there are additional arguments (comma-separated)
    std::vector<std::unique_ptr<ExprAST>> args;
    while (currentToken.type == TOK_COMMA) {
        getNextToken(); // consume ','
        auto arg = parseExpression();
        if (!arg) return nullptr;
        args.push_back(std::move(arg));
    }
    
    expectSemicolon("Expected ';' after print statement");
    
    if (args.empty()) {
        return std::make_unique<PrintStmtAST>(std::move(firstExpr), printLoc);
    } else {
        return std::make_unique<PrintStmtAST>(std::move(firstExpr), std::move(args), printLoc);
    }
}

std::unique_ptr<ASTNode> Parser::parseIfStatement() {
    SourceLocation ifLoc = currentToken.range.start;
    getNextToken(); // consume 'if'
    
    if (currentToken.type != TOK_LPAREN) {
        errorHere("Expected '(' after 'if'");
    }
    getNextToken(); // consume '('
    
    auto condition = parseExpression();
    if (!condition) return nullptr;
    
    if (currentToken.type != TOK_RPAREN) {
        errorHere("Expected ')' after if condition");
    }
    getNextToken(); // consume ')'
    
    auto thenBlock = parseBlock(/*beforeElse=*/true);
    if (!thenBlock) return nullptr;
    
    std::unique_ptr<ASTNode> elseBlock = nullptr;
    if (currentToken.type == TOK_ELSE) {
        getNextToken(); // consume 'else'
        elseBlock = parseBlock();
        if (!elseBlock) return nullptr;
    } else if (currentToken.type == TOK_ERROR) {
        errorHere("Expected 'else' after 'if' statement");
    } else {
        // The next statement starts here, so nothing has to be skipped
        report(ParseError("Expected 'else' after 'if' statement", currentToken.range.start));
    }
    return std::make_unique<IfStmtAST>(std::move(condition), 
                                       std::move(thenBlock), 
                                       std::move(elseBlock), ifLoc);
}

std::unique_ptr<ASTNode> Parser::parseWhileStatement() {
    SourceLocation whileLoc = currentToken.range.start;
    getNextToken(); // consume 'while'
    
    if (currentToken.type != TOK_LPAREN) {
        errorHere("Expected '(' after 'while'");
    }
    getNextToken(); // consume '('
    
    auto condition = parseExpression();
    if (!condition) return nullptr;
    
    if (currentToken.type != TOK_RPAREN) {
        errorHere("Expected ')' after while condition");
    }
    getNextToken(); // consume ')'
    
    auto body = parseBlock();
    if (!body) return nullptr;
    
    return std::make_unique<WhileStmtAST>(std::move(condition), 
                                          std::move(body), whileLoc);
}

std::unique_ptr<ASTNode> Parser::parseForStatement() {
    SourceLocation forLoc = currentToken.range.start;
    getNextToken(); // consume 'for'
    
    if (currentToken.type != TOK_LPAREN)
        errorHere("Expected '(' after 'for'");
    getNextToken(); // consume '('
    
    if (currentToken.type != TOK_IDENTIFIER)
        errorHere("Expected variable name after 'for ('");
    std::string varName = currentToken.value;
    SourceLocation varLoc = currentToken.range.start;
    getNextToken(); // consume identifier
    
    if (currentToken.type == TOK_ASSIGN) {
        // 'for (i = 0; i < n; ...) { ... }': the ';' in the header do not end the statement, so skip up to its ')'
        SourceLocation loc = currentToken.range.start;
        int depth = 1;
        while (depth > 0 && currentToken.type != TOK_LBRACE && currentToken.type != TOK_RBRACE &&
               currentToken.type != TOK_EOF && !isStatementKeyword()) {
            if (currentToken.type == TOK_LPAREN) ++depth;
            if (currentToken.type == TOK_RPAREN) --depth;
            getNextToken();
        }
        throw ParseError("Expected 'in' after loop variable\nhelp: 'for' runs over an array: 'for (x in a) { ... }'", loc);
    }
    if (currentToken.type != TOK_IN)
        errorHere("Expected 'in' after loop variable");
    getNextToken(); // consume 'in'
    
    auto iterable = parseExpression();
    if (!iterable) return nullptr;
    
    if (currentToken.type != TOK_RPAREN)
        errorHere("Expected ')' after the array of 'for'");
    getNextToken(); // consume ')'
    
    auto body = parseBlock();
    if (!body) return nullptr;
    
    return std::make_unique<ForStmtAST>(std::move(varName), varLoc, std::move(iterable), std::move(body), forLoc);
}

// beforeElse: the block is the 'then' branch of an if statement
std::unique_ptr<ASTNode> Parser::parseBlock(bool beforeElse) {
    if (currentToken.type != TOK_LBRACE) {
        errorHere("Expected '{'");
    }
    getNextToken(); // consume '{'
    
    std::vector<std::unique_ptr<ASTNode>> statements;
    
    while (currentToken.type != TOK_RBRACE && currentToken.type != TOK_EOF) {
        if (currentToken.type == TOK_ELSE) {
            if (beforeElse) {
                // The '}' before 'else' is missing
                report(ParseError("Expected '}'", currentToken.range.start));
                return std::make_unique<BlockAST>(std::move(statements));
            }
            if (skipLeftover()) continue;
        }
        parseRecovering([&] {
            auto stmt = parseStatement();
            if (!stmt) errorHere("Failed to parse statement in block");
            statements.push_back(std::move(stmt));
        });
    }
    
    if (currentToken.type != TOK_RBRACE) {
        errorHere("Expected '}'");
    }
    getNextToken(); // consume '}'
    
    return std::make_unique<BlockAST>(std::move(statements));
}

// Throws ParseErrors with every syntax error of the file
std::unique_ptr<ProgramAST> Parser::parseProgram() {
    std::vector<std::unique_ptr<ImportStmtAST>> imports;
    std::vector<std::unique_ptr<ASTNode>> statements;
    
    while (currentToken.type != TOK_EOF) {
        if (skipLeftover()) continue;
        parseRecovering([&] {
            if (currentToken.type == TOK_IMPORT) {
                auto imp = parseImportStatement();
                if (imp) imports.push_back(std::move(imp));
                return;
            }
            std::unique_ptr<ASTNode> stmt;
            if (currentToken.type == TOK_EXPORT) stmt = parseExportStatement();
            else stmt = parseStatement();
            if (!stmt) errorHere("Failed to parse statement");
            statements.push_back(std::move(stmt));
        });
    }
    
    errors.throwIfAny();
    return std::make_unique<ProgramAST>(std::move(imports), std::move(statements));
}

std::unique_ptr<ImportStmtAST> Parser::parseImportStatement() {
    SourceLocation loc = currentToken.range.start;
    getNextToken(); // consume 'import'
    
    ImportType importType;
    std::vector<ImportedSymbol> symbols;
    std::string alias;
    
    if (currentToken.type == '*') {
        report(ParseError("namespace imports are not supported yet\nhelp: import the names you need: "
                          "'import { name } from \"module\"'", currentToken.range.start));
        importType = ImportType::Namespace;
        getNextToken(); // consume '*'
        if (currentToken.type != TOK_AS)
            errorHere("Expected 'as' after '*'");
        getNextToken(); // consume 'as'
        if (currentToken.type != TOK_IDENTIFIER)
            errorHere("Expected identifier after 'as'");
        alias = currentToken.value;
        namespaceAliases.insert(alias);
        getNextToken(); // consume identifier
    } else if (currentToken.type == TOK_LBRACE) {
        importType = ImportType::Named;
        parsingNameList = true;
        getNextToken(); // consume '{'
        
        while (currentToken.type != TOK_RBRACE && currentToken.type != TOK_EOF) {
            if (currentToken.type != TOK_IDENTIFIER && currentToken.type != TOK_MUT)
                errorHere("Expected identifier or 'mut' in import list");
                
            bool is_mut = false;
            if (currentToken.type == TOK_MUT) {
                is_mut = true;
                getNextToken();
            }
            
            if (currentToken.type != TOK_IDENTIFIER)
                errorHere("Expected identifier in import list");
            
            std::string name = currentToken.value;
            SourceLocation nameLoc = currentToken.range.start;
            std::string symAlias;
            getNextToken(); // consume identifier
            
            if (currentToken.type == TOK_AS) {
                getNextToken(); // consume 'as'
                if (currentToken.type != TOK_IDENTIFIER)
                    errorHere("Expected identifier after 'as'");
                symAlias = currentToken.value;
                getNextToken(); // consume identifier
            }
            
            symbols.push_back({name, symAlias, is_mut, nameLoc});
            
            if (currentToken.type == TOK_COMMA) {
                getNextToken(); // consume ','
            } else if (currentToken.type != TOK_RBRACE) {
                errorHere("Expected ',' or '}' in import list");
            }
        }
        
        if (currentToken.type != TOK_RBRACE)
            errorHere("Expected '}' after import list");
        parsingNameList = false;
        getNextToken(); // consume '}'
    } else if (currentToken.type == TOK_IDENTIFIER) {
        // Default import, alone or before a list: import name, { PI } from "math"
        errorHere("default imports are not supported yet\nhelp: import names in braces: 'import { " +
                  currentToken.value + " } from \"module\"'");
    } else {
        errorHere("Expected '*', '{', or identifier after 'import'");
    }
    
    if (currentToken.type != TOK_FROM)
        errorHere("Expected 'from' in import statement");
    getNextToken(); // consume 'from'
    
    if (currentToken.type != TOK_STRING)
        errorHere("Expected string literal module path");
    std::string moduleName = currentToken.value;
    getNextToken(); // consume string
    
    expectSemicolon("Expected ';' after import statement");
    
    return std::make_unique<ImportStmtAST>(moduleName, importType, std::move(symbols), alias, loc);
}

std::unique_ptr<ExportStmtAST> Parser::parseExportStatement() {
    SourceLocation loc = currentToken.range.start;
    getNextToken(); // consume 'export'
    
    if (currentToken.type == TOK_LBRACE) {
        // export { a, b as c }
        parsingNameList = true;
        getNextToken(); // consume '{'
        std::vector<ExportedSymbol> symbols;
        while (currentToken.type != TOK_RBRACE && currentToken.type != TOK_EOF) {
            if (currentToken.type != TOK_IDENTIFIER)
                errorHere("Expected identifier in export list");
            std::string name = currentToken.value;
            SourceLocation nameLoc = currentToken.range.start;
            std::string alias;
            getNextToken();
            if (currentToken.type == TOK_AS) {
                getNextToken();
                if (currentToken.type != TOK_IDENTIFIER)
                    errorHere("Expected identifier after 'as'");
                alias = currentToken.value;
                getNextToken();
            }
            symbols.push_back({name, alias, nameLoc});
            if (currentToken.type == TOK_COMMA) {
                getNextToken();
            } else if (currentToken.type != TOK_RBRACE) {
                errorHere("Expected ',' or '}' in export list");
            }
        }
        if (currentToken.type != TOK_RBRACE)
            errorHere("Expected '}'");
        parsingNameList = false;
        getNextToken();
        
        expectSemicolon("Expected ';' after export list");
        
        return std::make_unique<ExportStmtAST>(ExportType::Named, std::move(symbols), nullptr, loc);
    } else if (currentToken.type == TOK_DEFAULT) {
        errorHere("default exports are not supported yet\nhelp: export a name: 'export name = ...;'");
    } else if (currentToken.type == TOK_FN) {
        errorHere("'export fn' is not supported yet\nhelp: export a variable: 'export name = fn(...) { ... };'");
    } else {
        // Try parsing assignment: export var = 1;
        // The rest of the line is a statement
        SourceLocation declLoc = currentToken.range.start;
        auto stmt = parseStatement();
        if (!stmt) return nullptr;
        if (!dynamic_cast<AssignmentExprAST*>(stmt.get())) {
            // The statement is complete, so nothing has to be skipped
            report(ParseError("Expected a variable declaration or '{' after 'export'", declLoc));
        }
        return std::make_unique<ExportStmtAST>(ExportType::Assignment, std::vector<ExportedSymbol>{}, std::move(stmt), loc);
    }
}

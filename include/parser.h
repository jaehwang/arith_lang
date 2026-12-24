#pragma once
#include "lexer.h"
#include "ast.h"
#include "function_ast.h"
#include "parse_error.h"
#include <memory>
#include <map>
#include <optional>
#include <set>
#include <string>

class Parser {
private:
    Lexer& lexer;
    Token currentToken;
    Token previousToken;
    std::map<int, int> binOpPrecedence;
    int functionDepth = 0;  // tracks nesting depth inside function bodies

    // Error recovery (specs/parse_error_reporting.md, "Error Recovery")
    ErrorList errors;
    std::optional<ParseError> lexerError;    // why currentToken is TOK_ERROR
    std::optional<SourceLocation> lastErrorLoc;
    bool reportedAtEof = false;
    bool parsingNameList = false;            // inside the braces of an import or export list
    size_t tokensRead = 0;                   // lets synchronize() guarantee progress
    std::set<std::string> namespaceAliases;  // names from 'import * as m', which is not supported yet

    void getNextToken();
    void report(const ParseError& e);
    void synchronize(size_t statementStart);
    bool skipLeftover();
    template <typename ParseFn> void parseRecovering(ParseFn parse);
    bool isStatementKeyword() const;
    void expectSemicolon(const std::string& message);
    std::unique_ptr<ExprAST> parseExpression();
    std::unique_ptr<ExprAST> parseAssignment();
    std::unique_ptr<ASTNode> parsePrintStatement();
    std::unique_ptr<ASTNode> parseIfStatement();
    std::unique_ptr<ASTNode> parseWhileStatement();
    std::unique_ptr<ASTNode> parseForStatement();
    std::unique_ptr<ASTNode> parseBlock(bool beforeElse = false);
    std::unique_ptr<ExprAST> parseBinOpRHS(int exprPrec, std::unique_ptr<ExprAST> lhs);
    std::unique_ptr<ExprAST> parsePrimary();
    std::unique_ptr<ExprAST> parseUnaryExpr();
    std::unique_ptr<ExprAST> parseParenExpr();
    std::unique_ptr<ExprAST> parseNumberExpr();
    std::unique_ptr<ExprAST> parseBoolExpr();
    std::unique_ptr<ExprAST> parseTypeCast(CastTarget target, const SourceLocation& loc);
    std::unique_ptr<ExprAST> parseIdentifierExpr();
    std::unique_ptr<ExprAST> parseStringLiteral();
    std::unique_ptr<ExprAST> parseFunctionLiteral();
    Type parseType();
    std::unique_ptr<ExprAST> parsePostfixExpr();
    std::unique_ptr<ExprAST> parseFunctionCall(std::unique_ptr<ExprAST> callee);
    std::unique_ptr<ExprAST> parseIndex(std::unique_ptr<ExprAST> array);
    std::unique_ptr<ExprAST> parseArrayLiteral();
    std::vector<CapturedVariable> parseCaptureClause();
    std::unique_ptr<ASTNode> parseReturnStatement();
    std::unique_ptr<ImportStmtAST> parseImportStatement();
    std::unique_ptr<ExportStmtAST> parseExportStatement();
    int getTokenPrecedence();
    std::unique_ptr<ASTNode> parseStatement();
    // AIDEV-NOTE: a syntax error at a token the lexer rejected is always the lexer's error
    [[noreturn]] void errorHere(const std::string& msg) {
        errorAt(msg, currentToken.range.start);
    }
    [[noreturn]] void errorAt(const std::string& msg, SourceLocation loc) {
        if (currentToken.type == TOK_ERROR) throw *lexerError;
        throw ParseError(msg, std::move(loc));
    }
    
public:
    Parser(Lexer& lexer);
    std::unique_ptr<ProgramAST> parseProgram();
};
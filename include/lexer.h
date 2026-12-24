#pragma once
#include <cstdint>
#include <string>
#include <memory>

// Source location and range (1-based indices)
struct SourceLocation {
    std::string file;
    int line = 1;
    int column = 1;
};

struct SourceRange {
    SourceLocation start;
    SourceLocation end; // exclusive end
};

enum TokenType {
    TOK_EOF = -1,
    TOK_FLOAT = -2,
    TOK_IDENTIFIER = -3,
    TOK_PRINT = -4,
    TOK_IF = -5,
    TOK_ELSE = -6,
    TOK_WHILE = -7,
    TOK_STRING = -8,
    TOK_PLUS = '+',
    TOK_MINUS = '-',
    TOK_MULTIPLY = '*',
    TOK_DIVIDE = '/',
    TOK_LPAREN = '(',
    TOK_RPAREN = ')',
    TOK_SEMICOLON = ';',
    TOK_ASSIGN = '=',
    TOK_LBRACE = '{',
    TOK_RBRACE = '}',
    TOK_COMMA = ',',
    TOK_COLON = ':',
    TOK_LBRACKET = '[',
    TOK_RBRACKET = ']',
    TOK_GT = '>',
    TOK_LT = '<',
    TOK_GTE = -9,
    TOK_LTE = -10,
    TOK_EQ = -11,
    TOK_NEQ = -12,
    TOK_MUT = -13,
    TOK_FN = -14,
    TOK_RETURN = -15,
    TOK_ARROW = -16,
    TOK_IMPORT = -17,
    TOK_EXPORT = -18,
    TOK_FROM = -19,
    TOK_AS = -20,
    TOK_DEFAULT = -21,
    TOK_INT = -22,
    TOK_TRUE = -23,
    TOK_FALSE = -24,
    TOK_RETURN_TYPE = -25,  // '->'
    TOK_ERROR = -26,  // made by the parser where the lexer throws
    TOK_FOR = -27,
    TOK_IN = -28
};

struct Token {
    TokenType type;
    std::string value;
    double numValue;
    SourceRange range;
    std::int64_t intValue = 0; // exact value, only meaningful for TOK_INT
    
    Token(TokenType t, const std::string& v = "", double n = 0.0, SourceRange r = {}) 
        : type(t), value(v), numValue(n), range(std::move(r)) {}
};

class Lexer {
private:
    std::string input;
    std::string filename;
    size_t pos;
    char currentChar;
    int line = 1;
    int column = 1; // 1-based
    
    void advance();
    void skipWhitespace();
    void skipComment();
    Token readNumber(const SourceLocation& startLoc);
    std::string readIdentifier();
    std::string readString();
    Token handleKeywordOrIdentifier(const std::string& identifier, const SourceRange& range);
    Token handleOperator(char ch, const SourceLocation& startLoc);
    
    inline SourceLocation currentLocation() const { return SourceLocation{filename, line, column}; }
    
public:
    Lexer(const std::string& input, std::string filename = "<stdin>");
    Token getNextToken();
    bool isAtEnd() const { return pos >= input.length(); }
    const std::string& getFilename() const { return filename; }
};

#include "lexer.h"
#include "parser.h" // For ParseError
#include <cctype>
#include <stdexcept>

Lexer::Lexer(const std::string& input, std::string filename)
    : input(input), filename(std::move(filename)), pos(0), currentChar('\0'), line(1), column(1) {
    currentChar = pos < input.length() ? input[pos] : '\0';
}

void Lexer::advance() {
    // handle CRLF and LF
    if (currentChar == '\r') {
        // if next char is \n, consume both but count as single newline
        pos++;
        if (pos < input.length() && input[pos] == '\n') {
            pos++;
        }
        line += 1;
        column = 1;
    } else if (currentChar == '\n') {
        pos++;
        line += 1;
        column = 1;
    } else if (currentChar == '\0') {
        // already at end
    } else {
        pos++;
        column += 1;
    }
    currentChar = pos < input.length() ? input[pos] : '\0';
}

void Lexer::skipWhitespace() {
    while (currentChar != '\0' && std::isspace(static_cast<unsigned char>(currentChar))) {
        advance();
    }
}

void Lexer::skipComment() {
    if (currentChar == '/' && pos + 1 < input.length() && input[pos + 1] == '/') {
        // // 주석: 라인 끝까지 건너뛰기
        while (currentChar != '\0' && currentChar != '\n' && currentChar != '\r') {
            advance();
        }
        // 개행까지 소비 (advance가 줄바꿈 처리)
        if (currentChar == '\n' || currentChar == '\r') {
            advance();
        }
    }
}

// Int literal: digits only. Float literal: has a decimal point and/or an exponent.
Token Lexer::readNumber(const SourceLocation& startLoc) {
    std::string numStr;
    bool hasDot = false;
    bool hasExponent = false;
    
    // Read digits and at most one decimal point
    while (std::isdigit(static_cast<unsigned char>(currentChar)) || currentChar == '.') {
        if (currentChar == '.') {
            if (hasDot) {
                throw ParseError("Invalid number format: multiple decimal points", startLoc);
            }
            hasDot = true;
        }
        numStr += currentChar;
        advance();
    }
    
    if (numStr.back() == '.') {
        throw ParseError("Invalid number format: number cannot end with decimal point", startLoc);
    }
    
    // Exponent: e/E, optional sign, digits. Without digits, 'e' is not part of the number.
    if (currentChar == 'e' || currentChar == 'E') {
        size_t digitPos = pos + 1;
        if (digitPos < input.length() && (input[digitPos] == '+' || input[digitPos] == '-')) digitPos++;
        if (digitPos < input.length() && std::isdigit(static_cast<unsigned char>(input[digitPos]))) {
            hasExponent = true;
            while (pos < digitPos || std::isdigit(static_cast<unsigned char>(currentChar))) {
                numStr += currentChar;
                advance();
            }
        }
    }
    
    SourceRange range{startLoc, currentLocation()};
    try {
        if (hasDot || hasExponent) {
            return Token(TOK_FLOAT, numStr, std::stod(numStr), range);
        }
        Token token(TOK_INT, numStr, 0.0, range);
        token.intValue = std::stoll(numStr);
        token.numValue = static_cast<double>(token.intValue);
        return token;
    } catch (const std::out_of_range&) {
        throw ParseError("number literal '" + numStr + "' is out of range", startLoc);
    }
}

std::string Lexer::readIdentifier() {
    std::string identifier;
    
    while (currentChar != '\0' && (std::isalnum(static_cast<unsigned char>(currentChar)) || currentChar == '_' || (static_cast<unsigned char>(currentChar) >= 0x80))) {
        identifier += currentChar;
        advance();
    }
    
    return identifier;
}

std::string Lexer::readString() {
    std::string str;
    advance(); // consume opening quote
    
    while (true) {
        // Unterminated if we hit end-of-file or newline before closing quote
        if (currentChar == '\0' || currentChar == '\n' || currentChar == '\r') {
            throw ParseError("Unterminated string literal", currentLocation());
        }
        
        if (currentChar == '"') {
            break; // closing quote found
        }
        
        if (currentChar == '\\') {
            advance(); // consume backslash
            if (currentChar == '\0' || currentChar == '\n' || currentChar == '\r') {
                throw ParseError("Unterminated string literal", currentLocation());
            }
            switch (currentChar) {
                case 'n': str += '\n'; break;
                case 't': str += '\t'; break;
                case 'r': str += '\r'; break;
                case '\\': str += '\\'; break;
                case '"': str += '"'; break;
                default: {
                    ParseError error("Invalid escape sequence in string literal", currentLocation());
                    // Skip the rest of the string, so that its text is not read as code
                    while (currentChar != '\0' && currentChar != '\n' && currentChar != '\r' && currentChar != '"') {
                        if (currentChar == '\\' && pos + 1 < input.length() && input[pos + 1] == '"') advance();
                        advance();
                    }
                    if (currentChar == '"') advance();
                    throw error;
                }
            }
        } else {
            str += currentChar;
        }
        advance();
    }
    
    advance(); // consume closing quote
    return str;
}

Token Lexer::handleKeywordOrIdentifier(const std::string& identifier, const SourceRange& r) {
    if (identifier == "print") {
        return Token(TOK_PRINT, identifier, 0.0, r);
    } else if (identifier == "if") {
        return Token(TOK_IF, identifier, 0.0, r);
    } else if (identifier == "else") {
        return Token(TOK_ELSE, identifier, 0.0, r);
    } else if (identifier == "while") {
        return Token(TOK_WHILE, identifier, 0.0, r);
    } else if (identifier == "for") {
        return Token(TOK_FOR, identifier, 0.0, r);
    } else if (identifier == "in") {
        return Token(TOK_IN, identifier, 0.0, r);
    } else if (identifier == "mut") {
        return Token(TOK_MUT, identifier, 0.0, r);
    } else if (identifier == "fn") {
        return Token(TOK_FN, identifier, 0.0, r);
    } else if (identifier == "return") {
        return Token(TOK_RETURN, identifier, 0.0, r);
    } else if (identifier == "import") {
        return Token(TOK_IMPORT, identifier, 0.0, r);
    } else if (identifier == "export") {
        return Token(TOK_EXPORT, identifier, 0.0, r);
    } else if (identifier == "from") {
        return Token(TOK_FROM, identifier, 0.0, r);
    } else if (identifier == "as") {
        return Token(TOK_AS, identifier, 0.0, r);
    } else if (identifier == "default") {
        return Token(TOK_DEFAULT, identifier, 0.0, r);
    } else if (identifier == "true") {
        return Token(TOK_TRUE, identifier, 0.0, r);
    } else if (identifier == "false") {
        return Token(TOK_FALSE, identifier, 0.0, r);
    }
    return Token(TOK_IDENTIFIER, identifier, 0.0, r);
}

Token Lexer::handleOperator(char ch, const SourceLocation& startLoc) {
    // we will advance as we consume
    SourceLocation curStart = startLoc;
    advance();
    
    switch (ch) {
        case '-':
            if (currentChar == '>') {
                advance();
                return Token(TOK_RETURN_TYPE, "->", 0.0, SourceRange{curStart, currentLocation()});
            }
            return Token(TOK_MINUS, "-", 0.0, SourceRange{curStart, currentLocation()});
        case '+': case '*': case '/':
        case '(': case ')': case '{': case '}': case '[': case ']':
        case ';': case ',': case ':':
            return Token(static_cast<TokenType>(ch), std::string(1, ch), 0.0,
                         SourceRange{curStart, currentLocation()});
        case '=':
            if (currentChar == '=') {
                advance();
                return Token(TOK_EQ, "==", 0.0, SourceRange{curStart, currentLocation()});
            }
            if (currentChar == '>') {
                advance();
                return Token(TOK_ARROW, "=>", 0.0, SourceRange{curStart, currentLocation()});
            }
            return Token(TOK_ASSIGN, "=", 0.0, SourceRange{curStart, currentLocation()});
        case '>':
            if (currentChar == '=') {
                advance();
                return Token(TOK_GTE, ">=", 0.0, SourceRange{curStart, currentLocation()});
            }
            return Token(TOK_GT, ">", 0.0, SourceRange{curStart, currentLocation()});
        case '<':
            if (currentChar == '=') {
                advance();
                return Token(TOK_LTE, "<=", 0.0, SourceRange{curStart, currentLocation()});
            }
            return Token(TOK_LT, "<", 0.0, SourceRange{curStart, currentLocation()});
        case '!':
            if (currentChar == '=') {
                advance();
                return Token(TOK_NEQ, "!=", 0.0, SourceRange{curStart, currentLocation()});
            }
            throw ParseError("Unknown character: !", startLoc);
        default:
            throw ParseError("Unknown character: " + std::string(1, ch), startLoc);
    }
}

Token Lexer::getNextToken() {
    while (true) {
        skipWhitespace();
        
        if (currentChar == '\0') {
            auto loc = currentLocation();
            return Token(TOK_EOF, "", 0.0, SourceRange{loc, loc});
        }
        
        // 주석 확인 및 처리
        if (currentChar == '/' && pos + 1 < input.length() && input[pos + 1] == '/') {
            skipComment();
            continue; // 주석을 건너뛰고 다시 토큰 찾기
        }
        
        break; // 주석이 아니면 토큰 처리 진행
    }
    // record start location of the token
    SourceLocation startLoc = currentLocation();
    
    if (std::isdigit(static_cast<unsigned char>(currentChar))) {
        return readNumber(startLoc);
    }
    
    if (std::isalpha(static_cast<unsigned char>(currentChar)) || currentChar == '_' || (static_cast<unsigned char>(currentChar) >= 0x80)) {
        std::string identifier = readIdentifier();
        return handleKeywordOrIdentifier(identifier, SourceRange{startLoc, currentLocation()});
    }
    
    if (currentChar == '"') {
        std::string str = readString();
        return Token(TOK_STRING, str, 0.0, SourceRange{startLoc, currentLocation()});
    }
    
    return handleOperator(currentChar, startLoc);
}

#pragma once
#include "lexer.h" // for SourceLocation
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// ParseError exception carrying source location
class ParseError : public std::runtime_error {
public:
    SourceLocation loc;
    explicit ParseError(const std::string& message, SourceLocation where)
        : std::runtime_error(message), loc(std::move(where)) {}
};

// Every error of a compilation phase. Handlers of ParseError see the first one.
class ParseErrors : public ParseError {
    std::vector<ParseError> errors;
public:
    explicit ParseErrors(std::vector<ParseError> list)  // must not be empty
        : ParseError(list.front()), errors(std::move(list)) {}
    const std::vector<ParseError>& all() const { return errors; }
};

// Collects errors so that a phase can continue after the first one
class ErrorList {
    std::vector<ParseError> errors;
public:
    void add(const ParseError& e);  // adds each error of a ParseErrors
    bool empty() const { return errors.empty(); }
    // Throws ParseErrors, in source order within each file, if there are any errors
    void throwIfAny();
};

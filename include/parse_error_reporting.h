#pragma once
#include <functional>
#include <string>
#include "parse_error.h"

// Extract the 1-based line from the source; returns empty string if invalid
std::string getLine(const std::string& source, int lineNumber);

// Print standardized parse error with optional source snippet and caret to stderr
void printParseError(const ParseError& e, const std::string& source);

// Print each error of e (at most 10), then their number if there is more than one.
// readSource returns the contents of a file; it may throw.
void printParseErrors(const ParseError& e, const std::function<std::string(const std::string&)>& readSource);

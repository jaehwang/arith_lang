#include "parse_error_reporting.h"
#include <algorithm>
#include <cstdio>
#include <map>
#include <tuple>

void ErrorList::add(const ParseError& e) {
    if (auto* list = dynamic_cast<const ParseErrors*>(&e)) {
        errors.insert(errors.end(), list->all().begin(), list->all().end());
    } else {
        errors.push_back(e);
    }
}

void ErrorList::throwIfAny() {
    if (errors.empty()) return;
    std::map<std::string, size_t> fileOrder;  // files stay in the order they were first reported
    for (const auto& e : errors) fileOrder.emplace(e.loc.file, fileOrder.size());
    std::stable_sort(errors.begin(), errors.end(), [&](const ParseError& a, const ParseError& b) {
        return std::make_tuple(fileOrder[a.loc.file], a.loc.line, a.loc.column) <
               std::make_tuple(fileOrder[b.loc.file], b.loc.line, b.loc.column);
    });
    throw ParseErrors(std::exchange(errors, {}));
}

std::string getLine(const std::string& source, int lineNumber) {
    if (lineNumber < 1) return "";
    int currentLine = 1;
    size_t lineStart = 0;
    const size_t n = source.size();
    for (size_t i = 0; i < n && currentLine < lineNumber; ++i) {
        if (source[i] == '\n') {
            currentLine++;
            lineStart = i + 1;
        }
    }
    if (currentLine != lineNumber) return "";
    size_t lineEnd = source.find('\n', lineStart);
    if (lineEnd == std::string::npos) lineEnd = n;
    return source.substr(lineStart, lineEnd - lineStart);
}

void printParseError(const ParseError& e, const std::string& source) {
    const auto& L = e.loc;
    // Split e.what() by newlines to support multi-line diagnostics
    std::string what = e.what();
    std::vector<std::string> lines;
    size_t start = 0;
    while (true) {
        size_t pos = what.find('\n', start);
        if (pos == std::string::npos) {
            lines.push_back(what.substr(start));
            break;
        }
        lines.push_back(what.substr(start, pos - start));
        start = pos + 1;
    }

    // Header: first line as the primary error message
    const char* header = lines.empty() ? what.c_str() : lines[0].c_str();
    std::fprintf(stderr, "%s:%d:%d: error: %s\n",
                 L.file.c_str(), L.line, L.column, header);

    // Source preview with caret under the offending column
    const auto lineStr = getLine(source, L.line);
    if (!lineStr.empty()) {
        std::fprintf(stderr, "%s\n", lineStr.c_str());
        std::string caret;
        for (int i = 1; i < L.column; ++i) caret.push_back(' ');
        caret.push_back('^');
        std::fprintf(stderr, "%s\n", caret.c_str());
    }

    // Print any additional diagnostic lines (notes, help)
    for (size_t i = 1; i < lines.size(); ++i) {
        if (!lines[i].empty()) {
            std::fprintf(stderr, "%s\n", lines[i].c_str());
        } else {
            std::fprintf(stderr, "\n");
        }
    }
}

void printParseErrors(const ParseError& e, const std::function<std::string(const std::string&)>& readSource) {
    constexpr size_t maxPrinted = 10;
    std::vector<ParseError> errors{e};
    if (auto* list = dynamic_cast<const ParseErrors*>(&e)) errors = list->all();

    for (size_t i = 0; i < errors.size() && i < maxPrinted; ++i) {
        std::string source;
        try {
            source = readSource(errors[i].loc.file);
        } catch (const std::exception&) {
            // No source line to show, e.g. the input file does not exist
        }
        printParseError(errors[i], source);
    }
    if (errors.size() > maxPrinted) {
        std::fprintf(stderr, "%zu errors found; showing the first %zu\n", errors.size(), maxPrinted);
    } else if (errors.size() > 1) {
        std::fprintf(stderr, "%zu errors found\n", errors.size());
    }
}

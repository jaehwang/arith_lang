#pragma once
#include "ast.h"
#include "parse_error.h"
#include <string>
#include <vector>
#include <set>
#include <memory>

class ModuleResolver {
public:
    ModuleResolver() = default;

    // Resolves all dependencies starting from the entry file.
    // Throws ParseErrors with the syntax errors and failed imports of every module.
    // Returns a ProgramAST whose statements are the modules, dependencies first and the entry file last.
    std::unique_ptr<ProgramAST> resolve(const std::string& entryFile);

private:
    std::vector<std::unique_ptr<ASTNode>> modules;  // in load order
    std::set<std::string> loaded;
    std::set<std::string> visiting;
    ErrorList errors;

    // Loads a module and its dependencies. Returns its module path.
    std::string loadModule(const std::string& moduleName, const std::string& filepath, const SourceLocation& importLoc);
    std::string resolveModulePath(const std::string& moduleName, const std::string& currentFile);
};

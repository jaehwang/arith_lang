#include "module_resolver.h"
#include "parser.h"
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <filesystem>

namespace fs = std::filesystem;

static std::string readFile(const std::string& filename) {
    std::ifstream file(filename);
    if (!file.is_open()) {
        throw std::runtime_error("Cannot open file: " + filename);
    }
    std::stringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

std::string ModuleResolver::resolveModulePath(const std::string& moduleName, const std::string& currentFile) {
    // Basic resolution: assume moduleName is relative to currentFile's directory
    // or relative to current working directory if currentFile is empty.
    // If moduleName has no extension, append .k
    std::string filename = moduleName;
    if (filename.length() < 2 || filename.substr(filename.length() - 2) != ".k") {
        filename += ".k";
    }

    if (currentFile.empty()) {
        return filename;
    }

    fs::path currPath(currentFile);
    fs::path dir = currPath.parent_path();
    fs::path targetPath = dir / filename;
    return targetPath.string();
}

std::string ModuleResolver::loadModule(const std::string& moduleName, const std::string& filepath, const SourceLocation& importLoc) {
    // One file is one module, however the path to it is written
    const std::string key = fs::path(filepath).lexically_normal().string();
    if (visiting.count(key)) {
        throw ParseError("circular dependency detected: " + key, importLoc);
    }
    if (loaded.count(key)) return key;

    std::string source;
    try {
        source = readFile(filepath);
    } catch (const std::exception& e) {
        throw ParseError("module '" + moduleName + "' not found", importLoc);
    }

    Lexer lexer(source, filepath);
    Parser parser(lexer);
    std::unique_ptr<ProgramAST> ast;
    try {
        ast = parser.parseProgram();
    } catch (const ParseError& e) {
        errors.add(e);
        loaded.insert(key);  // report the errors of a module only once
        return key;
    }
    ast->setModulePath(key);

    visiting.insert(key);
    for (const auto& imp : ast->getImports()) {
        std::string depPath = resolveModulePath(imp->getModuleName(), filepath);
        try {
            imp->setResolvedPath(loadModule(imp->getModuleName(), depPath, imp->getLocation()));
        } catch (const ParseError& e) {
            errors.add(e);
        }
    }

    visiting.erase(key);
    loaded.insert(key);
    modules.push_back(std::move(ast));
    return key;
}

std::unique_ptr<ProgramAST> ModuleResolver::resolve(const std::string& entryFile) {
    SourceLocation entryLoc{entryFile, 1, 1};
    loadModule("main", entryFile, entryLoc);
    errors.throwIfAny();
    return std::make_unique<ProgramAST>(std::move(modules));
}

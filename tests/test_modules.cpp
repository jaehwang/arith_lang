#include <gtest/gtest.h>
#include "../include/module_resolver.h"
#include "../include/parser.h"
#include "../include/type_check.h"
#include <filesystem>
#include <fstream>
#include <map>
#include <string>

// Module loading and the rules for imports and exports.

namespace fs = std::filesystem;

class ModuleTest : public ::testing::Test {
protected:
    fs::path dir;

    void SetUp() override {
        std::string pattern = (fs::temp_directory_path() / "arith_modules_XXXXXX").string();
        ASSERT_NE(mkdtemp(pattern.data()), nullptr);
        dir = pattern;
    }
    void TearDown() override { fs::remove_all(dir); }

    void write(const std::string& name, const std::string& source) {
        fs::create_directories((dir / name).parent_path());
        std::ofstream(dir / name) << source;
    }

    std::unique_ptr<ProgramAST> resolveMain(const std::string& source) {
        write("main.k", source);
        ModuleResolver resolver;
        return resolver.resolve((dir / "main.k").string());
    }

    // Returns "file:line:column: message", or "" if the program is accepted
    std::string check(const std::string& source) {
        try {
            typeCheck(resolveMain(source).get(), "main.k");
        } catch (const ParseError& e) {
            return fs::path(e.loc.file).filename().string() + ":" + std::to_string(e.loc.line) + ":" +
                   std::to_string(e.loc.column) + ": " + e.what();
        }
        return "";
    }
};

#define EXPECT_STARTS_WITH(text, prefix) EXPECT_EQ((text).rfind(prefix, 0), 0u) << (text)

TEST_F(ModuleTest, ModulesStaySeparateInDependencyOrder) {
    write("a.k", "export x = 1;");
    write("b.k", "import { x } from \"a\"; export y = x;");
    auto program = resolveMain("import { y } from \"b\"; import { x } from \"a\"; print x + y;");
    ASSERT_EQ(program->getStatements().size(), 3u);
    const char* expected[] = {"a.k", "b.k", "main.k"};
    for (size_t i = 0; i < 3; ++i) {
        auto* module = dynamic_cast<ProgramAST*>(program->getStatements()[i].get());
        ASSERT_NE(module, nullptr);
        EXPECT_EQ(module->getModulePath(), (dir / expected[i]).string());
    }
}

TEST_F(ModuleTest, SameFileIsLoadedOnce) {
    write("a.k", "export mut x = 1;");
    write("sub/b.k", "import { x } from \"../a\"; export y = x;");
    auto program = resolveMain("import { x } from \"a\"; import { y } from \"sub/b\";");
    EXPECT_EQ(program->getStatements().size(), 3u);
}

TEST_F(ModuleTest, CircularImportIsAnError) {
    write("a.k", "import { b } from \"b\"; export a = 1;");
    write("b.k", "import { a } from \"a\"; export b = 1;");
    EXPECT_STARTS_WITH(check("import { a } from \"a\";"), "b.k:1:1: circular dependency detected");
    EXPECT_STARTS_WITH(check("import { x } from \"main\";"), "main.k:1:1: circular dependency detected");
}

TEST_F(ModuleTest, ModuleScopesAreIsolated) {
    write("a.k", "helper = fn(x) => x * 2; export compute = fn(x) => helper(x) + 1; export v = 1;");
    write("b.k", "helper = \"text\"; export mut v = 2;");
    EXPECT_EQ(check("import { compute, v as x } from \"a\"; import { v as y } from \"b\";"
                    "helper = 5; v = 6; print compute(helper) + x + y + v;"), "");
    EXPECT_STARTS_WITH(check("import { compute } from \"a\"; print helper(1);"),
                       "main.k:1:36: cannot find value 'helper'");
    EXPECT_STARTS_WITH(check("import { v as x } from \"a\"; print v;"), "main.k:1:35: cannot find value 'v'");
}

TEST_F(ModuleTest, ImportedModuleDoesNotSeeImporter) {
    write("a.k", "export f = fn() => outer;");
    EXPECT_STARTS_WITH(check("outer = 1; import { f } from \"a\";"), "a.k:1:20: cannot find value 'outer'");
}

TEST_F(ModuleTest, ImportNeedsAnExport) {
    write("a.k", "secret = 10; export pub = 1; export other = 2;");
    EXPECT_STARTS_WITH(check("import { nope } from \"a\";"),
                       "main.k:1:10: 'nope' is not exported by module 'a'\nnote: available exports: other, pub");
    EXPECT_STARTS_WITH(check("import { pub, secret as s } from \"a\";"),
                       "main.k:1:15: 'secret' is not exported by module 'a'");
}

TEST_F(ModuleTest, ExportListsRenameAndReexport) {
    write("a.k", "export { x as y, f }; x = 1; f = fn(n: int) -> int => n;");
    write("b.k", "import { y, f as g } from \"a\"; export { y, g };");
    EXPECT_EQ(check("import { y, g } from \"b\"; print g(y);"), "");
    EXPECT_STARTS_WITH(check("import { x } from \"a\";"), "main.k:1:10: 'x' is not exported");
    EXPECT_STARTS_WITH(check("import { g } from \"b\"; g(1.5);"), "main.k:");
}

TEST_F(ModuleTest, NamesMustBeUniqueAndDeclared) {
    write("a.k", "export x = 1;");
    write("b.k", "export x = 2;");
    EXPECT_STARTS_WITH(check("import { x } from \"a\"; import { x } from \"b\";"),
                       "main.k:1:33: name 'x' imported multiple times");
    EXPECT_EQ(check("import { x } from \"a\"; import { x as x2 } from \"b\"; print x + x2;"), "");
    EXPECT_STARTS_WITH(check("export { gone };"), "main.k:1:10: cannot export 'gone'");
    EXPECT_STARTS_WITH(check("export x = 1; export { x };"), "main.k:1:24: name 'x' exported multiple times");
}

TEST_F(ModuleTest, MutableImports) {
    write("a.k", "export mut count = 0; export fixed = 1;");
    EXPECT_EQ(check("import { mut count } from \"a\"; count = 5; f = fn() mut(count) { count = 6; };"), "");
    EXPECT_STARTS_WITH(check("import { count } from \"a\"; count = 5;"),
                       "main.k:1:28: cannot assign to read-only import 'count'\nhelp: import it as mutable: 'mut count'");
    EXPECT_STARTS_WITH(check("import { count as c } from \"a\"; f = fn() mut(c) { c = 6; };"),
                       "main.k:1:46: captured variable 'c' is a read-only import\nhelp: import it as mutable: 'mut count as c'");
    EXPECT_STARTS_WITH(check("import { mut fixed } from \"a\";"), "main.k:1:14: cannot import 'fixed' as mutable");
}

TEST_F(ModuleTest, ReportsErrorsOfAllModules) {
    auto count = [&](const std::string& source) -> size_t {
        try {
            typeCheck(resolveMain(source).get(), "main.k");
        } catch (const ParseErrors& e) {
            return e.all().size();
        }
        return 0;
    };
    write("a.k", "export x = nope; export f = fn() => x; export { gone };");
    write("bad.k", "x = (1;");
    // x and f are broken by the first error in a.k, so importing them adds none
    EXPECT_EQ(count("import { x, mut f, gone } from \"a\"; print x; f(1, 2); f = gone;"), 2u);
    EXPECT_EQ(count("import { x, missing, other } from \"a\"; print missing + other;"), 4u);
    // Syntax errors stop before type checking and are reported once per module
    write("b.k", "import { x } from \"bad\"; export y = nope;");
    EXPECT_EQ(count("import { x } from \"bad\"; import { y } from \"b\"; import { z } from \"none\";"), 2u);
}

#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include <string>
#include "parse_error_reporting.h"

using ::testing::HasSubstr;

TEST(ErrorDisplayTest, BasicFormat) {
    SourceLocation loc{"test.k", 1, 5};
    ParseError error("Expected ';' after print statement", loc);
    testing::internal::CaptureStderr();
    printParseError(error, "print 42");
    std::string output = testing::internal::GetCapturedStderr();
    EXPECT_THAT(output, HasSubstr("test.k:1:5: error: Expected ';' after print statement"));
}

TEST(ErrorDisplayTest, WithSourceSnippet) {
    SourceLocation loc{"test.k", 1, 8};
    ParseError error("Expected ';' after print statement", loc);
    testing::internal::CaptureStderr();
    printParseError(error, "print 42");
    std::string output = testing::internal::GetCapturedStderr();
    EXPECT_THAT(output, HasSubstr("print 42"));
    EXPECT_THAT(output, HasSubstr("       ^"));
}

TEST(ErrorDisplayTest, MultipleLines) {
    std::string source = "x = 1;\n123 = 42;\ny = 3;";
    SourceLocation loc{"test.k", 2, 3};
    ParseError error("Invalid assignment target", loc);
    testing::internal::CaptureStderr();
    printParseError(error, source);
    std::string output = testing::internal::GetCapturedStderr();
    EXPECT_THAT(output, HasSubstr("test.k:2:3: error: Invalid assignment target"));
    EXPECT_THAT(output, HasSubstr("123 = 42;"));
    EXPECT_THAT(output, HasSubstr("  ^"));
}

TEST(ErrorDisplayTest, SeveralErrors) {
    auto print = [](int count) {
        ErrorList list;
        for (int line = count; line > 0; --line) list.add(ParseError("bad", {"t.k", line, 1}));
        testing::internal::CaptureStderr();
        try {
            list.throwIfAny();
        } catch (const ParseError& e) {
            printParseErrors(e, [](const std::string&) -> std::string { throw std::runtime_error("no file"); });
        }
        return testing::internal::GetCapturedStderr();
    };
    EXPECT_EQ(print(0), "");
    EXPECT_EQ(print(1), "t.k:1:1: error: bad\n");
    EXPECT_EQ(print(2), "t.k:1:1: error: bad\nt.k:2:1: error: bad\n2 errors found\n");
    std::string many = print(11);
    EXPECT_THAT(many, HasSubstr("t.k:10:1: error: bad\n11 errors found; showing the first 10\n"));
    EXPECT_THAT(many, ::testing::Not(HasSubstr("t.k:11:1")));
}

// getLine helper tests
TEST(GetLineTest, FirstLine) {
    std::string source = "line1\nline2\nline3";
    EXPECT_EQ(getLine(source, 1), "line1");
}

TEST(GetLineTest, MiddleLine) {
    std::string source = "line1\nline2\nline3";
    EXPECT_EQ(getLine(source, 2), "line2");
}

TEST(GetLineTest, LastLine) {
    std::string source = "line1\nline2\nline3";
    EXPECT_EQ(getLine(source, 3), "line3");
}

TEST(GetLineTest, InvalidLineNumber) {
    std::string source = "line1\nline2";
    EXPECT_EQ(getLine(source, 0), "");
    EXPECT_EQ(getLine(source, -1), "");
    EXPECT_EQ(getLine(source, 5), "");
}

TEST(GetLineTest, EmptySource) {
    std::string source = "";
    EXPECT_EQ(getLine(source, 1), "");
}

TEST(GetLineTest, OnlyNewlines) {
    std::string source = "\n\n\n";
    EXPECT_EQ(getLine(source, 1), "");
    EXPECT_EQ(getLine(source, 2), "");
    EXPECT_EQ(getLine(source, 3), "");
}

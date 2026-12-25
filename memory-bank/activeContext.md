# Active Context: ArithLang Current State

## Current Focus
The ArithLang compiler has **FULLY ACHIEVED** first-class functions and lexical closures implementation. ALL development goals from the function implementation plan have been **COMPLETED**:

- **✅ First-Class Functions**: `fn(params) => expr` and `fn(params) { block }` syntax fully working
- **✅ Lexical Closures**: Immutable captures by default, working across all closure scenarios
- **✅ Mutable Closures**: Explicit `mut(var)` capture syntax for shared mutable state
- **✅ Higher-Order Functions**: Functions as values, passed to/returned from other functions
- **✅ Recursive Functions**: Self-referential functions via named bindings
- **✅ LLVM Code Generation**: Complete closure struct + function pointer IR generation
- **✅ 37/37 Integration Tests**: All tests passing including all 6 function integration tests
- **✅ 11/11 Unit Test Suites**: All unit tests passing including FunctionParserTests

## Update (2026-12-25): Roadmap to a Language That AI Writes and People Verify **LATEST**

- Decision: ArithLang grows from a teaching project into a small general-purpose language. AI agents write the code;
  people read only the promises (types, contracts, examples, effects), not the bodies. Roadmap: `suggest.md`
- An AI may write the promises, but a person confirms that public ones match the intent. Confirmations live outside the
  source and lapse when the promise changes. Mutation results and surprising cases are clues, not proof of intent
- Contracts, effects and the review tool (stages 2 to 4) come before strings and I/O, to test the idea early
- Next: stage 1, basic operators and control flow. Nothing of the roadmap is implemented yet
- Write a specification in `specs/` before each stage

## Update (2026-12-24): Memory Release ✅

- Arrays, closures and shared variables (cells) are reference counted. Rules, especially who owns a reference: `specs/memory.md`
- `src/memory_runtime.cpp` emits `__retain` and `__release`; `CodeGen` scopes own references (`own`, `ownVariable`)
- Before releasing the result of an expression, ask `returnsOwned()`: assignments return a borrowed value
- The type checker marks `mut` variables that need a cell (`isInCell()`) before code is generated
- A mistake here can still pass `test_runner.sh`: always run `./memory_test.sh` too
- Cycles through `mut()` captures are never released, by decision
- Tests: 94 integration tests, 16 unit test suites, 66 memory tests, all passing

## Update (2026-12-24): Arrays ✅

- `[T]` arrays with literals, indexing, `len`/`push`/`pop`, `for (x in a)` and `mut a: [int] = [];`.
  Rules: `specs/arrays.md`
- Arrays behave like values (copy on write). `src/array_runtime.cpp` emits the IR helpers; `src/array_codegen.cpp`
  generates code for the nodes in `include/array_ast.h`
- Strings, functions and arrays are all `ptr`: codegen knows arrays from `Symbol::value_type` and the types that the type
  checker stores in the AST. A missing one makes variables share an array without an error
- `len`, `push` and `pop` are resolved by the type checker (`FunctionCallAST::setBuiltin`), only if undeclared
- `// EXPECTED_RUNTIME_ERROR:` in a `.k` test checks stderr and exit code 1
- Tests: 82 integration tests, 15 unit test suites, all passing

## Update (2026-12-23): Multiple Error Reporting ✅

- One run reports all syntax errors, or all type errors if the syntax is correct. Rules:
  `specs/parse_error_reporting.md`, "Error Recovery"
- `ErrorList` (`include/parse_error.h`) collects errors and throws them as one `ParseErrors`, a `ParseError`
  that handlers can still catch as a single error
- Parser: `parseRecovering` wraps each statement; `synchronize` must always consume a token. Lexer errors
  arrive as `TOK_ERROR` tokens
- Type checker: `TypeEnv::guarded` restores scopes after an error; failed declarations are marked as broken
- `N errors found` as an `EXPECTED` line in a `.k` test catches errors that are only consequences of others
- Tests: 68 integration tests, 13 unit test suites, all passing

## Update (2026-12-23): Module Isolation ✅

- Each module has its own scope. Rules and unsupported parts: `specs/modules.md`, "Implementation Status"
- `ModuleResolver::resolve` returns one outer `ProgramAST` whose statements are the modules (each a
  `ProgramAST` with a module path), dependencies first. Exports stay in statements, in source order
- The type checker (`bindImports`, `collectExports`) reports all import and export errors. Codegen
  (`CodeGen::exportVariable`, `importVariable`) binds an import to the storage of the exported variable
- Exported `mut` variables always live on the heap, so a later `mut()` capture cannot move them
- `import { x }` is read-only; `import { mut x }` allows assignment
- Tests: 65 integration tests, 13 unit test suites, all passing. Modules used only by tests are in
  `tests/k/modules/`, which `test_runner.sh` does not run directly

## Update (2026-12-22): Function Types ✅

- Parameters and results can be annotated: `fn(n: int, f: fn(int) -> int) -> int { ... }`.
  Rules: `specs/types.md`. Design and decisions: `plans/function-types.md`
- Without annotations a parameter is `float`; a parameter that receives a function or a string needs one
- `Type` (`include/types.h`) is shared by the parser, type checker and codegen. The type checker stores
  signatures in `FunctionLiteralAST` and `FunctionCallAST`; codegen builds LLVM function types from them
- Function values are `ptr` to a `{fn_ptr, env_ptr}` bundle, no longer a bit-cast `double`. Strings are
  also `ptr`, so only the type checker can tell them apart
- Function types match exactly, with no widening between them
- `%s` in `print` takes any string value
- Tests: 58 integration tests, 12 unit test suites, all passing
- Next: see `suggest.md` (error diagnostics, arrays). Strings have no `+` or `==` yet, and there is
  no `%`, `&&` or `||` operator

## Update (2026-12-22): Int/Float/Bool Type System ✅

- `Number` is split into `int` (i64), `float` (double) and `bool` (i1). Rules: `specs/types.md`
- `/` always yields `float`; mutation only widens (`bool` -> `int` -> `float`)
- Captures keep their own type
- For numbers, codegen reads types from LLVM values; the AST stores only function signatures.
  `src/type_check.cpp` and `src/codegen.cpp` must therefore apply the same promotion rules
- Variables captured with `mut()` live in one heap slot shared by the outer scope and all closures
  (`CodeGen::shareVariable`). `FreeRefCollector` in `src/function_codegen.cpp` finds immutable captures
  and must follow the same scope rules as the type checker

## Update (2026-03-04): First-Class Functions & Closures ✅

- ✅ **Lexer**: Added `TOK_FN`, `TOK_RETURN`, `TOK_ARROW` (`=>`) tokens
- ✅ **AST** (`include/function_ast.h`): New node classes
  - `FunctionLiteralAST`: parameters, captures, body (expression or block)
  - `FunctionCallAST`: callee expression + argument list
  - `ReturnStmtAST`: optional return value
- ✅ **Parser** (`src/parser.cpp`): `parseFunctionLiteral()`, `parseFunctionCall()`, `parseReturnStatement()`, `parseParameterList()`, `parseCaptureClause()`
- ✅ **Type Checker** (`src/type_check.cpp`): validates function literals, call arity, return statements, captured variable existence & mutability
- ✅ **Code Generation** (`src/function_codegen.cpp`): Closure struct layout, LLVM function creation, immutable/mutable capture encoding, call instruction generation
- ✅ **Tests**: `tests/test_function_parser.cpp` (FunctionParserTests), `tests/k/function_*.k` (6 integration tests)

### User Stories completed (US-007 – US-015):
| Story | Feature |
|-------|---------|
| US-007 | Parse function call expressions |
| US-008 | Type-check functions and calls |
| US-009 | Generate LLVM IR for expression functions |
| US-010 | Generate LLVM IR for block functions with return |
| US-011 | Implement immutable closures |
| US-012 | Implement mutable closures |
| US-013 | Support higher-order functions |
| US-014 | Support recursive functions |
| US-015 | Update syntax specification and README |

## Update (2025-08-17): Comprehensive Error Location Tracking ✅ **PREVIOUS**

- ✅ **Professional-Grade Error Location Reporting**: Complete overhaul of error location tracking
  - Added location information to all AST nodes: `NumberExprAST`, `StringLiteralAST`, `PrintStmtAST`, `IfStmtAST`, `WhileStmtAST`
  - Parser now captures and passes precise operator/keyword locations for all constructs
  - Type checker uses actual AST node locations instead of fallback heuristics
  - Eliminated 1:1 fallback logic for accurate error reporting

- ✅ **Comprehensive Error Location Test Suite**: Added 6 new test cases with EXPECTED comments
  - `test_string_in_math.k`: String + number binary operation errors
  - `test_unary_string.k`: String in unary operation errors  
  - `test_if_undefined.k`: Undefined variables in control structures
  - `test_print_error.k`: Type errors in print statements
  - `test_nested_error.k`: Complex nested expression errors
  - `test_paren_error.k`: Parenthesized expression errors
  - All tests pass with precise location reporting (line:column accuracy)

- ✅ **CLI and Testing Integration**: Enhanced CLI argument parsing and test coverage
  - Flexible CLI: Both `arithc -o output.ll input.k` and `arithc input.k -o output.ll` formats supported
  - AIDEV-TODO resolved: Type checking error handling moved from main.cpp to type_check.cpp
  - All unit tests (10/10) and integration tests (25/25) passing

## Previous Update (2025-08-17): Variable Mutability System (mut) ✅

- ✅ Immutable-by-default 변수 시스템 구현, `mut` 키워드로 명시적 가변 선언
- ✅ 섀도잉 vs. 뮤테이션 규칙 정립
  - 섀도잉: 새 바인딩으로 타입 변경 허용
  - 뮤테이션: 동일 바인딩에서 타입 일관성(Number/String) 강제
- ✅ 진단 품질 향상: `<file>:<line>:<col>: error: ...` + 소스 라인 + `^` caret + `note`/`help`
- ✅ 테스트/문서: .k 통합 테스트와 단위 테스트 추가, `specs/variables.md`에 현재 상태 및 로드맵 반영

## Update (2025-08-15): Parse Error Reporting & Anchors ✅

- ✅ GCC-style diagnostics implemented for parse/type errors
  - Format: `<file>:<line>:<column>: error: <message>`
  - Source snippet + caret indicator line
  - Byte-based columns; CR/LF normalized; tabs count as 1
- ✅ Precise caret placement for common cases
  - Missing semicolon: caret at `previousToken.range.end` (right after last expr)
  - Missing `)`/`}`: caret at current unexpected token
  - Unterminated string: caret at end-of-string position (o+1)
- ✅ Unified error printing
  - `ParseError` carries `SourceLocation`
  - CLI catches `ParseError` and prints standardized diagnostics
  - Type-check errors are wrapped into `ParseError` with best-effort location inference
- ✅ Test runner integration
  - `tests/k/*.k` include `// EXPECTED:` annotations (stderr subset for compile errors)
  - `test_runner.sh` compares compiler stderr to EXPECTED lines for failing cases

Next steps:
- Propagate `SourceRange` into AST nodes and type checker to eliminate heuristic location inference
- Optional: colored/JSON diagnostics for IDE tooling
- Add more sample `.k` cases covering nested blocks and multiple error scenarios

## Recent Major Achievements

### Complete Type Checking System ✅ **NEW**
- **Type Safety Pipeline**: Integrated type checking between parsing and code generation
  - **Pipeline Order**: Lexing → Parsing → **Type Checking** → Code Generation
  - **String Type Validation**: Prevents string literals in arithmetic/comparison operations
  - **Type-Safe Operations**: Validates operand types for all unary and binary operations
- **Production Integration**: Complete integration into compilation pipeline
  - **Main Compiler**: `src/main.cpp` calls `typeCheck()` after parsing
  - **Test Integration**: All negative tests include type checking validation
  - **Build System**: CMakeLists.txt includes type_check.cpp in all targets
- **Type Checking Implementation**:
  - **Header**: `include/type_check.h` with clean interface (`void typeCheck(ASTNode* node)`)
  - **Implementation**: `src/type_check.cpp` with comprehensive AST node validation
  - **Recursive Validation**: Handles all AST node types (BinaryExpr, UnaryExpr, Assignment, Print, If, While, Program)

### 100% Negative Test Achievement ✅ **NEW**
- **Perfect Test Results**: All 91/91 negative test cases now passing (100% success rate)
- **Complete Coverage**: 12 test suites covering all language constructs
  - ✅ **StatementSyntaxErrorTests**: 8/8 tests (semicolons, keywords)
  - ✅ **AssignmentSyntaxErrorTests**: 6/6 tests (invalid targets, missing components)
  - ✅ **ExpressionSyntaxErrorTests**: 14/14 tests (incomplete operations, operator sequences)
  - ✅ **PrimaryExpressionErrorTests**: 14/14 tests (parentheses, numbers, identifiers)
  - ✅ **ControlFlowSyntaxErrorTests**: 12/12 tests (if/while statement validation)
  - ✅ **BlockSyntaxErrorTests**: 4/4 tests (brace matching)
  - ✅ **PrintStatementSyntaxErrorTests**: 9/9 tests (print statement validation)
  - ✅ **StringLiteralSyntaxErrorTests**: 8/8 tests (string literal type safety)
  - ✅ **UnaryExpressionErrorTests**: 2/2 tests (unary minus validation)
  - ✅ **Parameterized Tests**: 14/14 tests (systematic coverage)
- **Enhanced String Type Safety**: Type checker prevents string literals in arithmetic contexts
- **Grammar Rule Enforcement**: If statements now require else blocks for complete grammar compliance

### Comprehensive Negative Test Suite Implementation ✅ **COMPLETED**
- **Systematic Test Coverage**: Created 91 negative test cases across all grammar productions
  - **Test Categories**: 12 test suites covering statements, expressions, literals, control flow
  - **Test Structure**: Organized into dedicated test classes with helper methods
  - **Parameterized Testing**: Systematic coverage using Google Test parameterization
- **Advanced Lexer Improvements**:
  - **Number Format Validation**: Enhanced `readNumber()` to reject invalid formats
    - Multiple decimal points (`12.34.56`) → "Invalid number format: multiple decimal points"
    - Ending dots (`123.`) → "Invalid number format: number cannot end with decimal point"
    - Starting dots (`.123`) → "Invalid number format: number cannot start with decimal point"
  - **Error Message Quality**: Specific, actionable error messages for each validation failure
- **Build System Integration**: Complete CMake integration with dedicated test target
  - **Test File**: `tests/test_parser_negative.cpp` with comprehensive test coverage
  - **Build Target**: `test_parser_negative` executable with gmock integration
  - **CTest Integration**: `ctest -R ParserNegativeTests` for automated testing

### Previous Test Results (Historical) ✅ **COMPLETED**
- **Previous Status**: 85/91 tests passing (93.4% success rate) - NOW RESOLVED
- **Previous Issues**: String literal type safety and control flow validation - NOW FIXED
- **Current Status**: 100% success rate achieved through type checking integration

### Architecture Enhancements ✅
- **Program-Level AST Implementation**: Added ProgramAST class for complete program representation
  - New `ProgramAST` class extends ASTNode with statement collection
  - Implements proper program-level code generation
  - Maintains statement ordering and execution flow
- **Parser API Refinement**: Restructured parser interface for proper encapsulation
  - `parseProgram()` now the primary public interface
  - `parseStatement()` moved to private for internal use only
  - Eliminates direct statement-level access from external code
- **Grammar Consistency**: Parser implementation now fully matches BNF specification in specs/syntax.md
  - Complete alignment between formal grammar and implementation
  - Proper program → statement* structure implemented

### Usability Enhancements ✅
- **High-Precision Output Implementation**: Fixed critical printf precision limitation
  - **Problem Solved**: Previous 6-digit output insufficient for scientific calculations
  - **Solution Applied**: Changed printf format from `%f` to `%.15f` for 15-digit precision
  - **Real-World Impact**: Pi calculation now displays `3.141492653590034` instead of `3.141593`
  - **Test Suite Updated**: All 11 expected values updated to 15-digit precision format
  - **Status**: All integration tests passing (11/11) with new precision requirements

- **CLI Default Output Enhancement**: Implemented gcc-style default output behavior ✅ **NEW**
  - **Problem Solved**: Previously required `-o` flag for all compilations
  - **Solution Applied**: Modified `parseCommandLine()` to support optional `-o` flag with `a.ll` default
  - **gcc Compatibility**: Matches gcc behavior of creating `a.out` (we create `a.ll`) in current directory
  - **User Experience**: Simplified common usage from `./arithc -o output.ll file.k` to `./arithc file.k`
  - **Backward Compatibility**: Existing `-o` flag usage remains fully supported
  - **Usage Patterns**:
    - `./arithc input.k` → creates `a.ll` in current directory
    - `./arithc -o custom.ll input.k` → creates `custom.ll` as specified
  - **Documentation Updated**: Help text now shows both usage patterns with clear examples

### Test Suite Modernization ✅
- **Unit Test Updates**: Comprehensive migration to program-level testing
  - All `parseStatement()` calls replaced with `parseProgram()` where appropriate
  - Single-statement tests now validate program structure properly
  - Multi-statement tests leverage program-level AST analysis
- **Integration Test Enhancement**: Updated for program-level compilation
  - Complete program parsing instead of statement-by-statement
  - Better validation of program structure and statement counts
- **Test Coverage Maintenance**: 100% pass rate maintained throughout refactoring

### Current Implementation Status
- ✅ **Program-Level Architecture**: Complete AST for entire programs
- ✅ **Grammar Compliance**: Full alignment with BNF specification
- ✅ **High-Precision Output**: 15-digit floating point precision in numeric expressions
- ✅ **Advanced Print Statements**: Full printf-like functionality implemented
  - ✅ **String Literals**: Complete support with escape sequences (\n, \t, \", \\)
  - ✅ **Format Strings**: C-style printf formatting with validation
  - ✅ **Format Specifiers**: %f, %.Nf, %g, %e, %d, %s, %% all supported
  - ✅ **Multi-Argument Support**: Variable argument printf calls in LLVM
  - ✅ **Intelligent Newline Control**: User-controlled newlines for format strings and string literals
  - ✅ **Backward Compatibility**: Existing numeric print statements unchanged
- ✅ **Testing**: All tests passing including new printf functionality (13/13 integration tests)
- ✅ **Code Generation**: Program-level IR generation with proper function structure
- ✅ **API Design**: Clean public interface with proper encapsulation
- ✅ **Real-World Validation**: Successfully implements Pi calculation with Leibniz formula
- ✅ **Unary Expressions**: Native negative number support with comprehensive testing

## Project Insights

### Recent Quality Improvements
1. **Syntax Validation**: Achieved proper error detection for malformed code
2. **Error Messaging**: Clear, actionable diagnostic messages for developers
3. **Test Coverage**: Comprehensive validation of both valid and invalid syntax
4. **Parser Robustness**: Eliminated acceptance of incorrectly formatted code

### Compiler Reliability Metrics
- **Negative Test Coverage**: 93.4% success rate (85/91 tests passing)
- **Grammar Validation**: Comprehensive coverage of all BNF grammar productions
- **Error Message Quality**: Specific, actionable diagnostic messages for number format errors
- **Lexer Robustness**: Enhanced number validation preventing invalid formats
- **Regression Prevention**: Comprehensive negative test suite prevents future syntax handling bugs

### Technical Debt Resolution
- **Parser Bug Elimination**: Fixed critical semicolon handling weakness
- **Error Handling Standardization**: Consistent exception-based error reporting
- **Test Suite Modernization**: Added syntax error testing to prevent regressions
- **Code Quality**: Maintained clean architecture while improving robustness

## Upcoming Development Tasks


### ✅ COMPLETED: StringLiteralSyntaxErrorTests 해결 **FINISHED**

**ALL** StringLiteralSyntaxErrorTests 문제가 완전히 해결되었습니다:

- ✅ **완료된 테스트들**:
  - `String_InArithmetic`: 문자열 + 숫자 연산 오류 검출 ✅
  - `String_InComparison`: 문자열 비교 연산 오류 검출 ✅  
  - `String_AsUnaryOperand`: 문자열 단항 연산 오류 검출 ✅

**구현 완료 사항**:
- ✅ 타입 체킹 시스템이 파서와 코드 생성 사이에 완전 통합
- ✅ 문자열과 숫자 연산 혼합 시 명확한 예외 처리
- ✅ **100% 음수 테스트 커버리지 달성** (91/91 테스트 통과)
- ✅ 모든 문자열 타입 안전성 검증 완료

### Implementation Notes 📝
- **Testing Strategy**: Focus on both error detection AND error message quality
- **Code Organization**: Keep syntax error tests separate from valid syntax tests
- **Regression Prevention**: Ensure new tests prevent future parser weaknesses
- **Documentation**: Update error handling patterns in systemPatterns.md

## Current Development Priorities

### HIGHEST PRIORITY: Parse Error Reporting (file/line/column) 🚩
Status: COMPLETED

- Implemented per `specs/parse_error_reporting.md`
- Lexer tracks filename/line/column; Token carries `SourceRange`
- Parser throws `ParseError` with accurate locations; caret chosen intentionally per case
- CLI prints standardized diagnostics; type errors wrapped to `ParseError`
- Test runner validates compile-time stderr using `// EXPECTED:`

### HIGHEST PRIORITY: Code Quality & Robustness ✅ **COMPLETED**

All critical parser reliability improvements have been **successfully implemented**:

1. **Syntax Error Detection** ✅ **COMPLETED**
   - **Problem SOLVED**: Parser no longer accepts malformed syntax like "x = 1 y = x"
   - **Impact**: Dramatically improves compiler reliability and user feedback
   - **Implementation Complete**:
     - ✅ Parser: Required semicolon validation with clear error messages
     - ✅ Error Handling: Comprehensive exception-based validation
     - ✅ Test Coverage: Dedicated syntax error test suite
     - ✅ Regression Prevention: All existing tests updated for proper syntax

2. **Robust Error Reporting** ✅ **COMPLETED**
   - **Clear Diagnostics**: "Expected ';' after expression statement" messages
   - **Early Detection**: Parse errors caught immediately, preventing invalid AST generation
   - **Comprehensive Coverage**: Tests for missing semicolons, malformed expressions
   - **Status**: 23/23 tests passing with full syntax validation

### SECONDARY PRIORITY: Advanced Language Features 🔮 **PLANNED**

With comprehensive negative testing in place, future development will focus on expanding language capabilities:

1. **String Literal Full Implementation** 🔮 **MEDIUM PRIORITY**
   - **Current State**: Limited string support in lexer, not integrated with parser
   - **Required Implementation**:
     - Complete string literal parsing in expressions
     - String concatenation operations
     - String comparison operations
     - Enhanced printf integration with string arguments
   - **Test Coverage**: Will resolve 5 failing negative tests

2. **Control Flow Grammar Refinement** 🔮 **LOW PRIORITY**
   - **Decision Point**: Whether to enforce mandatory else clauses in if statements
   - **Options**: 
     - Enforce strict BNF grammar (else required)
     - Relax grammar to allow optional else (more user-friendly)
   - **Impact**: Grammar specification and documentation updates needed

3. **Enhanced Error Reporting** 🔮 **LONG-TERM**
   - **Position Information**: Include line/column numbers in error messages
   - **Suggestion System**: Provide hints for common syntax mistakes  
   - **Error Recovery**: Continue parsing after errors to find multiple issues
   - **IDE Integration**: Support for language server protocol

### LONG-TERM PRIORITY: Advanced Language Features 🔮

With robust parsing foundation and full function/closure support in place, longer-term development focus areas:

1. **Function Definitions** ✅ **COMPLETED** (US-007 – US-015)
   - First-class functions, closures, higher-order functions, recursion all implemented

2. **Enhanced Data Types** 🔮
   - Array support with indexing operations
   - String manipulation operations
   - Type checking and coercion

3. **Advanced Control Flow** 🔮
   - For loops with initialization, condition, increment
   - Switch/case statements for multi-way branching
   - Break/continue statements for loop control
   - **Working Examples**: 
     - `print "Hello, World!";`
     - `print "Value: %.2f", x;`
     - `print "x=%f, y=%f", a, b;`
     - `print "Progress: %% complete";`

2. **Native Negative Number Support** ✅ **COMPLETED**
   - **Problem SOLVED**: `-1.0` now parses correctly with full unary minus support
   - **Implementation Complete**:
     - ✅ Lexer: Unary minus operator recognition implemented
     - ✅ Parser: `parseUnaryExpr()` method with proper precedence handling
     - ✅ AST: `UnaryExprAST` node class for unary minus operations
     - ✅ CodeGen: LLVM `CreateFNeg` instruction generation
   - **Test Coverage**: 6 comprehensive unit tests covering all scenarios
   - **Working Examples**: `sign = -1.0;`, `print -5.0;`, `z = --5.0;`

3. **CLI Default Output Support** ✅ **COMPLETED** 
   - **Problem SOLVED**: No longer requires `-o` flag for basic compilation
   - **gcc-Style Behavior**: Creates `a.ll` by default in current directory
   - **Implementation Complete**:
     - ✅ CLI Parser: Support for both `arithc file.k` and `arithc -o output.ll file.k`
     - ✅ Help System: Updated usage documentation with examples
     - ✅ Backward Compatibility: Existing scripts continue to work
   - **Test Coverage**: Verified both usage patterns work correctly
   - **Working Examples**: `./arithc hello.k` creates `a.ll` automatically

### Secondary Priorities
- **Code Quality Maintenance**: Continue monitoring function length and complexity
- **Documentation**: Update inline documentation to reflect recent changes
- **Performance**: Consider LLVM optimization passes for generated code

### Technical Debt Status
- ✅ **Function Length**: All major functions now under 40 lines
- ✅ **Dead Code**: Eliminated unused functions and tests
- ✅ **Memory Safety**: Consistent smart pointer usage
- ⚠️ **Error Recovery**: Still limited in parser (acceptable for current scope)
- ⚠️ **Symbol Scoping**: Single global scope (by design for simplicity)
5. **Language Extensions**: Functions, arrays, or more complex constructs

### Development Priorities
1. **Maintenance**: Keep tests passing, maintain LLVM compatibility
2. **Documentation**: Enhanced user documentation and examples
3. **Error Robustness**: Better error recovery and reporting
4. **Performance**: Optimization passes for generated code

## Current Challenges

### Technical Debt
- Limited error recovery in parser
- Single global scope for variables
- Minimal type checking
- Basic symbol table implementation

### Dependency Management
- LLVM version compatibility across platforms
- CMake configuration complexity
- Platform-specific build variations

## Working Examples
The `tests/k/` directory contains working example programs:
- `hello.k`: Basic print statement with high-precision output
- `factorial.k`: Iterative factorial calculation (120.000000000000000)
- `test_*.k`: Various language feature demonstrations with 15-digit precision
- `pi_leibniz.k`: **NEW** - Pi calculation using Leibniz formula (10,000 iterations)
  - Demonstrates complex mathematical computation
  - Result: `3.141492653590034` (accurate to ~5 decimal places)
  - Shows compiler's capability for scientific calculations
- `test_unary_minus.k`: **NEW** - Unary minus operator demonstration
  - Tests negative literals: `x = -1`, `y = -x`, `print y`
  - Shows natural mathematical notation support

## Development Environment Status
- ✅ **Build System**: CMake + LLVM integration with standardized build process
  - Initial build: `mkdir -p build && cd build && cmake .. && make`
  - Rebuild: `cmake --build build` (from project root)
- ✅ **Testing Framework**: Comprehensive testing workflow established
  - Unit tests via `cd build && ctest` (4 test suites)
  - Integration tests via `./test_runner.sh` (11 system tests)
  - All tests consistently passing (100% success rate)
- ✅ **Example Programs**: Working demonstration programs in `tests/k/`
- ✅ **Generated IR Files**: LLVM IR inspection available in `build/k/`

## Key Patterns in Use
- **Visitor Pattern**: AST nodes implement `codegen()` method
- **Recursive Descent**: Parser structure follows grammar rules
- **Builder Pattern**: LLVM IRBuilder for instruction generation
- **RAII**: Smart pointer ownership for memory management

This project represents a **complete, educational compiler implementation** that successfully demonstrates modern compiler construction techniques with LLVM integration.

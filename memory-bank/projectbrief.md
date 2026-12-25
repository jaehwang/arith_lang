# Project Brief: ArithLang

## Overview
ArithLang is an LLVM-based arithmetic expression compiler that transforms simple mathematical expressions and basic programming constructs into executable machine code. This is a learning/demonstration project showcasing compiler construction using modern C++ and LLVM infrastructure.

**Direction (2026-12-25)**: a small general-purpose language in which AI agents write the code quickly and people verify it
quickly. People read only the promises of a function (name, types, contracts, examples, effects), not its body. The
compiler and its tools check that the body keeps the promises. First milestone: a command-line tool written by an AI,
approved by reading its promises, and shipped as an executable. The stages are in the roadmap in `suggest.md`.

## Core Requirements

### Language Features
- **Arithmetic Operations**: +, -, *, / with proper operator precedence
- **Comparison Operations**: >, <, >=, <=, ==, !=
- **Variables**: Assignment and reference (x = 42)
- **Control Flow**: 
  - Conditional statements (if-else)
  - Loop constructs (while, for over arrays)
- **I/O**: Print statements for output (15-digit precision)
- **Comments**: Line comments using // syntax
- **Data Types**: `int`, `float`, `bool`, `string`, functions (see `specs/types.md`) and arrays (see `specs/arrays.md`)

### Technical Goals
1. **LLVM Integration**: Generate LLVM IR code for all language constructs
2. **Execution**: Support both IR generation and direct execution
3. **Testing**: Comprehensive test suite covering all components
4. **Clean Architecture**: Separate lexing, parsing, AST generation, and code generation phases

## Project Scope

### In Scope
- Simple arithmetic compiler with basic control flow
- LLVM backend for code generation
- Interactive execution capability
- Comprehensive testing framework
- Modules, and error recovery that reports several errors in one run

### Planned (roadmap in `suggest.md`)
- Basic operators and control flow (`%`, `&&`, `||`, `!`, `break`, `continue`, `if` without `else`)
- Contracts (`requires`, `ensures`) and examples that the compiler runs
- Records of which promises a person has confirmed, kept outside the source
- Declared effects (`uses`), including which paths a program may access
- Verification levels, random and mutation testing, and `arithc review`, which shows only changed promises
- Strings built at run time
- C runtime library, executables, file and standard input/output, command-line arguments
- Structures, enums with `match`, generics, maps
- Networking (TCP)
- Automatic proofs of contracts
- After the roadmap: standard library, C function calls, optimization passes, tooling, concurrency

### Out of Scope
- Classes and inheritance

## Implementation Constraints

### Output Precision
- **Print Statement Precision**: Fixed at 15 decimal places using "%.15f" format
- **Rationale**: Matches IEEE 754 double precision effective digits (~15-17)
- **Trade-off**: Higher precision output vs. configurable precision complexity
- **Future Enhancement**: Could be extended to support configurable precision

## Success Criteria
1. Successfully compile and execute arithmetic expressions
2. Support all defined language constructs
3. Generate valid LLVM IR
4. Maintain clean, testable codebase
5. Comprehensive test coverage across all components

## Architecture Philosophy
- **Modularity**: Clear separation between compiler phases
- **Testability**: Each component independently testable
- **Simplicity**: Add a feature only when the roadmap needs it, and keep each one small
- **Educational Value**: Code should be readable and demonstrate compiler construction principles

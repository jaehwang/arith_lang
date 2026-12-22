# ArithLang Type System Expansion Plan

> **상태: 구현 완료 (2026-12-22, main `91cb64f`)**
> 이 문서는 구현 결과에 맞춰 갱신했습니다. 언어 규칙의 기준 문서는 [`specs/types.md`](../specs/types.md)입니다.

## 1. 개요 (Overview)
모든 숫자를 64비트 실수(`double`)로 처리하던 구조에서 벗어나, `Int`(64비트 정수), `Float`(64비트 실수), `Bool`(1비트 논리값) 타입으로 세분화합니다. 
또한 이들 간의 연산 규칙(Type Promotion)과 명시적 형변환(Type Casting) 시스템을 도입합니다.

## 2. 새로운 타입 (New Types)
*   **Int (`i64`)**: 소수점이 없는 숫자 리터럴 (예: `42`). 배열 인덱스 등에 필수. `-10`은 리터럴 `10`에 단항 `-`를 적용한 `Int` 식. 64비트 범위를 넘는 리터럴은 컴파일 에러.
*   **Float (`double`)**: 소수점이나 지수 표기가 포함된 리터럴 (예: `3.14`, `1e-5`).
*   **Bool (`i1`)**: `true`, `false` 키워드. 비교 연산(`<`, `==` 등)의 반환 타입.

## 3. 핵심 변경 사항 (Key Changes)
### A. Lexer & Parser
*   **키워드 추가**: `true`, `false` (각각 `TOK_TRUE`, `TOK_FALSE`).
*   **숫자 분리**: 리터럴 파싱 시 `.`이나 `e`/`E`가 포함되어 있으면 `TOK_FLOAT`, 없으면 `TOK_INT`로 토큰화.
*   **AST 노드 분리**: `IntExprAST`, `BoolExprAST` 추가. 기존 `NumberExprAST`는 `Float` 리터럴로 유지. 명시적 형변환을 위한 `TypeCastExprAST` 추가.

### B. Type Checker (의미 분석)
*   `ValueType` 열거형 확장: `Number` -> `Int`, `Float`, `Bool`.
*   **이항 연산 규칙 (Binary Ops)**:
    *   `Int` + `Int` -> `Int`
    *   `Float` + `Float` -> `Float`
    *   `Int` + `Float` -> `Float` (Implicit Promotion)
    *   `Bool`은 산술 연산에서 `Int`(0 또는 1)로 승격.
    *   `/`는 항상 `Float` (`1 / 2` -> `0.5`). 정수 몫은 `int(a / b)`로 계산.
*   **비교 연산 규칙 (Comparisons)**:
    *   타입이 다르면 `Bool` -> `Int` -> `Float` 순으로 넓은 쪽에 맞춘 후 비교. 결과는 항상 `Bool`.
*   **제어문 (Control Flow)**:
    *   `if`와 `while`의 조건식은 `Bool`.
    *   *하위 호환성*: 조건식에 `Int`나 `Float`가 오면, 각각 `!= 0`, `!= 0.0`으로 자동 변환(Truthiness)하여 기존 코드 유지. 문자열은 에러.
*   **가변 변수 (Mutation)**:
    *   첫 값의 타입을 유지. `Bool` -> `Int` -> `Float` 방향의 확대 대입만 허용하고, 축소 대입은 에러.
    *   예: `mut x = 0; x = x + 0.5;`는 에러이므로 `mut x = 0.0;`으로 선언.
*   **함수 (Functions)**:
    *   파라미터와 반환값은 항상 `Float`. `Int`/`Bool` 인자는 자동 승격.
    *   캡처한 변수는 원래 타입을 유지.
*   **명시적 형변환 (Explicit Casts)**:
    *   내장 함수처럼 `int(x)`, `float(x)`, `bool(x)` 형태 지원.
    *   `int(x)`는 0 방향으로 절삭. 범위를 넘는 값은 최댓값/최솟값으로, NaN은 0으로 변환.

### C. CodeGen (LLVM IR 생성)
*   타입별로 LLVM Type 지정: `getInt64Ty`, `getDoubleTy`, `getInt1Ty`.
*   연산 명령어 분기: 정수 연산(`Add`, `Sub`, `Mul`, `ICmp`) vs 실수 연산(`FAdd`, `FSub`, `FMul`, `FDiv`, `FCmp`). 나눗셈은 항상 `FDiv`.
*   AST에 추론 타입을 기록하지 않고 LLVM 값의 타입으로 판별. 따라서 Type Checker와 CodeGen의 승격 규칙이 일치해야 함.
*   `printf` 포맷팅: `Int`는 `%lld`, `Float`는 `%.15f`(기존 정밀도 유지), `Bool`은 `true`/`false` 문자열 출력 처리.

## 4. 구현 단계 (Phases)
1.  **Phase 1** ✅: 계획 수립 및 AST/Lexer 설계 수정.
2.  **Phase 2** ✅: Lexer 및 Parser에 Int, Float, Bool 파싱 적용.
3.  **Phase 3** ✅: Type Checker에 타입 추론 및 승격(Promotion) 규칙 구현.
4.  **Phase 4** ✅: CodeGen에 LLVM IR 명령어 분기 적용.
5.  **Phase 5** ✅: 기존 통합 테스트 수정 및 새로운 타입 테스트 작성.

## 5. 초기 계획에서 바뀐 결정 (Decisions)
| 항목 | 초기 계획 | 구현 | 이유 |
|------|-----------|------|------|
| `Int / Int` | `SDiv` (`1 / 2` -> `0`) | `FDiv` (`1 / 2` -> `0.5`) | 기존 프로그램의 결과 유지 |
| `Float` 출력 | `%f` | `%.15f` | 기존 출력 정밀도 유지 |
| `Float` 리터럴 노드 | `FloatExprAST` | `NumberExprAST` 유지 | 불필요한 이름 변경 방지 |
| 함수 타입 | 언급 없음 | 파라미터/반환값은 `Float` | 타입 표기 없이 1단계 범위 제한 |

## 6. 남은 과제 (Future Work)
*   ~~함수 파라미터와 반환값의 타입 지원.~~ 완료: [`function-types.md`](function-types.md)

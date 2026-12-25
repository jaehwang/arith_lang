# ArithLang - LLVM 기반 수식 컴파일러

효과적인 AI Agent 활용 방법을 탐색하기 위한 실험 프로젝트입니다. [HOWTO-AGENT.md](HOWTO-AGENT.md) 문서를 참조하여 AI Agent와의 협업 방법을 확인할 수 있습니다.

AI 개발 시 체계적인 테스트 전략에 대한 상세한 가이드는 [HOWTO-TEST.md](HOWTO-TEST.md) 문서를 참조하세요.

대규모 작업 절차는 [HOWTO-TASK.md](HOWTO-TASK.md) 문서를 참조하세요.

ArithLang은 LLVM을 사용하여 산술 표현식을 실행 가능한 코드로 변환하는 간단한 컴파일러입니다.

## 기능

- 기본 산술 연산: +, -, *, /
- 비교 연산: >, <, >=, <=, ==, !=
- 괄호를 이용한 연산 우선순위 제어
- **정적 타입 추론**: `int`, `float`, `bool`, `string`, 함수 타입을 컴파일 시점에 구분 ([타입 시스템](#타입-시스템) 참조)
  - 자동 승격: `bool` → `int` → `float`
  - 명시적 변환: `int(x)`, `float(x)`, `bool(x)`
- 변수: 기본 불변(immutable), `mut`로 가변 선언 및 사용 (예: `x = 1`, `mut i = 0`)
- **일급 함수 정의 (`fn`)**:
  - 표현식 함수: `add = fn(x, y) => x + y;`
  - 블록 함수: `fn(x) { return x * 2; }`
  - 가변 파라미터: `fn(mut x) => ...`
  - 타입 표기: `fn(n: int) -> int { ... }`
- **렉시컬 클로저**: 외부 변수를 정의 시점의 값으로 자동 캡처
- **`mut()` 가변 캡처**: 클로저와 외부 스코프가 힙 변수를 공유 (`fn() mut(counter) { ... }`)
- **고차 함수**: 함수를 인수로 전달하고 다른 함수 내에서 호출 가능 (`fn(f: fn(float) -> float, x) => f(x)`)
- **재귀**: 함수가 자기 자신을 이름으로 참조 가능
- **고급 Print 문 지원**:
  - 문자열 리터럴: `print "Hello, World!";`
  - C-style 포맷 문자열: `print "Value: %.2f", x;`
  - 다중 인수: `print "x=%f, y=%f", a, b;`
  - 이스케이프 시퀀스: `\n`, `\t`, `\"`, `\\`
  - 포맷 지정자: `%f`, `%.Nf`, `%g`, `%e`, `%d`, `%s`, `%%`
- 조건문 지원 (if-else)
- 반복문 지원 (while, 배열을 도는 for)
- **배열**: `[1, 2, 3]`, `a[i]`, `len`, `push`, `pop` ([배열](#배열) 참조)
- 라인 주석 지원 (`// comment`)
- LLVM IR 코드 생성
- IR 실행 지원

## Syntax

[Syntax](specs/syntax.md) 문서를 참조하여 ArithLang의 문법을 확인할 수 있습니다.
[Type System](specs/types.md) 문서에서 타입, 승격 규칙, 형변환을 확인할 수 있습니다.
[Print Statement Specification](specs/print.md) 문서에서 고급 printf-like 출력 기능의 상세한 명세를 확인할 수 있습니다.
[`Variable System`](specs/variables.md) 문서에서 불변-기본 변수 시스템과 `mut` 키워드 명세를 확인하세요.
[Arrays](specs/arrays.md) 문서에서 배열의 타입 규칙, 값 의미, 실행 오류를 확인할 수 있습니다.
[Memory](specs/memory.md) 문서에서 배열과 클로저의 메모리가 언제 해제되는지 확인할 수 있습니다.

### 지원되는 문법 요소

- **산술 연산**: `+`, `-`, `*`, `/` (우선순위 지원)
- **비교 연산**: `>`, `<`, `>=`, `<=`, `==`, `!=`
- **변수**: 기본 불변, `mut`로 가변 선언 및 참조 (`x = 42`, `mut i = 0`)
- **출력**: 고급 `print` 문 
  - 기본: `print x;` (타입별 형식, 자동 개행. `float`는 소수점 이하 15자리)
  - 문자열: `print "Hello";` (개행 없음)
  - 포맷: `print "Value: %.2f", x;` (개행 없음)
- **주석**: 라인 주석 (`// comment text`)
- **조건문**: `if-else` 구문
  ```
  if (condition) {
      statements
  } else {
      statements
  }
  ```
- **반복문**: `while` 루프
  ```
  while (condition) {
      statements
  }
  ```
- **배열 순회**: `for` 루프
  ```
  for (x in array) {
      statements
  }
  ```

### 타입 시스템

모든 표현식의 타입은 컴파일 시점에 추론됩니다. 타입 표기는 함수의 파라미터와 반환값, `mut` 선언에만 쓸 수 있습니다.

| 타입 | 표현 | 리터럴 | `print x;` 출력 |
|------|------|--------|-----------------|
| `int` | 64비트 부호 있는 정수 | `42` | `42` |
| `float` | 64비트 실수 (IEEE 754) | `3.14`, `1e-5` | `3.140000000000000` |
| `bool` | 참/거짓 | `true`, `false` | `true` |
| `string` | 문자열 | `"hi"` | `hi` (개행 없음) |
| `fn(T1, T2) -> R` | 함수 | `fn(x) => x` | 출력 불가 |
| `[T]` | `T`의 배열 | `[1, 2]` | 출력 불가 |

- **산술 연산**: 피연산자를 `bool` → `int` → `float` 순서로 승격합니다. `bool`끼리의 연산 결과는 `int`입니다.
- **나눗셈**: `/`의 결과는 항상 `float`입니다. 정수 몫은 `int(a / b)`로 구합니다.
- **비교 연산**: 결과는 `bool`입니다.
- **조건식**: `if`와 `while`은 `int`, `float`, `bool`을 받으며, 0이 아니면 참입니다.
- **가변 변수**: `mut` 변수는 첫 값의 타입을 유지합니다. 더 넓은 타입의 값을 대입하면 컴파일 에러입니다.
- **문자열, 함수, 배열**: 산술, 비교, 조건식, 형변환에 쓸 수 없습니다.

```
print 1 + 2.5;        // 3.500000000000000
print 7 / 2;          // 3.500000000000000
print int(7 / 2);     // 3
print 3 > 2;          // true
print true + true;    // 2

mut x = 1.5;
x = 2;                // OK: 2.0으로 저장
mut n = 1;
// n = 2.5;           // 에러: expected int, found float
```

#### 함수 타입

파라미터와 반환값의 타입 표기는 선택 사항입니다.

```
inc = fn(n: int) => n + 1;                       // 반환 타입은 int로 추론
double = fn(v) => v * 2;                         // 표기가 없으면 float
greet = fn(name: string) { print "Hello, %s!\n", name; };
apply = fn(f: fn(int) -> int, n: int) => f(n);   // 함수를 받는 파라미터는 표기 필수
fact = fn(n: int) -> int {                       // 타입을 표기한 재귀 함수는 반환 타입도 필수
    if (n <= 1) { return 1; } else { return n * fact(n - 1); }
};

print inc(1);            // 2
print double(3);         // 6.000000000000000
greet("ArithLang");      // Hello, ArithLang!
print apply(inc, 41);    // 42
print fact(20);          // 2432902008176640000
// inc(2.5);             // 에러: expected int, found float
// apply(double, 1);     // 에러: expected fn(int) -> int, found fn(float) -> float
```

- **파라미터**: 표기가 없으면 `float`입니다. 함수나 문자열을 받으려면 표기가 필요합니다.
- **반환 타입**: 생략하면 본문에서 추론합니다. 단, 파라미터에도 표기가 없는 함수의 숫자 결과는 `float`입니다.
- **함수 타입의 일치**: 파라미터와 반환 타입이 모두 같아야 합니다. 함수 타입 사이에는 자동 승격이 없습니다.
- **캡처한 변수**: 원래 타입을 유지합니다.

전체 규칙은 [Type System](specs/types.md) 문서를 참조하세요.

### 배열

```
mut a = [1, 2, 3];               // [int]
b = a;
a[0] = 10;
push(a, 4);
print len(a);                    // 4
print b[0];                      // 1: 배열은 값처럼 동작하므로 b는 그대로
print pop(a);                    // 4

mut names: [string] = [];        // 빈 배열은 타입 표기 필요
push(names, "kim");

sum = fn(xs: [int]) -> int {
    mut s = 0;
    for (x in xs) { s = s + x; }
    return s;
};
print sum(a);                    // 15
// print a[9];                   // 실행 오류: index 9 is out of range for an array of length 3
```

- **변경**: 원소 대입, `push`, `pop`은 `mut` 변수에만 쓸 수 있습니다.
- **함수**: 인자로 받은 배열을 바꿔도 호출한 쪽의 배열은 그대로입니다. 바꾼 배열을 반환하세요.
- **메모리**: 더 쓰지 않는 배열과 함수는 자동으로 해제됩니다. 서로를 가리키는 클로저는 예외입니다 ([Memory](specs/memory.md) 참조).

## 디렉토리 구조

```
arith_lang/
├── AGENTS.md                        # 모든 AI 에이전트 통합 instruction 파일
├── CLAUDE.md                        # Claude Code용 프로젝트 가이드라인
├── CMakeLists.txt                   # CMake 빌드 설정
├── README.md                        # 프로젝트 문서
├── test_runner.sh                   # 통합 테스트 실행 스크립트
├── .github/                         # GitHub 관련 설정 (copilot-instructions.md)
├── .clinerules/                     # Cline AI 설정 (cline-instructions.md)
├── memory-bank/                     # AI 에이전트 메모리 뱅크 시스템
├── rules/                           # 코드 품질 및 작업 규칙
├── specs/                           # 언어 명세 문서
├── build/                           # CMake 빌드 디렉토리
├── include/                         # 헤더 파일
├── src/                             # 소스 파일
└── tests/                           # 테스트 파일
```

## 아키텍처

ArithLang의 상세한 아키텍처 정보는 [memory-bank/systemPatterns.md](memory-bank/systemPatterns.md)에서 확인하실 수 있습니다.

## 의존성

- LLVM 20 이상 (개발 헤더 포함)
- CMake 3.16+
- C++17 호환 컴파일러

### macOS에서 LLVM 설치

```bash
brew install llvm
```

CMake가 Homebrew의 `llvm`을 자동으로 찾습니다. 다른 위치의 LLVM을 쓰려면 `cmake -DLLVM_DIR=<경로>/lib/cmake/llvm ..`로 지정합니다.

### Ubuntu/Debian에서 LLVM 설치

```bash
sudo apt-get install llvm-dev libllvm-dev
```

## 빌드 방법

```bash
mkdir build
cd build
cmake ..
make
```

## 테스트 실행

### 자동화된 통합 테스트

프로젝트에는 `.k` 소스 파일용 자동화된 테스트 러너가 포함되어 있습니다:

```bash
# 모든 통합 테스트 실행
./test_runner.sh
```

**메모리 검사:** `./memory_test.sh`는 `.k` 테스트를 AddressSanitizer로 실행해 누수와 해제 후 사용을 찾습니다 (`clang` 필요).

**테스트 러너 기능:**
- `tests/k/` 디렉토리의 모든 `.k` 파일을 컴파일
- 생성된 LLVM IR을 `lli`로 실행
- `// EXPECTED:` 주석에 지정된 예상 결과와 비교
- 색상으로 구분된 통과/실패 결과 및 통계 제공

**테스트 파일 형식:**
```k
// EXPECTED: 120
mut n = 5;
mut result = 1;
while (n > 0) {
    result = result * n;
    n = n - 1;
}
print result;
```

### 단위 테스트

Google Test를 사용한 단위 테스트도 포함되어 있습니다:

```bash
# 단위 테스트 빌드 및 실행
cd build
make
ctest
```

## 사용법

ArithLang은 `.k` 확장자를 사용하는 소스 파일을 읽어 LLVM IR을 생성합니다.

### 명령행 형식
```bash
./arithc -o <출력파일> <입력파일>
```

### 소스 파일 작성 (.k 파일)
```bash
# example.k 파일 생성
echo "x = 42; y = x * 2 + 10; print y;" > example.k
```

### 컴파일 및 실행
```bash
# LLVM IR 생성
./arithc -o output.ll example.k

# 생성된 IR 실행
lli output.ll
```

## 예제

다양한 ArithLang 예제는 `tests/k/` 디렉토리에서 확인하실 수 있습니다:

### 기본 산술 연산
```bash
# 팩토리얼 계산 예제 실행
$ ./arithc -o factorial.ll tests/k/factorial.k
$ lli factorial.ll
120
```

### 비교 연산자
```bash
# 비교 연산 예제 실행
$ ./arithc -o comparison.ll tests/k/test_comparison.k
$ lli comparison.ll
1
```

### 조건문과 반복문
```bash
# while 루프 예제 실행
$ ./arithc -o while.ll tests/k/test_while.k
$ lli while.ll
3
2
1
```

### 연산자 우선순위
```bash
# 우선순위 테스트 예제 실행
$ ./arithc -o precedence.ll tests/k/test_precedence.k
$ lli precedence.ll
1
```

### 고급 Printf 기능
```bash
# printf 기능 종합 테스트 실행
$ ./arithc -o printf.ll tests/k/test_complete_printf.k
$ lli printf.ll
Simple stringString with
newlineQuote: "Hello"Integer: 42
Float: 3.142
Scientific: 3.141590e+00
General: 3.14159
Name: ArithLang
x=1.500000, y=2.500000, sum=4.000000
Progress: % complete
42.500000000000000
```

### 사용 가능한 예제 파일들

- **기본 연산**: `factorial.k`, `hello.k`, `pi_leibniz.k`
- **비교 연산**: `test_comparison.k`, `test_eq.k`, `test_gte.k`, `test_lt.k`, `test_lte.k`, `test_neq.k`
- **제어 구조**: `test_if.k`, `test_if_false.k`, `test_while.k`
- **타입 시스템**: `test_types_basic.k`, `test_types_cast.k`, `test_types_functions.k`, `test_types_mutation_error.k`
- **함수 타입**: `function_types.k`, `function_types_values.k`, `function_types_string.k`, `function_types_param_error.k`
- **배열**: `array_basic.k`, `array_value_semantics.k`, `array_nested.k`, `array_closure.k`, `array_sort.k`
- **기타**: `test_precedence.k`, `test_unary_minus.k`, `test_complete_printf.k`

## IR 실행 방법

생성된 LLVM IR을 실제로 실행할 수 있습니다:

### 📝 참고: main 함수에 대해

ArithLang은 최상위 문장들을 표준 C의 `int main(void)`에 해당하는 `main` 함수로 생성합니다. 정상 종료 시 종료 코드 0을 반환하므로 `lli`로 실행하거나 네이티브 실행파일로 링크할 수 있습니다. 계산 결과는 반환값이 아니라 `print` 문으로 출력합니다.

```llvm
define i32 @main() {
entry:
  ; ... 최상위 문장들 ...
  ret i32 0
}
```

### 방법 1: LLVM 인터프리터 사용
```bash
# 소스 파일 작성
echo "x=1; print x;" > test.k

# 컴파일 및 실행
./arithc -o test.ll test.k && lli test.ll
# 출력: 1
```

### 방법 2: 네이티브 실행파일 컴파일
```bash
# 소스 파일 작성
echo "x=1; print x;" > test.k

# LLVM IR 생성
./arithc -o test.ll test.k

# 어셈블리로 컴파일 (gcc가 기본으로 PIE 실행파일을 만드는 환경에서는 PIC 코드가 필요)
llc -relocation-model=pic test.ll -o test.s

# 실행파일로 컴파일
gcc test.s -o test_exec

# 실행
./test_exec
# 출력: 1
```

## 도움말 보기
```bash
# 사용법 안내
./arithc
```

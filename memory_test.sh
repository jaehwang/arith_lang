#!/bin/bash

# ArithLang 메모리 테스트 (specs/memory.md, "Testing")
# .k 파일을 AddressSanitizer를 넣은 프로그램으로 만들어 실행하고, 해제 후 사용, 이중 해제, 누수를 찾는다.
# 출력 내용은 test_runner.sh가 확인한다. 컴파일 오류를 기대하는 파일은 건너뛴다.
# 사용법: ./memory_test.sh [파일.k ...]   (기본값: tests/k/*.k, JOBS로 동시 실행 개수 변경, 최대 4)

GREEN='\033[0;32m'
RED='\033[0;31m'
BLUE='\033[0;34m'
NC='\033[0m' # No Color

die() {
    echo -e "${RED}Error: $1${NC}" >&2
    exit 1
}

# .ll 파일을 AddressSanitizer가 들어간 실행 파일로 만든다
# AIDEV-NOTE: arithc의 함수에는 sanitize_address 속성이 없다. 속성을 강제로 붙이지 않으면 해제 후 읽기를 찾지 못한다.
# target triple도 없어서 지정해야 한다. 그러지 않으면 opt가 다른 플랫폼의 shadow 메모리 주소를 쓴다.
build_native() {
    local ll="$1" exe="$2"
    sed 's/^define i32 @main(/define i32 @arith_main(/' "$ll" > "$exe.main.ll" &&
        "$OPT" -mtriple="$TRIPLE" -passes='forceattrs,asan' -force-attribute=sanitize_address "$exe.main.ll" \
            -o "$exe.bc" &&
        "$LLC" -mtriple="$TRIPLE" -filetype=obj -relocation-model=pic "$exe.bc" -o "$exe.o" &&
        "$CLANG" -fsanitize=address "$exe.o" "$WORK_DIR/wrapper.o" -o "$exe"
}

# 결과를 $1.result에 쓴다: PASS, FAIL 또는 SKIP
finish() {
    local color=$GREEN
    [ "$2" = FAIL ] && color=$RED
    [ "$2" = SKIP ] && color=$BLUE
    echo -e "${color}$2${NC}${3:+ ($3)}"
    [ "$2" = FAIL ] && [ -s "$1.log" ] && head -n 25 "$1.log" | sed 's/^/    /'
    echo "$2" > "$1.result"
}

run_test() {
    local k_file="$1" base="$2" exit_code
    local expects_error='' expects_leak='' leaks=1
    echo -n "Checking $(basename "$k_file" .k)... "

    # 실행 오류로 끝나는 프로그램은 메모리를 해제하지 않는다
    grep -q "^// EXPECTED_RUNTIME_ERROR:" "$k_file" && expects_error=1 && leaks=0
    grep -q "^// EXPECTED_LEAK" "$k_file" && expects_leak=1

    if ! ./build/arithc -o "$base.ll" "$k_file" > "$base.log" 2>&1; then
        # 실행 결과를 기대하는 테스트는 컴파일되어야 한다
        if [ -n "$expects_error" ] || [ -n "$expects_leak" ]; then finish "$base" FAIL "does not compile"
        else finish "$base" SKIP "does not compile"; fi
        return
    fi
    if ! build_native "$base.ll" "$base" > "$base.log" 2>&1; then
        finish "$base" FAIL "cannot build a native program"
        return
    fi

    if [ -n "$expects_error" ] && [ -n "$expects_leak" ]; then
        finish "$base" FAIL "EXPECTED_LEAK cannot be checked in a test that ends with a runtime error"
        return
    fi

    ASAN_OPTIONS="detect_leaks=$leaks" timeout 60 "$base" > /dev/null 2> "$base.log" < /dev/null
    exit_code=$?

    if grep -q "ERROR: AddressSanitizer" "$base.log"; then
        finish "$base" FAIL "memory error"
    elif [ $exit_code -eq 124 ]; then
        finish "$base" FAIL "timeout"
    elif [ -n "$expects_error" ]; then
        if [ $exit_code -eq 1 ]; then finish "$base" PASS
        else finish "$base" FAIL "exit code $exit_code, expected a runtime error"; fi
    elif grep -q "ERROR: LeakSanitizer: detected memory leaks" "$base.log"; then
        if [ -n "$expects_leak" ]; then finish "$base" PASS "expected leak"
        else finish "$base" FAIL "leak"; fi
    elif [ $exit_code -ne 0 ]; then
        finish "$base" FAIL "exit code $exit_code"
    elif [ -n "$expects_leak" ]; then
        finish "$base" FAIL "nothing leaks, but the test has EXPECTED_LEAK"
    else
        finish "$base" PASS
    fi
}

# "번호:파일" 하나를 처리한다. xargs가 bash -c로 부른다.
run_job() {
    run_test "${1#*:}" "$WORK_DIR/${1%%:*}" > "$WORK_DIR/${1%%:*}.out" 2>&1
}

# 이 환경에서 검사가 실제로 오류를 찾는지 먼저 확인한다. 못 찾으면 모든 테스트가 통과한 것처럼 보인다.
self_check() {
    cat > "$WORK_DIR/check.ll" << 'EOF'
declare ptr @malloc(i64)
declare void @free(ptr)
define i32 @main(i32 %argc, ptr %argv) {
  %p = call ptr @malloc(i64 8)
  store i64 0, ptr %p
  %leak = icmp eq i32 %argc, 1
  br i1 %leak, label %done, label %use
use:
  call void @free(ptr %p)
  %v = load volatile i64, ptr %p
  br label %done
done:
  ret i32 0
}
EOF
    build_native "$WORK_DIR/check.ll" "$WORK_DIR/check" > "$WORK_DIR/check.log" 2>&1 ||
        { cat "$WORK_DIR/check.log" >&2; die "cannot build a program with AddressSanitizer."; }
    ASAN_OPTIONS=detect_leaks=1 "$WORK_DIR/check" 2>&1 | grep -q "detected memory leaks" ||
        die "leaks are not detected on this system."
    "$WORK_DIR/check" use 2>&1 | grep -q "heap-use-after-free" ||
        die "reads of freed memory are not detected on this system."
}

cd "$(dirname "$0")" || exit 1

# CMake가 찾은 lli를 먼저 쓴다
LLI="${LLI:-$(sed -n 's/^LLI_EXECUTABLE:[^=]*=//p' build/CMakeCache.txt 2> /dev/null)}"
LLI="${LLI:-lli}"
command -v "$LLI" > /dev/null || die "lli not found. Please install LLVM tools."
# 다른 버전의 도구는 이 IR을 읽지 못할 수 있으므로 lli와 같은 폴더의 것을 쓴다
LLVM_DIR=$(dirname "$(readlink -f "$(command -v "$LLI")")")
OPT="$LLVM_DIR/opt"
LLC="$LLVM_DIR/llc"
[ -x "$OPT" ] || die "$OPT not found. The opt of the same LLVM as lli is needed."
[ -x "$LLC" ] || die "$LLC not found. The llc of the same LLVM as lli is needed."
# AIDEV-NOTE: opt가 넣는 검사 코드와 clang의 ASan 런타임은 버전이 맞아야 한다. Apple clang의 런타임은 맞지 않는다.
CLANG="$LLVM_DIR/clang"
[ -x "$CLANG" ] || CLANG=clang
command -v "$CLANG" > /dev/null || die "clang not found. It is needed to link programs with AddressSanitizer."
TRIPLE=$("$LLC" --version | sed -n 's/^ *Default target: *//p')
[ -n "$TRIPLE" ] || die "$LLC does not report its default target."

[ -f ./build/arithc ] || die "./build/arithc not found. Run: cmake --build build"
NEWER_SOURCE=$(find src include -type f \( -name '*.cpp' -o -name '*.h' \) -newer build/arithc | head -n 1)
[ -z "$NEWER_SOURCE" ] || die "./build/arithc is older than $NEWER_SOURCE. Run: cmake --build build"

WORK_DIR=$(mktemp -d "${TMPDIR:-/tmp}/arithc_memory.XXXXXX") || exit 1
trap 'rm -rf "$WORK_DIR"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

# AIDEV-NOTE: LeakSanitizer는 스택에 남은 값도 참조로 본다. 프로그램의 main(arith_main)이 스택에 남긴 포인터 때문에
# 누수를 놓치므로, 그 main이 끝나자마자 같은 자리를 지운다.
cat > "$WORK_DIR/wrapper.c" << 'EOF'
int arith_main(int argc, char** argv);
__attribute__((noinline)) static void wipe(void) {
    volatile char stack[65536];
    for (unsigned i = 0; i < sizeof stack; ++i) stack[i] = 0;
}
int main(int argc, char** argv) {
    int result = arith_main(argc, argv);
    wipe();
    return result;
}
EOF
"$CLANG" -O0 -c "$WORK_DIR/wrapper.c" -o "$WORK_DIR/wrapper.o" || die "clang cannot compile a C file."
self_check

JOBS="${JOBS:-4}"
[[ "$JOBS" =~ ^[1-4]$ ]] || JOBS=4

FILES=("$@")
[ ${#FILES[@]} -gt 0 ] || FILES=(tests/k/*.k)
for k_file in "${FILES[@]}"; do
    [ -f "$k_file" ] || die "$k_file not found."
done

export GREEN RED BLUE NC WORK_DIR OPT LLC CLANG TRIPLE
export -f build_native finish run_test run_job
for i in "${!FILES[@]}"; do
    printf '%s:%s\0' "$i" "${FILES[$i]}"
done | xargs -0 -n 1 -P "$JOBS" bash -c 'run_job "$1"' _

PASSED=0
FAILED=0
SKIPPED=0
for i in "${!FILES[@]}"; do
    [ -f "$WORK_DIR/$i.out" ] && cat "$WORK_DIR/$i.out"
    case "$(cat "$WORK_DIR/$i.result" 2> /dev/null)" in
        PASS) PASSED=$((PASSED + 1)) ;;
        SKIP) SKIPPED=$((SKIPPED + 1)) ;;
        FAIL) FAILED=$((FAILED + 1)) ;;
        *)
            echo -e "${RED}FAIL${NC} (${FILES[$i]}: test did not finish)"
            FAILED=$((FAILED + 1)) ;;
    esac
done

echo
echo -e "Passed: ${GREEN}$PASSED${NC}, failed: ${RED}$FAILED${NC}, skipped: $SKIPPED"
[ $PASSED -gt 0 ] || [ $FAILED -gt 0 ] || die "no program was checked."
[ $FAILED -eq 0 ]

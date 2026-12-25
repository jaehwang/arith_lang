#!/bin/bash

# ArithLang 테스트 러너
# .k 파일의 // EXPECTED: 주석에서 예상 결과를 읽어와서 실제 실행 결과와 비교
# // EXPECTED_RUNTIME_ERROR: 주석이 있으면 실행 오류(종료 코드 1과 stderr 내용)를 확인

# 다른 버전의 lli는 이 IR을 읽지 못할 수 있으므로 CMake가 찾은 것을 먼저 쓴다
LLI="${LLI:-$(sed -n 's/^LLI_EXECUTABLE:[^=]*=//p' build/CMakeCache.txt 2>/dev/null)}"
LLI="${LLI:-lli}"

# 색상 정의
GREEN='\033[0;32m'
RED='\033[0;31m'
BLUE='\033[0;34m'
NC='\033[0m' # No Color

# 통계 변수
PASSED=0
FAILED=0
TOTAL=0

# EXPECTED 값을 추출하는 함수
get_expected_result() {
    local k_file="$1"
    # // EXPECTED: 로 시작하는 모든 라인을 그대로(접두사 제거) 반환
    grep "^// EXPECTED:" "$k_file" | sed 's/^\/\/ EXPECTED: *//'
}

# 실행 오류 메시지를 추출하는 함수
get_expected_runtime_error() {
    grep "^// EXPECTED_RUNTIME_ERROR:" "$1" | sed 's/^\/\/ EXPECTED_RUNTIME_ERROR: *//'
}

# $1의 비어 있지 않은 모든 줄이 $2에 포함되는지 확인
contains_all_lines() {
    local line
    while IFS= read -r line; do
        [ -z "$line" ] && continue
        printf '%s' "$2" | grep -Fq -- "$line" || return 1
    done <<< "$1"
}

# 실행 오류로 끝나야 하는 테스트: 종료 코드 1, stderr에 모든 오류 줄, 오류 전 stdout은 EXPECTED와 일치
check_runtime_error() {
    local temp_ll="$1" expected="$2" expected_error="$3" result_file="$4"
    local actual actual_error exit_code
    actual=$("$LLI" "$temp_ll" 2>"$temp_ll.stderr")
    exit_code=$?
    actual_error=$(cat "$temp_ll.stderr")

    if [ $exit_code -eq 1 ] && [ "$actual" = "$expected" ] && contains_all_lines "$expected_error" "$actual_error"; then
        echo -e "${GREEN}PASS${NC}"
        echo PASS > "$result_file"
        return
    fi
    echo -e "${RED}FAIL${NC} (expected a runtime error)"
    echo "  Exit code: $exit_code (expected 1)"
    echo "  Expected output: '$expected'"
    echo "  Actual output:   '$actual'"
    echo "  Expected stderr (subset):"
    echo "$expected_error" | sed 's/^/    /'
    echo "  Actual stderr:"
    echo "$actual_error" | sed 's/^/    /'
    echo FAIL > "$result_file"
}

# 테스트 실행 함수 (병렬 워커에서 실행됨)
# 화면 출력은 stdout으로, 결과(PASS/FAIL)는 $result_file로 전달한다. SKIP이면 결과를 쓰지 않는다.
run_test() {
    local k_file="$1"
    local temp_ll="$2"
    local result_file="$3"
    local filename=$(basename "$k_file" .k)
    
    echo -n "Testing $filename... "
    
    # Expected result 추출
    local expected=$(get_expected_result "$k_file")
    local expected_error=$(get_expected_runtime_error "$k_file")
    
    # 메시지를 빠뜨린 실행 오류 테스트가 SKIP이나 일반 테스트로 처리되지 않게 한다
    if grep -q "^// EXPECTED_RUNTIME_ERROR:[[:space:]]*$" "$k_file"; then
        echo -e "${RED}FAIL${NC} (EXPECTED_RUNTIME_ERROR has no message)"
        echo FAIL > "$result_file"
        return
    fi
    
    if [ -z "$expected" ] && [ -z "$expected_error" ]; then
        echo -e "${BLUE}SKIP${NC} (no EXPECTED comment)"
        return
    fi
    
    # 컴파일(표준에러 캡처)
    local compile_stderr
    compile_stderr=$(./build/arithc -o "$temp_ll" "$k_file" 2>&1 1>/dev/null)
    local compile_exit=$?
    
    if [ $compile_exit -ne 0 ]; then
        # 컴파일 실패: EXPECTED가 에러 메시지라면 stderr에 포함되는지 확인
        # 실행 오류를 기대하는 테스트는 컴파일되어야 한다
        if [ -z "$expected_error" ]; then
            if contains_all_lines "$expected" "$compile_stderr"; then
                echo -e "${GREEN}PASS${NC}"
                echo PASS > "$result_file"
            else
                echo -e "${RED}FAIL${NC} (compilation error)"
                echo "  Expected (subset):"
                while IFS= read -r l; do echo "    $l"; done <<< "$expected"
                echo "  Actual stderr:"
                echo "$compile_stderr" | sed 's/^/    /'
                echo FAIL > "$result_file"
            fi
            return
        else
            echo -e "${RED}FAIL${NC} (compilation error, expected a runtime error)"
            echo "$compile_stderr" | sed 's/^/    /'
            echo FAIL > "$result_file"
            return
        fi
    fi

    if [ -n "$expected_error" ]; then
        check_runtime_error "$temp_ll" "$expected" "$expected_error" "$result_file"
        return
    fi
    
    # 실행 및 결과 캡처
    # AIDEV-NOTE: local 선언과 대입을 분리해야 $?가 lli의 종료 코드를 담는다
    local actual
    actual=$("$LLI" "$temp_ll" 2>/dev/null)
    local exit_code=$?
    
    # 실행 오류 확인
    if [ $exit_code -ne 0 ]; then
        echo -e "${RED}FAIL${NC} (runtime error)"
        echo FAIL > "$result_file"
        return
    fi
    
    # 결과 비교
    if [ "$actual" = "$expected" ]; then
        echo -e "${GREEN}PASS${NC}"
        echo PASS > "$result_file"
    else
        echo -e "${RED}FAIL${NC}"
        echo "  Expected: '$expected'"
        echo "  Actual:   '$actual'"
        echo FAIL > "$result_file"
    fi
}

# 워커 진입점: "<번호>:<파일>" 하나를 받아 출력과 결과를 $WORK_DIR/<번호>.*에 저장
run_job() {
    local id="${1%%:*}"
    local k_file="${1#*:}"
    run_test "$k_file" "$WORK_DIR/$id.ll" "$WORK_DIR/$id.result" > "$WORK_DIR/$id.out" 2>&1
    touch "$WORK_DIR/$id.done"
}

# 메인 실행 부분
echo "ArithLang Test Runner"
echo "===================="

# 빌드 확인
if [ ! -f "./build/arithc" ]; then
    echo -e "${RED}Error: ./build/arithc not found. Please build the project first.${NC}"
    echo "Run: cmake -S . -B build && cmake --build build"
    exit 1
fi

# 소스보다 오래된 컴파일러로 테스트하면 엉뚱한 실패가 나므로 미리 막는다
NEWER_SOURCE=$(find src include -type f \( -name '*.cpp' -o -name '*.h' \) -newer build/arithc | head -n 1)
if [ -n "$NEWER_SOURCE" ]; then
    echo -e "${RED}Error: ./build/arithc is older than $NEWER_SOURCE. Please rebuild the project first.${NC}"
    echo "Run: cmake --build build"
    exit 1
fi

# lli 명령어 확인
if ! command -v "$LLI" &> /dev/null; then
    echo -e "${RED}Error: lli not found. Please install LLVM tools.${NC}"
    exit 1
fi

# 실행마다 고유한 임시 디렉터리를 써서 동시 실행 시 충돌을 막는다
WORK_DIR=$(mktemp -d "${TMPDIR:-/tmp}/arithc_test.XXXXXX") || exit 1
trap 'rm -rf "$WORK_DIR"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

# 동시 실행 개수 (JOBS 환경 변수로 변경 가능, 기본값과 상한은 CPU 수)
MAX_JOBS=$(nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null || echo 1)
JOBS="${JOBS:-$MAX_JOBS}"
if ! [[ "$JOBS" =~ ^[1-9][0-9]*$ ]] || [ "$JOBS" -gt "$MAX_JOBS" ]; then
    JOBS=$MAX_JOBS
fi

# 테스트 파일들을 병렬로 실행
FILES=()
for k_file in tests/k/*.k; do
    [ -f "$k_file" ] && FILES+=("$k_file")
done

export GREEN RED BLUE NC WORK_DIR LLI
export -f get_expected_result get_expected_runtime_error contains_all_lines check_runtime_error run_test run_job
if [ ${#FILES[@]} -gt 0 ]; then
    for i in "${!FILES[@]}"; do
        printf '%s:%s\0' "$i" "${FILES[$i]}"
    done | xargs -0 -n 1 -P "$JOBS" bash -c 'run_job "$1"' _
fi

# 파일 순서대로 출력하고 집계
for i in "${!FILES[@]}"; do
    [ -f "$WORK_DIR/$i.out" ] && cat "$WORK_DIR/$i.out"
    if [ ! -f "$WORK_DIR/$i.done" ]; then
        echo -e "${RED}FAIL${NC} (${FILES[$i]}: test did not finish)"
        echo FAIL > "$WORK_DIR/$i.result"
    fi
    [ -f "$WORK_DIR/$i.result" ] || continue  # SKIP
    TOTAL=$((TOTAL + 1))
    if [ "$(cat "$WORK_DIR/$i.result")" = PASS ]; then
        PASSED=$((PASSED + 1))
    else
        FAILED=$((FAILED + 1))
    fi
done

# 결과 요약
echo
echo "Test Summary"
echo "============"
echo -e "Total:  $TOTAL"
echo -e "Passed: ${GREEN}$PASSED${NC}"
echo -e "Failed: ${RED}$FAILED${NC}"

if [ $FAILED -eq 0 ]; then
    echo -e "\n${GREEN}All tests passed!${NC}"
    exit 0
else
    echo -e "\n${RED}Some tests failed.${NC}"
    exit 1
fi

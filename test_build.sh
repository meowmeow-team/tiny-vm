#!/usr/bin/env bash
set -e

CALLER_DIR="$(pwd)"
VERBOSE=0
VERBOSE_FILE=""
TEST_FILTERS=()

resolve_path() {
    if [[ "$1" = /* ]]; then
        echo "$1"
    else
        echo "$CALLER_DIR/$1"
    fi
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        -v|--verbose)
            VERBOSE=1
            if [[ -n "$2" && "$2" != -* && "$2" != \[* ]]; then
                VERBOSE_FILE="$(resolve_path "$2")"
                shift
            fi
            ;;
        -v=*|--verbose=*)
            VERBOSE=1
            ARG_FILE="${1#*=}"
            if [[ -n "$ARG_FILE" ]]; then
                VERBOSE_FILE="$(resolve_path "$ARG_FILE")"
            fi
            ;;
        -h|--help)
            echo "Usage: ./test_build.sh [-v [file] | --verbose[=file]] [catch2_filter ...]"
            echo "Examples:"
            echo "  ./test_build.sh                      # Все тесты"
            echo "  ./test_build.sh \"[lexer]\"            # Только тесты с тегом [lexer]"
            echo "  ./test_build.sh \"[vm],[codegen]\"     # Тесты VM или CodeGen"
            echo "  ./test_build.sh -v \"[e2e]\"           # E2E тесты с выводом в терминал"
            echo "  ./test_build.sh -v=out.log \"[parser]\"# Parser тесты с логом в файл"
            exit 0
            ;;
        *)
            TEST_FILTERS+=("$1")
            ;;
    esac
    shift
done

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$PROJECT_ROOT"

echo "==> [1/2] Configuring & building with preset 'default'..."
BUILD_LOG="$PROJECT_ROOT/build_error.log"
if ! { cmake --preset default && cmake --build --preset default; } > "$BUILD_LOG" 2>&1; then
    echo "❌ Build failed:"
    cat "$BUILD_LOG"
    rm -f "$BUILD_LOG"
    exit 1
fi
rm -f "$BUILD_LOG"

if [ ${#TEST_FILTERS[@]} -gt 0 ]; then
    echo "==> [2/2] Running tests (${TEST_FILTERS[*]})..."
else
    echo "==> [2/2] Running all tests..."
fi

LOG_FILE="$PROJECT_ROOT/build/test_failures.log"
TEST_CMD=(./build/tests/unit_tests "${TEST_FILTERS[@]}" -r console -o "$LOG_FILE")

set +e
if [ "$VERBOSE" -eq 1 ]; then
    if [ -n "$VERBOSE_FILE" ]; then
        mkdir -p "$(dirname "$VERBOSE_FILE")"
        "${TEST_CMD[@]}" > "$VERBOSE_FILE" 2>&1
    else
        "${TEST_CMD[@]}"
    fi
else
    "${TEST_CMD[@]}" > /dev/null 2>&1
fi
TEST_STATUS=$?
set -e

echo ""
echo "==============================================================================="
grep -E "(test cases:|assertions:|No tests ran)" "$LOG_FILE" || tail -n 4 "$LOG_FILE"
echo "==============================================================================="

if [ -n "$VERBOSE_FILE" ]; then
    echo "📄 Verbose output saved to: $VERBOSE_FILE"
fi

if [ $TEST_STATUS -ne 0 ]; then
    echo "❌ Error, log in:"
    echo "   $LOG_FILE"
    exit $TEST_STATUS
else
    rm -f "$LOG_FILE"
fi

#Инструкция по пользованию:
#./test_build.sh — прогнать все тесты.
#./test_build.sh "[lexer]" — только лексер (кавычки нужны, чтобы zsh/bash не воспринимали [...] как шаблон файлов).
#./test_build.sh "[vm],[codegen]" — объединение через запятую (ИЛИ): все тесты VM и CodeGen.
#./test_build.sh "[vm][arithmetic]" — подряд без запятой (И): только арифметика в VM.
#./test_build.sh "CodeGen:*" — фильтр по названию TEST_CASE с маской *.
#./test_build.sh -v "[e2e]" — выбранные тесты с полным выводом в терминал.
#./test_build.sh -v=debug.log "[parser]" — выбранные тесты с записью вывода в файл.
#!/usr/bin/env bash
set -e

CALLER_DIR="$(pwd)"
VERBOSE=0
VERBOSE_FILE=""

if [[ "$1" == "-v" || "$1" == "--verbose" ]]; then
    VERBOSE=1
    if [[ -n "$2" ]]; then
        if [[ "$2" = /* ]]; then
            VERBOSE_FILE="$2"
        else
            VERBOSE_FILE="$CALLER_DIR/$2"
        fi
    fi
elif [[ "$1" == -v=* || "$1" == --verbose=* ]]; then
    VERBOSE=1
    ARG_FILE="${1#*=}"
    if [[ -n "$ARG_FILE" ]]; then
        if [[ "$ARG_FILE" = /* ]]; then
            VERBOSE_FILE="$ARG_FILE"
        else
            VERBOSE_FILE="$CALLER_DIR/$ARG_FILE"
        fi
    fi
fi

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$PROJECT_ROOT"

echo "==> [1/3] Staging the build dir..."
mkdir -p build
cd build

echo "==> [2/3] Building the project and tests..."
cmake "$PROJECT_ROOT" -DBUILD_TESTING=ON > /dev/null
cmake --build . -j$(nproc) > /dev/null

echo "==> [3/3] Testing..."

LOG_FILE="test_failures.log"
set +e
if [ "$VERBOSE" -eq 1 ]; then
    if [ -n "$VERBOSE_FILE" ]; then
        mkdir -p "$(dirname "$VERBOSE_FILE")"
        ./tests/unit_tests -r console -o "$LOG_FILE" > "$VERBOSE_FILE" 2>&1
    else
        ./tests/unit_tests -r console -o "$LOG_FILE"
    fi
else
    ./tests/unit_tests -r console -o "$LOG_FILE" > /dev/null 2>&1
fi
TEST_STATUS=$?
set -e

echo ""
echo "==============================================================================="
grep -E "(test cases:|assertions:)" "$LOG_FILE" || tail -n 4 "$LOG_FILE"
echo "==============================================================================="

if [ -n "$VERBOSE_FILE" ]; then
    echo "📄 Verbose output saved to: $VERBOSE_FILE"
fi

if [ $TEST_STATUS -ne 0 ]; then
    echo "❌ Error, log in:"
    echo "   $PROJECT_ROOT/build/$LOG_FILE"
    exit $TEST_STATUS
else
    rm -f "$LOG_FILE"
fi
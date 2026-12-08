#!/usr/bin/env bash
set -e

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$PROJECT_ROOT"

cmake --preset release > /dev/null
cmake --build --preset release

./build-release/tiny-vm meowc --debug_on code.meow

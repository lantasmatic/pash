#!/bin/bash

echo "Formatting source files (pash/, plugins/, tests/)..."

find pash plugins tests -type f \( -name "*.h" -o -name "*.cpp" \) | xargs clang-format -i "$@"

echo "Source files formatted."

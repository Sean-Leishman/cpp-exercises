#!/usr/bin/env bash
# Build and run every solution under AddressSanitizer + UndefinedBehaviorSanitizer.
set -euo pipefail
cd "$(dirname "$0")"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
for f in */solution.cpp; do
  clang++ -std=c++23 -Wall -Wextra -Werror -g -pthread -fsanitize=address,undefined "$f" -o "$out/t"
  (cd "$out" && ./t)
  echo "PASS  $f"
done

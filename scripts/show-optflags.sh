#!/bin/bash
set -u
R=/root/src/blossom-4.19-universal
cd "$R" || exit 1

echo "=== OPT_FLAGS 在哪些地方被使用 ==="
grep -rn 'OPT_FLAGS' --include=Makefile --include='*.mk' . 2>/dev/null | grep -v '^./Documentation' | head -20

echo
echo "=== Makefile 700-715 行 ==="
awk 'NR>=700 && NR<=715 {printf "%4d  %s\n", NR, $0}' Makefile

echo
echo "=== arch/arm64/Makefile 里 cc-name / mcpu / march 相关 ==="
grep -n 'mcpu\|march\|OPT_FLAGS\|cc-name' arch/arm64/Makefile | head -20

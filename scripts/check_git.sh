#!/bin/bash
set -u
K=/root/src/ack-6.12
cd "$K" || exit 1
echo "== HEAD =="
git log --oneline -1
echo
echo "== working tree status =="
git status --short | head -40
echo
echo "== diff stat =="
git diff --stat | tail -20
echo
echo "== mtk_wdt.c mt6765 bits =="
grep -n 'mt6765' drivers/watchdog/mtk_wdt.c
echo
echo "== is mt6765_data defined? =="
grep -n 'mt6765_data' drivers/watchdog/mtk_wdt.c
echo
echo "== recent mtimes in drivers/ =="
find drivers/ -name '*.c' -newermt '-3 hours' 2>/dev/null | head -20

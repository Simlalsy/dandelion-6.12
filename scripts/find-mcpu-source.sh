#!/bin/bash
set -u
R=/root/src/blossom-4.19-universal
cd "$R" || exit 1

echo "=== 全树搜索 armv8-a 出现位置（排除 Documentation 与 .git） ==="
grep -rn --include=Makefile --include='*.mk' --include='Kbuild' --include='*.sh' \
     'armv8-a' . 2>/dev/null | grep -v '^./Documentation' | head -20

echo
echo "=== 搜索 mcpu 赋值 ==="
grep -rn --include=Makefile --include='*.mk' --include='Kbuild' \
     'mcpu' . 2>/dev/null | grep -v '^./Documentation' | head -20

echo
echo "=== 编译时真正用的命令行（从失败日志里看）==="
grep -B2 'unknown target CPU' /tmp/v-build.log | head -12

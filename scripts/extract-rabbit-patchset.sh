#!/bin/bash
# 从 rabbit 7.3.8 树里抽取「MT6765 补丁集」，并统计它改了什么
set -u
R=/mnt/e/dandelion-6.12/refs/rabbit-r1
O=/mnt/e/dandelion-6.12/out
mkdir -p "$O"
cd "$R" || exit 1

echo "=== HEAD 与父提交 ==="
git log --oneline -1
git rev-parse HEAD^1 HEAD^2 2>/dev/null

echo
echo "=== 两个基点是否存在 ==="
git cat-file -t 5c9866169 2>&1 | head -1
git cat-file -t aef1af60e 2>&1 | head -1

echo
echo "=== 分支判定：aef1af60e 是否以 v7.3.8 为祖先 ==="
if git merge-base --is-ancestor 5c9866169 aef1af60e 2>/dev/null; then echo "是（补丁集可线性 rebase 在 v7.3.8 上）"; else echo "否（需要另找基点）"; fi

echo
echo "=== 生成补丁集 diff（v7.3.8 → MT6765 工作支）==="
git diff --no-renames 5c9866169 aef1af60e > "$O/rabbit-mt6765.patch" 2>/dev/null
P=$(stat -c %s "$O/rabbit-mt6765.patch" 2>/dev/null || echo 0)
echo "diff 大小: $((P/1024)) KB"

echo
echo "=== 变更统计（前 40 行）==="
git diff --stat 5c9866169 aef1af60e > "$O/rabbit-patchset-stat.txt" 2>/dev/null
tail -3 "$O/rabbit-patchset-stat.txt"
echo "--- 按顶层目录归类 ---"
grep -oE '^\s+[^ |]+' "$O/rabbit-patchset-stat.txt" | sed -E 's#^[[:space:]]+##' | awk -F/ '{print $1"/"$2}' | sort | uniq -c | sort -rn | head -20
echo "--- 新增文件数 ---"
git diff --diff-filter=A --name-only 5c9866169 aef1af60e | wc -l
echo "--- 修改文件数 ---"
git diff --diff-filter=M --name-only 5c9866169 aef1af60e | wc -l

echo
echo "=== 提交数 ==="
git rev-list --count 5c9866169..aef1af60e 2>/dev/null || echo "(受限浅克隆)"

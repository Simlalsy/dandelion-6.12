#!/bin/bash
# 浅克隆用户指定的两个内核仓库（全部分支）
set -u
cd /root/src || exit 1
for R in dandelion-4.19-purity blossom-4.19-universal; do
  if [ -d "$R" ]; then
    echo "== $R 已存在，跳过"
    continue
  fi
  echo "== 克隆 $R"
  GIT_TERMINAL_PROMPT=0 git clone --depth 1 --no-single-branch \
    "https://github.com/plmzaq2112/$R.git" "$R" 2>&1 | tail -3
  echo "   体积: $(du -sh "$R" 2>/dev/null | cut -f1)"
done

echo
echo "=================== 概览 ==================="
for R in dandelion-4.19-purity blossom-4.19-universal; do
  echo
  echo "== $R =="
  [ -d "/root/src/$R" ] || { echo "   (未克隆)"; continue; }
  cd "/root/src/$R" || continue
  echo "   分支:"
  git branch -a 2>/dev/null | sed 's/^/     /'
  echo "   当前: $(git rev-parse --abbrev-ref HEAD 2>/dev/null)"
  echo "   版本: $(head -4 Makefile | tr -d '\n' | tr -s ' ')"
  echo "   最近提交:"
  git log -3 --format='     %h %ad %s' --date=short 2>/dev/null
  echo "   mediatek 驱动: $(find drivers/misc/mediatek -type f 2>/dev/null | wc -l) 文件"
  echo "   dandelion/blossom dts:"
  ls arch/arm64/boot/dts/mediatek/ 2>/dev/null | grep -iE 'dandelion|blossom' | head -10 | sed 's/^/     /'
  echo "   defconfig:"
  ls arch/arm64/configs/ 2>/dev/null | head -20 | sed 's/^/     /'
done

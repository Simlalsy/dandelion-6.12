#!/bin/bash
# 分析小米 dandelion 4.19 vendor 内核树的结构与规模
set -u
cd /root/src/dandelion-4.19 || exit 1

echo "=== 内核版本 ==="
head -5 Makefile | tr -d '\n'; echo

echo
echo "=== 顶层目录 ==="
ls -1 | head -30

echo
echo "=== drivers/misc/mediatek 规模 ==="
printf '文件数: %s\n' "$(find drivers/misc/mediatek -type f 2>/dev/null | wc -l)"
printf 'C/H 行数: %s\n' "$(find drivers/misc/mediatek \( -name '*.c' -o -name '*.h' \) -print0 2>/dev/null | xargs -0 cat 2>/dev/null | wc -l)"
printf '代码体积: %s\n' "$(du -sh drivers/misc/mediatek 2>/dev/null | cut -f1)"

echo
echo "=== drivers/misc/mediatek 子目录及其行数 (前 25) ==="
for d in drivers/misc/mediatek/*/; do
  n=$(find "$d" \( -name '*.c' -o -name '*.h' \) -print0 2>/dev/null | xargs -0 cat 2>/dev/null | wc -l)
  echo "$n $(basename "$d")"
done | sort -rn | head -25

echo
echo "=== 全树规模 ==="
printf '总文件数: %s\n' "$(find . -type f -not -path './.git/*' | wc -l)"
printf '总 .c/.h 行数: %s\n' "$(find . -name '*.c' -o -name '*.h' | grep -v '^./.git' | xargs cat 2>/dev/null | wc -l)"

echo
echo "=== 与 6765/6762 相关的 defconfig ==="
ls arch/arm64/configs 2>/dev/null | grep -iE '6765|6762|dandelion|blossom' | head -20

echo
echo "=== 与 dandelion/blossom/6765 相关的 dts ==="
ls arch/arm64/boot/dts/mediatek 2>/dev/null | grep -iE '6765|6762|dandelion|blossom' | head -30

echo
echo "=== Android 私有件是否存在 ==="
for p in drivers/staging/android/ion drivers/staging/android/ashmem.c drivers/staging/android/lowmemorykiller.c \
         fs/sdcardfs drivers/misc/mediatek/m4u drivers/misc/mediatek/sync drivers/misc/mediatek/cmdq \
         drivers/misc/mediatek/mdp drivers/misc/mediatek/disp drivers/misc/mediatek/gpu drivers/misc/mediatek/connectivity \
         drivers/misc/mediatek/video drivers/misc/mediatek/imgsensor drivers/misc/mediatek/audio; do
  if [ -e "$p" ]; then
    printf '%-46s 存在 (%s 文件)\n' "$p" "$(find "$p" -type f 2>/dev/null | wc -l)"
  else
    printf '%-46s -\n' "$p"
  fi
done

echo
echo "=== ION/sync/binder 关键文件 ==="
ls -1 drivers/staging/android 2>/dev/null | head -20

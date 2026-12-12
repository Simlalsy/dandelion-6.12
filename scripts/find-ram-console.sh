#!/bin/bash
# 在原厂 4.19 源码里找 MTK RAM console 的物理地址与写入口
set -u
V=/root/src/dandelion-4.19
cd "$V" || exit 1

echo "=== 1) ram_console 相关源文件 ==="
find drivers -iname '*ram_console*' -o -iname '*ramconsole*' 2>/dev/null | head -10

echo
echo "=== 2) 谁定义了它的地址 ==="
grep -rn 'ram_console' --include=*.c --include=*.h drivers/misc/mediatek/ 2>/dev/null | head -25

echo
echo "=== 3) 在 dts 里找 ram console 节点 ==="
grep -rn -i -e 'ram_console' -e 'ram-console' -e 'ramconsole' arch/arm64/boot/dts/mediatek/ 2>/dev/null | head -10

echo
echo "=== 4) 从反编译的原厂 dtb 里找 ==="
grep -n -i -e 'ram_console' -e 'ram-console' -e 'ramconsole' -e 'last_kmsg' -e 'aee' /mnt/e/dandelion-6.12/out/stock-decompiled.dts | head -20

echo
echo "=== 5) last_kmsg 的地址线索 ==="
grep -rn -i 'last_kmsg\|LAST_KMSG' --include=*.c --include=*.h drivers/misc/mediatek/ 2>/dev/null | head -15

echo
echo "=== 6) pstore / ramoops 在 vendor 里的实现 ==="
ls drivers/misc/mediatek/ | grep -i -e pstore -e aee -e mrdump -e minirdump
find drivers/misc/mediatek -iname '*pstore*' -o -iname '*aee*' 2>/dev/null | head -10

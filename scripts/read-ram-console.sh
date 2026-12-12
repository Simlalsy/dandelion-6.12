#!/bin/bash
# 读 vendor 的 ram_console 实现，找出它把日志写到哪个物理地址
set -u
V=/root/src/dandelion-4.19
F=$V/drivers/misc/mediatek/ram_console/mtk_ram_console.c
H=$V/drivers/misc/mediatek/include/mt-plat/mtk_ram_console.h

echo "=== 头文件里的结构体与地址定义 ==="
sed -n '1,80p' "$H"

echo
echo "=== 地址是怎么来的（fdt / 宏 / 常量）==="
grep -n -E 'ram_console_buffer_addr|_addr\s*=|of_property|fdt|MTK_RAM_CONSOLE_ADDR|CONFIG_MTK_RAM_CONSOLE|memblock|ioremap|__va|phys' "$F" | head -40

echo
echo "=== 关键函数 ==="
grep -n -E '^static|^int|^void|^struct|ram_console_init|ram_console_write' "$F" | head -40

echo
echo "=== Kconfig ==="
cat "$V/drivers/misc/mediatek/ram_console/Kconfig" 2>/dev/null || find "$V/drivers/misc/mediatek" -name Kconfig -exec grep -l RAM_CONSOLE {} \; 2>/dev/null | head -3

echo
echo "=== vendor defconfig 里的 RAM_CONSOLE ==="
grep -i 'RAM_CONSOLE\|AEE\|MRDUMP' "$V/arch/arm64/configs/dandelion_defconfig" | head -10

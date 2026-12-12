#!/bin/bash
# 安装 splash 帧缓冲控制台并编译
set -u
A=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out
P=/mnt/e/dandelion-6.12/patches
cd "$A" || exit 1

echo "=== 1) 拷贝驱动 ==="
cp "$P/splashlog.c" drivers/misc/splashlog.c
ls -l drivers/misc/splashlog.c

echo
echo "=== 2) Kconfig ==="
if ! grep -q 'MTK_SPLASHLOG' drivers/misc/Kconfig; then
  cat >> drivers/misc/Kconfig <<'EOF'

config MTK_SPLASHLOG
	bool "Draw the kernel log on the bootloader splash framebuffer"
	depends on ARCH_MEDIATEK || COMPILE_TEST
	select FONT_SUPPORT
	select FONT_8x16
	help
	  Register an early console that renders the kernel log directly into the
	  scanout buffer the bootloader left behind.  On boards with no reachable
	  serial port this turns the boot logo into a live log.
EOF
fi
grep -n -A2 'config MTK_SPLASHLOG' drivers/misc/Kconfig | head -5

echo
echo "=== 3) Makefile ==="
if ! grep -q 'splashlog' drivers/misc/Makefile; then
  echo 'obj-$(CONFIG_MTK_SPLASHLOG)	+= splashlog.o' >> drivers/misc/Makefile
fi
grep -n 'splashlog' drivers/misc/Makefile

echo
echo "=== 4) 打开配置 ==="
scripts/config --file .config --enable MTK_SPLASHLOG
scripts/config --file .config --enable FONT_SUPPORT
scripts/config --file .config --enable FONT_8x16
make ARCH=arm64 LLVM=1 olddefconfig >/dev/null 2>&1
for k in MTK_SPLASHLOG FONT_SUPPORT FONT_8x16 MTK_RAM_CONSOLE_EARLY; do
  printf '  %-26s %s\n' "$k" "$(grep -E "^CONFIG_${k}=" .config 2>/dev/null || echo 'off')"
done

echo
echo "=== 5) 编译 ==="
make ARCH=arm64 LLVM=1 -j16 Image.gz >/tmp/build-splash.log 2>&1
RC=$?
echo "  rc=$RC"
[ $RC -ne 0 ] && { grep -iE 'error|undefined' /tmp/build-splash.log | head -25; exit 1; }
printf '  Image %.2f MB\n' "$(echo "scale=4;$(stat -c%s arch/arm64/boot/Image)/1048576"|bc)"
cp arch/arm64/boot/Image.gz "$OUT/Image-splash.gz"
echo "  → $OUT/Image-splash.gz"

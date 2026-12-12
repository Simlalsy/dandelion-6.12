#!/bin/bash
# 安装早期 ram console 驱动：加进内核、开配置、给 DTB 加 reserved-memory 节点
set -u
A=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out
P=/mnt/e/dandelion-6.12/patches
cd "$A" || exit 1

echo "=== 1) 拷贝驱动 ==="
cp "$P/mtk_ram_console_early.c" drivers/misc/mtk_ram_console_early.c
ls -l drivers/misc/mtk_ram_console_early.c

echo
echo "=== 2) Kconfig ==="
if ! grep -q 'MTK_RAM_CONSOLE_EARLY' drivers/misc/Kconfig; then
  cat >> drivers/misc/Kconfig <<'EOF'

config MTK_RAM_CONSOLE_EARLY
	bool "Mirror printk into the MediaTek DRAM console area"
	depends on ARCH_MEDIATEK || COMPILE_TEST
	help
	  Register a console very early that writes the kernel log into the
	  MediaTek DRAM console region (0x47C90000, 896 KB on MT6765).  The
	  bootloader copies that region into the expdb partition on the next
	  boot, which is the only log channel available on a device whose
	  kernel wedges before USB or storage comes up.
EOF
fi
grep -n -A3 'config MTK_RAM_CONSOLE_EARLY' drivers/misc/Kconfig

echo
echo "=== 3) Makefile ==="
if ! grep -q 'mtk_ram_console_early' drivers/misc/Makefile; then
  echo 'obj-$(CONFIG_MTK_RAM_CONSOLE_EARLY)	+= mtk_ram_console_early.o' >> drivers/misc/Makefile
fi
grep -n 'mtk_ram_console_early' drivers/misc/Makefile

echo
echo "=== 4) 打开配置 ==="
scripts/config --file .config --enable MTK_RAM_CONSOLE_EARLY
make ARCH=arm64 LLVM=1 olddefconfig >/dev/null 2>&1
grep -E '^CONFIG_MTK_RAM_CONSOLE_EARLY' .config

echo
echo "=== 5) 编译 ==="
make ARCH=arm64 LLVM=1 -j16 Image Image.gz >/tmp/build-ramcon.log 2>&1
RC=$?
echo "  rc=$RC"
[ $RC -ne 0 ] && { tail -30 /tmp/build-ramcon.log; exit 1; }
printf '  Image %.2f MB\n' "$(echo "scale=4;$(stat -c%s arch/arm64/boot/Image)/1048576"|bc)"
cp arch/arm64/boot/Image.gz "$OUT/Image-ramcon.gz"
echo "  → $OUT/Image-ramcon.gz"

echo
echo "=== 6) 给 DTB 加 reserved-memory 节点（0x47C90000 / 0xE0000, no-map）==="
W=/root/src/dtb-ramcon
rm -rf "$W"; mkdir -p "$W"
dtc -I dtb -O dts "$OUT/stock.dtb" -o "$W/in.dts" 2>/dev/null
python3 - "$W/in.dts" "$W/out.dts" <<'PY'
import sys, re
src, dst = sys.argv[1], sys.argv[2]
t = open(src).read()
node = """
\t\tmtk-ram-console@47c90000 {
\t\t\tcompatible = "mtk-ram-console";
\t\t\treg = <0x00 0x47c90000 0x00 0xe0000>;
\t\t\tno-map;
\t\t};
"""
m = re.search(r"\treserved-memory \{\n", t)
if not m:
    print("  !! reserved-memory 节点没找到")
    sys.exit(1)
t = t[:m.end()] + node + t[m.end():]
open(dst, "w").write(t)
print("  已插入节点")
PY
dtc -I dts -O dtb "$W/out.dts" -o "$OUT/stock-ramcon.dtb" 2>&1 | head -5
echo "  → $OUT/stock-ramcon.dtb"
dtc -I dtb -O dts "$OUT/stock-ramcon.dtb" 2>/dev/null | grep -A4 'mtk-ram-console'

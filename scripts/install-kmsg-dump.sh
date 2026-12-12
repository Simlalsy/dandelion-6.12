#!/bin/bash
# 把 mtk_kmsg_dump 驱动装进内核并打开
set -u
A=/root/src/ack-6.12
P=/mnt/e/dandelion-6.12/patches/mtk_kmsg_dump.c
D="$A/drivers/misc"

echo "=== 1) 拷贝驱动 ==="
cp "$P" "$D/mtk_kmsg_dump.c"
sed -i 's/^late_initcall(mtdump_init);/subsys_initcall(mtdump_init);/' "$D/mtk_kmsg_dump.c"
grep -n 'initcall(mtdump_init)' "$D/mtk_kmsg_dump.c"

echo
echo "=== 2) 加进 Kconfig 与 Makefile ==="
if ! grep -q 'MTK_KMSG_DUMP' "$D/Kconfig"; then
python3 - "$D/Kconfig" <<'PY'
import sys
p = sys.argv[1]
s = open(p, encoding='utf-8').read()
entry = '''
config MTK_KMSG_DUMP
	bool "Dump kernel log to a raw block device on panic"
	default n
	help
	  Register a kmsg dumper that writes the whole kernel log buffer to a
	  raw block device (e.g. /dev/mmcblk0p6) from the panic path.  Useful on
	  boards where no serial console is reachable and pstore/ramoops cannot
	  be read back from the next boot.

'''
s = s.rstrip() + '\n' + entry
open(p, 'w', encoding='utf-8').write(s)
print("  Kconfig 已追加")
PY
fi
if ! grep -q 'mtk_kmsg_dump' "$D/Makefile"; then
  echo 'obj-$(CONFIG_MTK_KMSG_DUMP)	+= mtk_kmsg_dump.o' >> "$D/Makefile"
  echo "  Makefile 已追加"
fi
grep -n 'MTK_KMSG_DUMP' "$D/Kconfig" "$D/Makefile" | head -5

echo
echo "=== 3) 打开配置 ==="
cd "$A" || exit 1
scripts/config --file .config --enable MTK_KMSG_DUMP \
  --set-str MTK_KMSG_DUMP_NONE n 2>/dev/null || true
scripts/config --file .config --enable MTK_KMSG_DUMP
make ARCH=arm64 LLVM=1 olddefconfig >/dev/null 2>&1
grep -E '^CONFIG_MTK_KMSG_DUMP' .config || echo "  NOT SET"

echo
echo "=== 4) 编译 ==="
make ARCH=arm64 LLVM=1 -j16 Image.gz >/tmp/build-dump.log 2>&1
RC=$?
echo "  rc=$RC"
if [ $RC -ne 0 ]; then tail -30 /tmp/build-dump.log; exit 1; fi
ls -lh arch/arm64/boot/Image.gz
strings vmlinux 2>/dev/null | grep -c 'mtdump' || true
cp arch/arm64/boot/Image.gz /mnt/e/dandelion-6.12/out/Image.gz
echo "  error: $(grep -c 'Error' /tmp/build-dump.log || true)  warning: $(grep -c 'warning:' /tmp/build-dump.log || true)"

#!/bin/bash
# 在内核入口处（MMU 还没开）往 DRAM 写一个标记，用来回答"内核到底有没有执行"
# 目标地址 0x47C90000 是 LK 保留的 mblock-12-pstore，会被 LK dump 进 expdb 的 SYS_PSTORE_RAW
set -u
A=/root/src/ack-6.12
F=$A/arch/arm64/kernel/head.S
cd "$A" || exit 1

if grep -q 'MTKRCK1' "$F"; then
  echo "== 标记已存在，跳过"
else
  python3 - "$F" <<'PY'
import sys
p = sys.argv[1]
t = open(p).read()

marker = """SYM_CODE_START(primary_entry)
	/*
	 * Bring-up breadcrumb.  The MMU is still off here, so a plain store to a
	 * physical address lands in DRAM.  LK reserves 0x47c90000 (mblock-12-pstore)
	 * and copies it into expdb/SYS_PSTORE_RAW on the next boot, which is the
	 * only way to tell "the kernel never ran" from "the kernel died before it
	 * had a console" on this board.
	 */
	mov	x0, #0x0000
	movk	x0, #0x47c9, lsl #16			// 0x47c90000
	movz	x1, #0x544d				// "MTKRCK1\\0"
	movk	x1, #0x524b, lsl #16
	movk	x1, #0x4b43, lsl #32
	movk	x1, #0x0031, lsl #48
	str	x1, [x0]
	movz	x2, #0x0001
	str	x2, [x0, #8]
"""

old = "SYM_CODE_START(primary_entry)\n"
if old not in t:
    print("  ERROR: primary_entry not found")
    sys.exit(1)

t = t.replace(old, marker, 1)
open(p, "w").write(t)
print("  patched")
PY
fi

echo
echo "=== 核对 ==="
sed -n '84,105p' "$F"

echo
echo "=== 编译 ==="
make ARCH=arm64 LLVM=1 -j16 Image Image.gz >/tmp/build-marker.log 2>&1
RC=$?
echo "  rc=$RC"
[ $RC -ne 0 ] && { tail -30 /tmp/build-marker.log; exit 1; }
printf '  Image %.2f MB\n' "$(echo "scale=4;$(stat -c%s arch/arm64/boot/Image)/1048576"|bc)"
cp arch/arm64/boot/Image.gz /mnt/e/dandelion-6.12/out/Image-marker.gz
echo "  → /mnt/e/dandelion-6.12/out/Image-marker.gz"

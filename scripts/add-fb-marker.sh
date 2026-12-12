#!/bin/bash
# 把入口标记从"写 DRAM"改成"直接往 splash 帧缓冲刷一块白色"
# MMU 还没开，物理直写 0x7EC50000，屏幕上立刻会出现一条白色横带
set -u
A=/root/src/ack-6.12
F=$A/arch/arm64/kernel/head.S
cd "$A" || exit 1

# 先还原上一次的补丁，保证可重复执行
git checkout -- arch/arm64/kernel/head.S 2>/dev/null || true
if grep -q 'MTKRCK1' arch/arm64/kernel/head.S; then
  echo "  ERROR: revert failed, head.S still patched"
  exit 1
fi

python3 - "$F" <<'PY'
import sys, re
p = sys.argv[1]
t = open(p).read()

new = """SYM_CODE_START(primary_entry)
	/*
	 * Bring-up breadcrumb, visible to the naked eye.
	 *
	 * The MMU is still off here, so these are plain physical stores.  LK left
	 * the display controller scanning out 0x7ec50000 (chosen/atag,videolfb,
	 * decoded little-endian), so painting it white shows up immediately as a
	 * band across the top of the panel.  If the band never appears, the kernel
	 * never executed at all -- which is a completely different failure from the
	 * kernel starting and dying before it has a console.
	 *
	 * Also drop a magic into the LK pstore region for the record.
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

	mov	x0, #0x0000
	movk	x0, #0x7ec5, lsl #16			// 0x7ec50000 splash fb
	movz	w3, #0xffff
	movk	w3, #0xffff, lsl #16			// white
	mov	x4, #1600				// 1600 rows
2:	mov	x5, #200				// 200 px wide band
	mov	x6, x0
3:	str	w3, [x6], #4
	subs	x5, x5, #1
	b.ne	3b
	add	x0, x0, #2880				// stride = 720*4
	subs	x4, x4, #1
	b.ne	2b
"""

m = re.search(r"SYM_CODE_START\(primary_entry\)\n(?:.*?\n)*?(?=\tbl\trecord_mmu_state)", t)
if not m:
    print("  ERROR: primary_entry block not found")
    sys.exit(1)

t = t[:m.start()] + new + t[m.end():]
open(p, "w").write(t)
print("  patched")
PY

echo
echo "=== 核对 ==="
sed -n '/SYM_CODE_START(primary_entry)/,/bl	record_mmu_state/p' "$F"

echo
echo "=== 编译 ==="
make ARCH=arm64 LLVM=1 -j16 Image.gz >/tmp/build-fbmark.log 2>&1
RC=$?
echo "  rc=$RC"
[ $RC -ne 0 ] && { grep -iE 'error' /tmp/build-fbmark.log | head -20; exit 1; }
cp arch/arm64/boot/Image.gz /mnt/e/dandelion-6.12/out/Image-fbmark.gz
printf '  → Image-fbmark.gz  %.2f MB\n' "$(echo "scale=4;$(stat -c%s arch/arm64/boot/Image)/1048576"|bc)"

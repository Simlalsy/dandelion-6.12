#!/bin/bash
# 终检：phandle 关系、pinmux 12 根线、mtk-sd 的 uhs pinctrl 状态名
set +e
K=/root/src/ack-6.12
cd $K || exit 1
OUT=/tmp/dandelion.dts

echo "=== A. watchdog 节点（phandle 应为 pwrap resets 引用的那个）==="
grep -n -A6 'reset-controller@10007000' $OUT

echo
echo "=== B. pio 节点 phandle（pmic interrupt-parent 应指向它）==="
grep -n -B2 -A8 'pin-controller@10005000' $OUT | head -20

echo
echo "=== C. pmic 的 interrupts 展开 ==="
sed -n '671,680p' $OUT

echo
echo "=== D. mmc0 pinmux 解码（应有 12 根线，全部 func 1）==="
python3 - <<'EOF'
import re
s=open('/tmp/dandelion.dts').read()
for name in ('mmc0-pins-default','mmc0-pins-uhs'):
    blk=s.split(name,1)[1].split('};',8)
    txt=blk[0]
    vals=re.findall(r'0x([0-9a-f]+)',txt)
    print(name)
    for v in vals:
        n=int(v,16)
        if n>255:
            print('   gpio%d func%d' % (n>>8, n&0xff))
EOF

echo
echo "=== E. mtk-sd 里 uhs pinctrl 状态名 ==="
grep -n 'state_uhs\|pinctrl_lookup_state\|pins_uhs' drivers/mmc/host/mtk-sd.c | head

echo
echo "=== F. RAM 大小核算 ==="
python3 -c "print('base 0x40000000 size 0x%x = %d GiB, end 0x%x' % (0x180000000, 0x180000000>>30, 0x40000000+0x180000000))"

echo
echo "=== G. 顶层 model / compatible ==="
sed -n '1,20p' $OUT

#!/bin/bash
# 给原厂 dtb 加一个 ramoops 保留内存节点（0x47c90000，4MB），
# 让我们的 6.12 内核把 panic 日志写进去；recovery 读的是同一地址，可以直接取证。
set -u
OUT=/mnt/e/dandelion-6.12/out
W=/root/src/dtb-patch
rm -rf "$W"; mkdir -p "$W"
cd "$W" || exit 1

echo "=== 1) 反编译原厂 dtb ==="
dtc -I dtb -O dts -o stock.dts "$OUT/stock.dtb" 2>/dev/null
wc -l stock.dts

echo
echo "=== 2) 看 reserved-memory 节点是否存在 ==="
grep -n 'reserved-memory' stock.dts | head -5 || echo "  (没有 reserved-memory 节点)"

echo
echo "=== 3) 插入 ramoops 节点 ==="
python3 - <<'PY'
import re
p = '/root/src/dtb-patch/stock.dts'
s = open(p, encoding='utf-8').read()

ramoops = '''
		ramoops@47c90000 {
			compatible = "ramoops";
			reg = <0x0 0x47c90000 0x0 0xe0000>;
			record-size = <0x10000>;
			console-size = <0x40000>;
			pmsg-size = <0x10000>;
			no-map;
		};
'''

if 'ramoops@47c90000' in s:
    print("  已存在 ramoops 节点，跳过")
elif re.search(r'\n\treserved-memory\s*\{', s):
    # 在 reserved-memory 花括号后插入
    m = re.search(r'(\n\treserved-memory\s*\{[^{]*\{)', s)
    if m:
        s = s[:m.end()] + ramoops + s[m.end():]
        print("  已插入到现有 reserved-memory 节点")
    else:
        m = re.search(r'(\n\treserved-memory\s*\{)', s)
        s = s[:m.end()] + ramoops + s[m.end():]
        print("  已插入到 reserved-memory 节点开头")
else:
    # 没有 reserved-memory，就在根节点结束前新建一个
    # 找根节点的最后一个顶级节点结尾
    idx = s.rfind('\n};')
    block = '''
	reserved-memory {
		#address-cells = <0x2>;
		#size-cells = <0x2>;
		ranges;
''' + ramoops + '''	};
'''
    s = s[:idx] + block + s[idx:]
    print("  已新建 reserved-memory 节点并插入")

open(p, 'w', encoding='utf-8').write(s)
PY

echo
echo "=== 4) 确认插入结果 ==="
grep -n -A8 'ramoops@47c90000' stock.dts

echo
echo "=== 5) 重新编译 dtb ==="
dtc -I dts -O dtb -o stock-plus-ramoops.dtb stock.dts 2>&1 | head -10
ls -l stock-plus-ramoops.dtb
cp stock-plus-ramoops.dtb "$OUT/stock-plus-ramoops.dtb"
echo "  已拷贝到 $OUT/stock-plus-ramoops.dtb"

echo
echo "=== 6) 反编译验证 ==="
dtc -I dtb -O dts stock-plus-ramoops.dtb 2>/dev/null | grep -A6 'ramoops'

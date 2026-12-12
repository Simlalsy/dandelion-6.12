#!/bin/bash
# 给 6.12 打开 pstore/ramoops（唯一还能拿到的日志通道），并在 dandelion.dts 里声明保留区
set -u
K=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out
cd "$K" || exit 1
export PATH=/root/tc/neutron/bin:$PATH

DTS=arch/arm64/boot/dts/mediatek/dandelion.dts
cp -n "$DTS" /tmp/dandelion.dts.orig

echo "=== 1) dandelion.dts 加 ramoops 保留区 ==="
python3 - "$DTS" <<'PY'
import sys, io
p = sys.argv[1]
s = io.open(p, encoding='utf-8').read()
if 'ramoops' in s:
    print("  已存在，跳过"); sys.exit(0)
old = """	aliases {
		mmc0 = &mmc0;
	};

};"""
new = """	aliases {
		mmc0 = &mmc0;
	};

	reserved-memory {
		#address-cells = <2>;
		#size-cells = <2>;
		ranges;

		ramoops@47c90000 {
			compatible = "ramoops";
			reg = <0 0x47c90000 0 0xe0000>;
			record-size = <0x20000>;
			console-size = <0x60000>;
			pmsg-size = <0x20000>;
			no-map;
		};
	};

};"""
if old not in s:
    print("  !! 没找到锚点，未修改"); sys.exit(1)
io.open(p, 'w', encoding='utf-8').write(s.replace(old, new, 1))
print("  OK: reserved-memory/ramoops@47c90000 已加入")
PY

echo
echo "=== 2) 打开 pstore 相关配置 ==="
scripts/config --enable PSTORE                 || true
scripts/config --enable PSTORE_RAM             || true
scripts/config --enable PSTORE_CONSOLE         || true
scripts/config --enable PSTORE_PMSG            || true
scripts/config --enable PSTORE_DEFAULT_KMSG_BYTES --set-val PSTORE_DEFAULT_KMSG_BYTES 65536 || true
scripts/config --enable PRINTK                     || true
scripts/config --set-val CMDLINE_BOOL y            || true
make ARCH=arm64 LLVM=1 olddefconfig >/tmp/pst-cfg.log 2>&1
echo "  olddefconfig rc=$?"
grep -E '^CONFIG_(PSTORE|PSTORE_)' .config | sort

echo
echo "=== 3) 编译 Image + dtbs ==="
make ARCH=arm64 LLVM=1 -j"$(nproc)" Image dtbs >/tmp/pst-build.log 2>&1
RC=$?
echo "  rc=$RC"
if [ $RC -ne 0 ]; then grep -iE 'error' /tmp/pst-build.log | head -10; exit 1; fi

cp arch/arm64/boot/Image.gz "$OUT/Image-pstore.gz"
cp arch/arm64/boot/dts/mediatek/dandelion.dtb "$OUT/dandelion-pstore.dtb"
ls -l "$OUT/Image-pstore.gz" "$OUT/dandelion-pstore.dtb"

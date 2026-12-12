#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
把 anvil 的 MT6765 SoC dts 改造成 dandelion 的 6.12 版 dts（v1，起机用）。
只在 /root/src/dts-work 里操作，不改内核树。
"""
import os
import re
import shutil
import sys

REF = "/mnt/e/dandelion-6.12/refs/anvil"
WORK = "/root/src/dts-work"

# 需要放进 dts-work/include 的 dt-bindings 头（6.12 缺，从 anvil 取）
HEADERS = {
    "mt6765-pinfunc.h": "include/dt-bindings/pinctrl/mt6765-pinfunc.h",
    "mt6765-msdc.h": "include/dt-bindings/mmc/mt6765-msdc.h",
    "mt6765-larb-port.h": "include/dt-bindings/memory/mt6765-larb-port.h",
    "mt6765-gce.h": "include/dt-bindings/gce/mt6765-gce.h",
    "mt635x-auxadc.h": "include/dt-bindings/iio/mt635x-auxadc.h",
    "mediatek,boot-mode.h": "include/dt-bindings/soc/mediatek,boot-mode.h",
    "mt6765-power.h": "include/dt-bindings/power/mt6765-power.h",
}


def main():
    os.makedirs(WORK, exist_ok=True)
    shutil.copy(f"{REF}/mt6765.dts", f"{WORK}/dandelion.dts")
    shutil.copy(f"{REF}/mt6357.dtsi", f"{WORK}/mt6357.dtsi")

    for src, dst in HEADERS.items():
        path = os.path.join(WORK, dst)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        shutil.copy(os.path.join(REF, src), path)

    text = open(f"{WORK}/dandelion.dts", encoding="utf-8").read()
    orig_len = len(text)

    # 1) 去掉 anvil 板级的尾巴（mt6370/rt9471/trusty/battery_prop/disable-unused）
    tail_marker = '#include "mediatek/cust_mt6765_msdc.dtsi"'
    idx = text.find(tail_marker)
    if idx > 0:
        head = text[:idx]
        tail = '''
#include "mt6357.dtsi"

/*
 * VAUD28 由 PMIC 上电时序监视，关掉可能触发掉电，保持常开。
 */
&mt_pmic_vaud28_ldo_reg {
	regulator-always-on;
};
'''
        text = head + tail
        print("已裁掉 anvil 板级尾巴（mt6370/rt9471/trusty 等）")
    else:
        print("警告：未找到板级尾巴标记，保持原样")

    # 2) model / compatible
    text = text.replace('model = "MT6765";', 'model = "Xiaomi Redmi 9A (dandelion)";')
    text = text.replace('compatible = "mediatek,MT6765";',
                        'compatible = "xiaomi,dandelion", "mediatek,mt6762";')

    # 3) 内存：dandelion 是 6GB 版，DRAM 基址 0x40000000
    text = re.sub(r'(memory\s*\{[^}]*?reg\s*=\s*<[^>]*>;)',
                  'memory {\n\t\tdevice_type = "memory";\n\t\treg = <0 0x40000000 0 0x180000000>;',
                  text, count=1, flags=re.S)

    # 4) bootargs：加串口 earlycon，便于首启抓日志
    def fix_bootargs(m):
        body = m.group(1)
        add = ('console=ttyS0,921600n8 '
               'earlycon=mtk8250,mmio32,0x11002000 '
               'loglevel=8 ignore_loglevel keep_bootcon ')
        return 'bootargs = "' + add + body

    text, n = re.subn(r'bootargs\s*=\s*"([^"]*)"', fix_bootargs, text, count=1)
    print(f"bootargs 已注入串口参数: {n} 处")

    # 5) eMMC 打开（anvil 默认 disabled）
    text = re.sub(r'(mmc0:\s*mmc@11230000\s*\{.*?)status\s*=\s*"disabled";',
                  r'\1status = "okay";', text, count=1, flags=re.S)

    open(f"{WORK}/dandelion.dts", "w", encoding="utf-8").write(text)
    print(f"dandelion.dts 生成完毕：{orig_len} → {len(text)} 字节")


if __name__ == "__main__":
    sys.exit(main())

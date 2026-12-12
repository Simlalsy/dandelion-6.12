#!/bin/bash
set -u
F=/root/src/stock-decompiled.dts
echo "=== 所有含 serial/uart 的节点名 ==="
grep -nE 'serial|uart|apuart' "$F" | head -20
echo
echo "=== 11002000 / 11003000 出现位置 ==="
grep -nE '0x11002000|0x11003000' "$F" | head -10
echo
echo "=== 所有 mmc 节点 ==="
grep -nE '^\s*(mmc|msdc)[0-9]?[:_ ]|msdc@' "$F" | head -20
echo
echo "=== 11230000 出现位置 ==="
grep -nB6 '0x11230000' "$F" | head -30

#!/bin/bash
F=/root/src/ack-6.12/drivers/soc/mediatek/mtk-pmic-wrap.c
echo "=== wrp->rstc 的所有使用 ==="
grep -n 'rstc' "$F"

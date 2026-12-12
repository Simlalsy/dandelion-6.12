#!/bin/bash
set -u
F=/root/src/ack-6.12/arch/arm64/kernel/head.S
echo "=== primary_entry ==="
awk '/SYM_CODE_START\(primary_entry\)/,/^SYM_CODE_END\(primary_entry\)/' "$F" | head -70
echo
echo "=== __primary_switch 之后 / __primary_switched 开头 ==="
awk '/SYM_CODE_START_LOCAL\(__primary_switched\)/,/^SYM_CODE_END\(__primary_switched\)/' "$F" | head -40
echo
echo "=== 文件行号定位 ==="
grep -n 'SYM_CODE_START(primary_entry)\|SYM_CODE_END(primary_entry)\|SYM_CODE_START_LOCAL(__primary_switched)\|__primary_switch:' "$F" | head

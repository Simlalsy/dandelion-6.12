#!/bin/bash
# CONFIG_MTK_CMDQ=m, and `make Image dtbs` does not build modules.
# Build just that one module to prove the GCE port also links as a .ko.
cd /root/src/ack-6.12 || exit 1
echo "=== make drivers/mailbox/mtk-cmdq-mailbox.ko ==="
make ARCH=arm64 LLVM=1 drivers/mailbox/mtk-cmdq-mailbox.ko 2>&1 | tail -12
echo
echo "=== result ==="
ls -l drivers/mailbox/mtk-cmdq-mailbox.ko 2>&1
printf '  mt6765-gce string in .ko: '
grep -qa "mediatek,mt6765-gce" drivers/mailbox/mtk-cmdq-mailbox.ko 2>/dev/null && echo yes || echo no
printf '  gce_plat_mt6765 symbol in .ko: '
nm drivers/mailbox/mtk-cmdq-mailbox.ko 2>/dev/null | grep -w gce_plat_mt6765 | head -1 || echo "(checking)"

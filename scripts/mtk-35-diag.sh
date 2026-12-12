#!/bin/bash
sed -n '1,70p' /mnt/e/dandelion-6.12/notes/mtk-cleanbuild.txt
echo "=========== host tool state ==========="
ls -l /root/src/ack-6.12/arch/arm64/tools/gen-hyprel 2>&1
file /root/src/ack-6.12/arch/arm64/tools/gen-hyprel 2>&1
echo "=========== can we exec in the tree? ==========="
mount | grep -E " / | /root| /tmp" | sed 's/^/  /'
echo "=========== scripts/Makefile.host:110-120 ==========="
sed -n '108,122p' /root/src/ack-6.12/scripts/Makefile.host

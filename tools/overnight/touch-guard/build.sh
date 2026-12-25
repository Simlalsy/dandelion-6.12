#!/usr/bin/env bash
set -euo pipefail
B=/mnt/f/9a/work/overnight/t195-touch-repair-rootfs
SRC=/mnt/f/9a/work/overnight/t192-crash-keyboard-rootfs/t192-crash-keyboard-root.img
RAW="$B/t195-touch-guarded-root.img"
GZ="$RAW.gz"
EXPECTED=ccbdb06e147b189d1d99a442d36676004839f7272bd9f3e586080522422b852f
exec > >(tee "$B/artifacts/build-validation.txt") 2>&1
[ ! -e "$RAW" ] || { echo refusing_overwrite; exit 1; }
sed -i 's/\r$//' "$B/patched/t195-touch-repair.sh" "$B/patched/t195-touch-repair.rc"
echo '=== syntax check'
sh -n "$B/patched/t195-touch-repair.sh"
bash -n "$B/patched/t195-touch-repair.sh"
echo '=== source hashes'
sha256sum "$SRC" "$B/patched/t195-touch-repair.sh" "$B/patched/t195-touch-repair.rc"
[ "$(sha256sum "$SRC" | awk '{print $1}')" = "$EXPECTED" ]
echo '=== copy source read-only to NEW candidate'
cp --reflink=auto "$SRC" "$RAW"
[ "$(sha256sum "$RAW" | awk '{print $1}')" = "$EXPECTED" ]
debugfs -R 'cat /vendor/etc/init/t164-uinput-native.rc' "$SRC" 2>/dev/null
debugfs -R 'stat /vendor/bin/uinputd' "$SRC" 2>/dev/null > "$B/artifacts/inodes/source-uinputd.stat"
debugfs -R 'stat /vendor/bin/t185-ime-default.sh' "$SRC" 2>/dev/null > "$B/artifacts/inodes/source-t185.stat"
debugfs -R 'stat /vendor/bin/ipconfigstore' "$SRC" 2>/dev/null > "$B/artifacts/inodes/source-ipconfigstat"
echo '=== add uniquely named helper only'
debugfs -w -R "write $B/patched/t195-touch-repair.sh /vendor/bin/t195-touch-repair.sh" "$RAW"
debugfs -w -R 'set_inode_field /vendor/bin/t195-touch-repair.sh mode 0100755' "$RAW"
debugfs -w -R 'set_inode_field /vendor/bin/t195-touch-repair.sh uid 0' "$RAW"
debugfs -w -R 'set_inode_field /vendor/bin/t195-touch-repair.sh gid 0' "$RAW"
debugfs -w -R "write $B/patched/t195-touch-repair.rc /vendor/etc/init/t195-touch-repair.rc" "$RAW"
debugfs -w -R 'set_inode_field /vendor/etc/init/t195-touch-repair.rc mode 0100644' "$RAW"
debugfs -w -R 'set_inode_field /vendor/etc/init/t195-touch-repair.rc uid 0' "$RAW"
debugfs -w -R 'set_inode_field /vendor/etc/init/t195-touch-repair.rc gid 0' "$RAW"
echo '=== readback'
debugfs -R "dump -p /vendor/bin/t195-touch-repair.sh $B/artifacts/readback/t195-touch-repair.sh" "$RAW" >/dev/null 2>&1
debugfs -R "dump -p /vendor/etc/init/t195-touch-repair.rc $B/artifacts/readback/t195-touch-repair.rc" "$RAW" >/dev/null 2>&1
cmp "$B/patched/t195-touch-repair.sh" "$B/artifacts/readback/t195-touch-repair.sh"
cmp "$B/patched/t195-touch-repair.rc" "$B/artifacts/readback/t195-touch-repair.rc"
echo readback_identical
debugfs -R 'dump -p /vendor/bin/uinputd /dev/null' "$RAW" >/dev/null 2>&1 || true
debugfs -R 'dump -p /vendor/bin/uinputd /tmp/t195-uinputd-readback' "$RAW" >/dev/null 2>&1
debugfs -R 'dump -p /vendor/bin/t185-ime-default.sh /tmp/t195-t185-readback' "$RAW" >/dev/null 2>&1
debugfs -R 'dump -p /vendor/bin/ipconfigstore /tmp/t195-ipconfig-readback' "$RAW" >/dev/null 2>&1
sha256sum /tmp/t195-uinputd-readback /tmp/t195-t185-readback /tmp/t195-ipconfig-readback
echo '=== fsck read-only'
e2fsck -fn "$RAW" > "$B/artifacts/e2fsck.txt" 2>&1
cat "$B/artifacts/e2fsck.txt"
echo '=== gzip and hashes'
gzip -1 -n -c "$RAW" > "$GZ"
gzip -t "$GZ"
sha256sum "$RAW" "$GZ" | tee "$B/artifacts/SHA256SUMS.txt"
echo "gzip_stream_sha256 $(gzip -dc "$GZ" | sha256sum | awk '{print $1}')"
stat -c '%n %s' "$RAW" "$GZ"

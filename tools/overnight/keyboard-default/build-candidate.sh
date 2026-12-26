#!/usr/bin/env bash
# t185: create a NEW candidate; never opens the t183 source for writing.
set -euo pipefail
BASE=/mnt/f/9a/work/overnight/t185-keyboard-default
SRC=/mnt/f/9a/work/overnight/t183-clean-rootfs/t183-clean-root.img
EXPECTED_SOURCE=cbcae6beae36ef984e239500b8b25c33b2d4ebc07b1527c7d77d0ff913e0b29c
RAW="$BASE/t185-ime-default-root.img"
GZ="$RAW.gz"
LOG="$BASE/artifacts/build-validation.txt"
mkdir -p "$BASE/artifacts/readback" "$BASE/artifacts/inodes"
exec > >(tee "$LOG") 2>&1
[ ! -e "$RAW" ] && [ ! -e "$GZ" ] || { echo 'Refusing to overwrite existing candidate'; exit 1; }
[ "$(sha256sum "$SRC" | awk '{print $1}')" = "$EXPECTED_SOURCE" ] || { echo 'Source hash mismatch'; exit 1; }
echo '=== staged patch hashes'
sha256sum "$BASE/patched/t185-ime-default.rc" "$BASE/patched/t185-ime-default.sh"
echo '=== copying to NEW candidate (source read-only)'
cp --reflink=auto "$SRC" "$RAW"
[ "$(sha256sum "$RAW" | awk '{print $1}')" = "$EXPECTED_SOURCE" ]
echo '=== original inode snapshots (read-only debugfs)'
debugfs -R 'stat /vendor/etc/init/t164cap2fb.rc' "$SRC" 2>/dev/null > "$BASE/artifacts/inodes/source.t164cap2fb.stat"
debugfs -R 'stat /vendor/bin/t164-cap2fb.sh' "$SRC" 2>/dev/null > "$BASE/artifacts/inodes/source.t164-cap2fb.stat"
debugfs -R 'stat /system/priv-app/SettingsProvider/SettingsProvider.apk' "$SRC" 2>/dev/null > "$BASE/artifacts/inodes/source.SettingsProvider.stat"
debugfs -R 'stat /system/framework/framework-res.apk' "$SRC" 2>/dev/null > "$BASE/artifacts/inodes/source.framework-res.stat"
echo '=== adding only two new files'
debugfs -w -R "write $BASE/patched/t185-ime-default.sh /vendor/bin/t185-ime-default.sh" "$RAW"
debugfs -w -R "set_inode_field /vendor/bin/t185-ime-default.sh mode 0100755" "$RAW"
debugfs -w -R "set_inode_field /vendor/bin/t185-ime-default.sh uid 0" "$RAW"
debugfs -w -R "set_inode_field /vendor/bin/t185-ime-default.sh gid 0" "$RAW"
debugfs -w -R "write $BASE/patched/t185-ime-default.rc /vendor/etc/init/t185-ime-default.rc" "$RAW"
debugfs -w -R "set_inode_field /vendor/etc/init/t185-ime-default.rc mode 0100644" "$RAW"
debugfs -w -R "set_inode_field /vendor/etc/init/t185-ime-default.rc uid 0" "$RAW"
debugfs -w -R "set_inode_field /vendor/etc/init/t185-ime-default.rc gid 0" "$RAW"
echo '=== readback and byte comparison'
debugfs -R "dump -p /vendor/bin/t185-ime-default.sh $BASE/artifacts/readback/t185-ime-default.sh" "$RAW" >/dev/null 2>&1
debugfs -R "dump -p /vendor/etc/init/t185-ime-default.rc $BASE/artifacts/readback/t185-ime-default.rc" "$RAW" >/dev/null 2>&1
cmp "$BASE/patched/t185-ime-default.sh" "$BASE/artifacts/readback/t185-ime-default.sh"
cmp "$BASE/patched/t185-ime-default.rc" "$BASE/artifacts/readback/t185-ime-default.rc"
echo 'readback: byte-identical'
echo '=== candidate inode snapshots'
debugfs -R 'stat /vendor/bin/t185-ime-default.sh' "$RAW" 2>/dev/null > "$BASE/artifacts/inodes/candidate.t185-script.stat"
debugfs -R 'stat /vendor/etc/init/t185-ime-default.rc' "$RAW" 2>/dev/null > "$BASE/artifacts/inodes/candidate.t185-rc.stat"
debugfs -R 'stat /vendor/etc/init/t164cap2fb.rc' "$RAW" 2>/dev/null > "$BASE/artifacts/inodes/candidate.t164cap2fb.stat"
debugfs -R 'stat /vendor/bin/t164-cap2fb.sh' "$RAW" 2>/dev/null > "$BASE/artifacts/inodes/candidate.t164-cap2fb.stat"
debugfs -R 'stat /system/priv-app/SettingsProvider/SettingsProvider.apk' "$RAW" 2>/dev/null > "$BASE/artifacts/inodes/candidate.SettingsProvider.stat"
debugfs -R 'stat /system/framework/framework-res.apk' "$RAW" 2>/dev/null > "$BASE/artifacts/inodes/candidate.framework-res.stat"
for x in t164cap2fb t164-cap2fb SettingsProvider framework-res; do
  diff -u "$BASE/artifacts/inodes/source.$x.stat" "$BASE/artifacts/inodes/candidate.$x.stat" || { echo "Inode changed: $x"; exit 1; }
done
echo 'existing t183 relay init/script and both APK inodes: unchanged'
echo '=== read-only filesystem check'
e2fsck -fn "$RAW" > "$BASE/artifacts/e2fsck.txt" 2>&1
cat "$BASE/artifacts/e2fsck.txt"
echo '=== deterministic gzip encode and test'
gzip -6 -n -c "$RAW" > "$GZ"
gzip -t "$GZ"
echo '=== hashes (raw, gzip, decompressed stream, source)'
sha256sum "$RAW" "$GZ" | tee "$BASE/artifacts/SHA256SUMS.txt"
echo "gzip_stream_sha256 $(gzip -dc "$GZ" | sha256sum | awk '{print $1}')"
echo "source_sha256 $(sha256sum "$SRC" | awk '{print $1}')"
echo "raw_size $(stat -c %s "$RAW") gzip_size $(stat -c %s "$GZ")"

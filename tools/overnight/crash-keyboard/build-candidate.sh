#!/usr/bin/env bash
# t192: offline-only combination in a NEW image; existing artifacts are read-only inputs.
set -euo pipefail
BASE=/mnt/f/9a/work/overnight/t192-crash-keyboard-rootfs
T184=/mnt/f/9a/work/overnight/t184-net-rootfs/t184-net-root.img
T185=/mnt/f/9a/work/overnight/t185-keyboard-default/t185-ime-default-root.img
T185_STAGED=/mnt/f/9a/work/overnight/t185-keyboard-default/patched
RAW="$BASE/t192-crash-keyboard-root.img"
GZ="$RAW.gz"
IND="$BASE/artifacts/inodes"
READ="$BASE/artifacts/readback"
ORIG_BIN="$READ/t185-ipconfigstore.original.bin"
PATCHED_BIN="$READ/t184-ipconfigstore.patched.bin"
EXPECTED_T184=6db4bba3cfcc1d230eb0dfbe85eae4aef9a6cb21c8ee35011dc94b2fef95ca41
EXPECTED_T185=d775ae70a6aa2196d22d9c3059b5b7742fb66928ce70f8389c54bfee9b9c072f
EXPECTED_ORIG=762338667e513ae7b09708ff7f9cda68162370ba7f47580a3ca0726c777ceb66
EXPECTED_PATCHED=9ecabfe10a51e4d9e63b927053be3dacb3554fd4412feca841ec7d88a1203114
EXPECTED_RC=4f3f651870485f1baaf4d8b70d021a82927f91f82e1dac495cf4d89f14d8a415
EXPECTED_SH=9bab819b3c15500b1749146266b02d0ee52ab74c2aa3337f4b989d7767e06ab6
EXPECTED_RAW_SIZE=3444244480
OFFSET=$((357841 * 4096))
mkdir -p "$IND" "$READ"
LOG="$BASE/artifacts/build-validation.txt"
exec > >(tee "$LOG") 2>&1
fail() { echo "STOP: $*"; exit 1; }
hash_of() { sha256sum "$1" | awk '{print $1}'; }

[ ! -e "$RAW" ] && [ ! -e "$GZ" ] && [ ! -e "$BASE/REPORT.md" ] || fail 'Refusing to overwrite an existing result'
echo '=== input raw identities (read-only)'
GOT185=$(hash_of "$T185")
GOT184=$(hash_of "$T184")
printf '%s  %s\n' "$GOT185" "$T185"
printf '%s  %s\n' "$GOT184" "$T184"
[ "$GOT185" = "$EXPECTED_T185" ] || fail 't185 raw hash differs'
[ "$GOT184" = "$EXPECTED_T184" ] || fail 't184 raw hash differs'
[ "$(stat -c %s "$T185")" = "$EXPECTED_RAW_SIZE" ] || fail 't185 raw size differs'
[ "$(stat -c %s "$T184")" = "$EXPECTED_RAW_SIZE" ] || fail 't184 raw size differs'

echo '=== t185 target inode / extents / xattrs / embedded binary'
debugfs -R 'stat /vendor/bin/ipconfigstore' "$T185" 2>/dev/null > "$IND/t185-ipconfigstore.stat"
debugfs -R 'blocks /vendor/bin/ipconfigstore' "$T185" 2>/dev/null > "$IND/t185-ipconfigstore.blocks.txt"
debugfs -R 'ea_list /vendor/bin/ipconfigstore' "$T185" 2>/dev/null > "$IND/t185-ipconfigstore.xattrs-raw.txt"
debugfs -R "dump /vendor/bin/ipconfigstore $ORIG_BIN" "$T185" >/dev/null 2>&1
cat "$IND/t185-ipconfigstore.stat"
grep -Fxq 'Inode: 4476   Type: regular    Mode:  0755   Flags: 0x80000' "$IND/t185-ipconfigstore.stat" || fail 'unexpected target inode/type/mode/flags'
grep -Fq 'User:     0   Group:  2000' "$IND/t185-ipconfigstore.stat" || fail 'unexpected target owner/group'
grep -Fq 'Size: 15400' "$IND/t185-ipconfigstore.stat" || fail 'unexpected target size'
grep -Fq 'Links: 1   Blockcount: 32' "$IND/t185-ipconfigstore.stat" || fail 'unexpected target links/blockcount'
grep -Fxq 'EXTENTS:' "$IND/t185-ipconfigstore.stat" || fail 'missing extent heading'
grep -Fxq '(0-3):357841-357844' "$IND/t185-ipconfigstore.stat" || fail 'unexpected extent map'
BLOCKS=$(tr -s '[:space:]' ' ' < "$IND/t185-ipconfigstore.blocks.txt")
BLOCKS=${BLOCKS# }; BLOCKS=${BLOCKS% }
[ "$BLOCKS" = '357841 357842 357843 357844' ] || fail "unexpected allocated blocks: $BLOCKS"
echo "extents verified: (0-3):357841-357844; blocks: $BLOCKS; raw offset $OFFSET ($(printf '0x%x' "$OFFSET"))"
EA=$(cat "$IND/t185-ipconfigstore.xattrs-raw.txt")
[ -z "$EA" ] || fail "unexpected xattrs: $EA"
echo '<debugfs ea_list emitted no attributes for inode 4476>' > "$IND/t185-ipconfigstore.xattrs.txt"
ORIG_SHA=$(hash_of "$ORIG_BIN")
printf '%s  %s\n' "$ORIG_SHA" "$ORIG_BIN"
[ "$(stat -c %s "$ORIG_BIN")" = 15400 ] && [ "$ORIG_SHA" = "$EXPECTED_ORIG" ] || fail 'original binary readback mismatch'

echo '=== extracting the patched binary from t184 via debugfs dump'
debugfs -R "dump /vendor/bin/ipconfigstore $PATCHED_BIN" "$T184" >/dev/null 2>&1
PATCHED_SHA=$(hash_of "$PATCHED_BIN")
printf '%s  %s\n' "$PATCHED_SHA" "$PATCHED_BIN"
[ "$(stat -c %s "$PATCHED_BIN")" = 15400 ] && [ "$PATCHED_SHA" = "$EXPECTED_PATCHED" ] || fail 'patched binary extraction mismatch'
[ "$GOT185" = "$EXPECTED_T185" ] && [ "$(stat -c %s "$T185")" = "$EXPECTED_RAW_SIZE" ] || fail 't185 changed during reads'

echo '=== copying t185 to a NEW raw image (source opened read-only)'
cp --reflink=auto -- "$T185" "$RAW"
RAW_COPY_SHA=$(hash_of "$RAW")
printf '%s  %s\n' "$RAW_COPY_SHA" "$RAW"
[ "$RAW_COPY_SHA" = "$EXPECTED_T185" ] || fail 'new raw copy hash differs'
[ "$(stat -c %s "$RAW")" = "$EXPECTED_RAW_SIZE" ] || fail 'new raw copy size differs'

echo '=== pre-patch snapshots of new raw and raw-extent content at expected offset'
debugfs -R 'stat /vendor/bin/ipconfigstore' "$RAW" 2>/dev/null > "$IND/t192-before-ipconfigstore.stat"
debugfs -R 'blocks /vendor/bin/ipconfigstore' "$RAW" 2>/dev/null > "$IND/t192-before-ipconfigstore.blocks.txt"
debugfs -R 'ea_list /vendor/bin/ipconfigstore' "$RAW" 2>/dev/null > "$IND/t192-before-ipconfigstore.xattrs-raw.txt"
cmp "$IND/t185-ipconfigstore.stat" "$IND/t192-before-ipconfigstore.stat" || fail 'copied target stat differs from t185'
cmp "$IND/t185-ipconfigstore.blocks.txt" "$IND/t192-before-ipconfigstore.blocks.txt" || fail 'copied target blocks differ from t185'
[ ! -s "$IND/t192-before-ipconfigstore.xattrs-raw.txt" ] || fail 'copied target has unexpected xattrs'
for ITEM in 'script:/vendor/bin/t185-ime-default.sh' 'rc:/vendor/etc/init/t185-ime-default.rc'; do
  LABEL=${ITEM%%:*}; PATHNAME=${ITEM#*:}
  debugfs -R "stat $PATHNAME" "$T185" 2>/dev/null > "$IND/t185-source-$LABEL.stat"
  debugfs -R "stat $PATHNAME" "$RAW" 2>/dev/null > "$IND/t192-before-$LABEL.stat"
  cmp "$IND/t185-source-$LABEL.stat" "$IND/t192-before-$LABEL.stat" || fail "copied $LABEL stat differs from t185"
done
RAW_EXTENT="$READ/t185-raw-extent-at-expected-offset.bin"
dd if="$RAW" of="$RAW_EXTENT" bs=1 skip="$OFFSET" count=15400 iflag=fullblock status=none
cmp "$ORIG_BIN" "$RAW_EXTENT" || fail 'raw bytes at expected offset do not match original binary'
echo 'raw extent bytes and debugfs dump are identical to original binary; target before/after source snapshots ready'

echo '=== in-place data overwrite only (no debugfs write, no allocation, no metadata operation)'
dd if="$PATCHED_BIN" of="$RAW" bs=1 seek="$OFFSET" count=15400 conv=notrunc iflag=fullblock status=none
echo "dd wrote 15400 bytes at raw offset $OFFSET ($(printf '0x%x' "$OFFSET")) with conv=notrunc"

echo '=== post-patch metadata, dump readbacks, and untouched t185 files'
debugfs -R 'stat /vendor/bin/ipconfigstore' "$RAW" 2>/dev/null > "$IND/t192-after-ipconfigstore.stat"
debugfs -R 'blocks /vendor/bin/ipconfigstore' "$RAW" 2>/dev/null > "$IND/t192-after-ipconfigstore.blocks.txt"
debugfs -R 'ea_list /vendor/bin/ipconfigstore' "$RAW" 2>/dev/null > "$IND/t192-after-ipconfigstore.xattrs-raw.txt"
cmp "$IND/t192-before-ipconfigstore.stat" "$IND/t192-after-ipconfigstore.stat" || fail 'target inode stat changed'
cmp "$IND/t192-before-ipconfigstore.blocks.txt" "$IND/t192-after-ipconfigstore.blocks.txt" || fail 'target allocated blocks changed'
[ ! -s "$IND/t192-after-ipconfigstore.xattrs-raw.txt" ] || fail 'target xattrs changed'
echo 'ipconfigstore inode stat, extent/block allocation, and empty xattrs: identical before and after'
debugfs -R "dump /vendor/bin/ipconfigstore $READ/t192-ipconfigstore.readback.bin" "$RAW" >/dev/null 2>&1
RB_SHA=$(hash_of "$READ/t192-ipconfigstore.readback.bin")
printf '%s  %s\n' "$RB_SHA" "$READ/t192-ipconfigstore.readback.bin"
[ "$(stat -c %s "$READ/t192-ipconfigstore.readback.bin")" = 15400 ] && [ "$RB_SHA" = "$EXPECTED_PATCHED" ] || fail 'patched binary readback mismatch'
cmp "$PATCHED_BIN" "$READ/t192-ipconfigstore.readback.bin" || fail 'patched readback differs from t184 extraction'
for ITEM in 'script:/vendor/bin/t185-ime-default.sh:t185-ime-default.sh' 'rc:/vendor/etc/init/t185-ime-default.rc:t185-ime-default.rc'; do
  LABEL=$(printf '%s' "$ITEM" | cut -d: -f1); PATHNAME=$(printf '%s' "$ITEM" | cut -d: -f2); FILE=$(printf '%s' "$ITEM" | cut -d: -f3)
  debugfs -R "stat $PATHNAME" "$RAW" 2>/dev/null > "$IND/t192-after-$LABEL.stat"
  cmp "$IND/t192-before-$LABEL.stat" "$IND/t192-after-$LABEL.stat" || fail "t185 $LABEL inode changed"
  cmp "$IND/t185-source-$LABEL.stat" "$IND/t192-after-$LABEL.stat" || fail "t185 $LABEL inode differs from source"
  debugfs -R "dump $PATHNAME $READ/t192-$FILE" "$RAW" >/dev/null 2>&1
  cmp "$T185_STAGED/$FILE" "$READ/t192-$FILE" || fail "t185 $LABEL readback differs from staged bytes"
done
SH_SHA=$(hash_of "$READ/t192-t185-ime-default.sh")
RC_SHA=$(hash_of "$READ/t192-t185-ime-default.rc")
printf '%s  %s\n' "$SH_SHA" "$READ/t192-t185-ime-default.sh"
printf '%s  %s\n' "$RC_SHA" "$READ/t192-t185-ime-default.rc"
[ "$SH_SHA" = "$EXPECTED_SH" ] && [ "$RC_SHA" = "$EXPECTED_RC" ] || fail 't185 script/rc readback hash differs from build record'
echo 't185 script and rc: readable, byte-identical to staged files, inodes identical to untouched t185 source'

echo '=== full raw byte comparison: t185 source versus new t192'
python3 "$BASE/compare_raw.py" "$T185" "$RAW" "$ORIG_BIN" "$PATCHED_BIN" "$BASE/artifacts/raw-diff.txt"

echo '=== read-only filesystem check'
if e2fsck -fn "$RAW" > "$BASE/artifacts/e2fsck.txt" 2>&1; then
  cat "$BASE/artifacts/e2fsck.txt"
  echo 'e2fsck -fn exit 0'
else
  FSCK_RC=$?
  cat "$BASE/artifacts/e2fsck.txt"
  fail "e2fsck -fn exit $FSCK_RC"
fi

echo '=== deterministic gzip level 1 and integrity checks'
gzip -1 -n -c "$RAW" > "$GZ"
gzip -t "$GZ"
echo 'gzip -t exit 0'
RAW_SHA=$(hash_of "$RAW")
GZ_SHA=$(hash_of "$GZ")
[ "$RAW_SHA" != "$EXPECTED_T185" ] || fail 'patched raw unexpectedly equals base hash'
sha256sum "$RAW" "$GZ" | tee "$BASE/artifacts/SHA256SUMS.txt"
STREAM_SHA=$(gzip -dc "$GZ" | sha256sum | awk '{print $1}')
STREAM_BYTES=$(gzip -dc "$GZ" | wc -c)
RAW_SIZE=$(stat -c %s "$RAW")
GZ_SIZE=$(stat -c %s "$GZ")
[ "$STREAM_SHA" = "$RAW_SHA" ] || fail 'decompressed stream hash differs from final raw'
[ "$STREAM_BYTES" -eq "$RAW_SIZE" ] || fail 'decompressed stream length differs from raw'
echo "decompressed_gzip_sha256 $STREAM_SHA"
echo "decompressed_gzip_bytes $STREAM_BYTES"
echo "raw_size $RAW_SIZE gzip_size $GZ_SIZE"
echo '=== final re-hash of both existing raw inputs (read-only)'
FINAL185=$(hash_of "$T185")
FINAL184=$(hash_of "$T184")
printf '%s  %s\n' "$FINAL185" "$T185"
printf '%s  %s\n' "$FINAL184" "$T184"
[ "$FINAL185" = "$EXPECTED_T185" ] || fail 't185 changed'
[ "$FINAL184" = "$EXPECTED_T184" ] || fail 't184 changed'
echo 'BUILD_VALIDATION_OK'

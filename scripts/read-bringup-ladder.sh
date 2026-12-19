#!/system/bin/sh
# Device-side, read-only ladder acquisition for a rooted recovery.
# Usage:
#   sh /cache/read-bringup-ladder.sh pstore
#   sh /cache/read-bringup-ladder.sh memstart       (kprobe diagnostic only)
#   sh /cache/read-bringup-ladder.sh peek q0=@0x...:x64 ... (direct-mapped symbols/RAM only)
# pstore is the supported ladder readback path. The ladder physical region is
# carved out of the vendor kernel's linear map, so computed linear aliases of
# 0x47d60000 read back as zero/fault; kprobe cannot replace the pstore frontend.
# The command never opens a block device or writes persistent storage.

echo '=== identity ==='
uname -a
id
getprop ro.boot.mode
getprop ro.boot.bootreason
getprop ro.skyward.builder
getprop ro.skyward.port

echo '=== pstore old records ==='
if ! grep -q ' /sys/fs/pstore pstore ' /proc/mounts; then
    echo 'pstore is not mounted at /sys/fs/pstore; no conclusion about old records'
    [ "$1" != pstore ] || exit 3
fi
ls -la /sys/fs/pstore 2>&1
for f in /sys/fs/pstore/*; do
    [ -f "$f" ] || continue
    echo "--- $f ($(wc -c < "$f") bytes) ---"
    od -A d -t x1 -N 128 "$f" 2>&1
done

TR=/sys/kernel/tracing
EV=dandelion_peek
MODE="$1"
shift
if [ "$MODE" = pstore ]; then
    echo '=== pstore-only-done ==='
    exit 0
fi
if [ "$MODE" != memstart ] && [ "$MODE" != peek ]; then
    echo "usage: $0 pstore | memstart | peek <fetchargs...>"
    exit 2
fi

echo '=== tracefs setup ==='
if [ ! -d "$TR" ]; then
    TR=/cache/tracing
    mkdir -p "$TR" 2>/dev/null
fi
if ! grep -q " $TR tracefs " /proc/mounts; then
    mkdir -p "$TR" 2>/dev/null
    mount -t tracefs tracefs "$TR" 2>&1 || echo 'MOUNT_FAILED'
fi
grep " $TR " /proc/mounts 2>&1
[ -e "$TR/kprobe_events" ] || { echo 'NO_KPROBE_EVENTS'; exit 3; }

SYM=
for candidate in __arm64_sys_write vfs_write ksys_write __arm64_sys_getpid; do
    if grep -q " $candidate\$" /proc/kallsyms; then
        SYM="$candidate"
        break
    fi
done
if [ -z "$SYM" ]; then
    echo 'NO_WRITE_PROBE_SYMBOL'
    grep -E ' (__arm64_sys_write|vfs_write|ksys_write|__arm64_sys_getpid)$' /proc/kallsyms | head
    exit 4
fi
echo "probe symbol: $SYM"

echo 0 > "$TR/tracing_on" 2>&1
# Remove only a stale event of the same name, never other probes.
echo "-:$EV" >> "$TR/kprobe_events" 2>/dev/null
echo > "$TR/trace" 2>&1

if [ "$MODE" = memstart ]; then
    ARGS="ms=@memstart_addr:x64"
else
    ARGS="$*"
fi

if ! echo "p:$EV $SYM $ARGS" >> "$TR/kprobe_events"; then
    echo 'KPROBE_INSTALL_FAILED'
    cat "$TR/error_log" 2>/dev/null | tail -10
    exit 5
fi
echo 1 > "$TR/events/kprobes/$EV/enable" 2>&1
echo 1 > "$TR/tracing_on" 2>&1
echo x > /dev/null
echo 0 > "$TR/tracing_on" 2>&1
echo 0 > "$TR/events/kprobes/$EV/enable" 2>&1
echo '=== trace result ==='
grep "$EV:" "$TR/trace" | tail -5
echo "-:$EV" >> "$TR/kprobe_events" 2>/dev/null
echo '=== ladder-read-done ==='

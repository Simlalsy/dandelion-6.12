#!/system/bin/sh
# t195: late, idempotent recovery for uinputd's /dev/event0 -> /dev/input/event0 race.
TAG=T195_TOUCH
TARGET=/dev/input/event0
PARKED=/dev/event0
attempt=0
while [ "$attempt" -lt 6 ]; do
    if [ -c "$TARGET" ]; then
        echo "$TAG healthy attempt=$attempt $(ls -l "$TARGET" 2>&1)"
        exit 0
    fi
    if [ -c "$PARKED" ]; then
        echo "$TAG parked_node_found attempt=$attempt $(ls -l "$PARKED" 2>&1)"
        chown 0:1004 "$PARKED"
        chmod 0660 "$PARKED"
        mkdir -p /dev/input
        if mv "$PARKED" "$TARGET"; then
            echo "$TAG moved_parked_node attempt=$attempt $(ls -l "$TARGET" 2>&1)"
        else
            echo "$TAG move_failed attempt=$attempt"
        fi
    elif [ -r /sys/class/input/event0/dev ]; then
        devnum=$(cat /sys/class/input/event0/dev)
        major=${devnum%%:*}
        minor=${devnum#*:}
        echo "$TAG sysfs_event0_found attempt=$attempt dev=$devnum"
        mkdir -p /dev/input
        if mknod "$TARGET" c "$major" "$minor"; then
            chown 0:1004 "$TARGET"
            chmod 0660 "$TARGET"
            echo "$TAG node_created attempt=$attempt $(ls -l "$TARGET" 2>&1)"
        else
            echo "$TAG mknod_failed attempt=$attempt dev=$devnum"
        fi
    fi
    if [ -c "$TARGET" ]; then
        echo "$TAG recovered attempt=$attempt $(ls -l "$TARGET" 2>&1)"
        exit 0
    fi
    attempt=$((attempt + 1))
    sleep 1
done
echo "$TAG unresolved attempts=$attempt"
echo "$TAG diag_dev=$(ls -l /dev/event0 /dev/input /dev/uinput 2>&1)"
echo "$TAG diag_sys=$(ls -l /sys/class/input /sys/class/input/event0/dev 2>&1)"
upid=$(pidof uinputd)
if [ -n "$upid" ]; then
    echo "$TAG diag_proc=$(head -4 /proc/$upid/status 2>&1)"
fi
exit 1

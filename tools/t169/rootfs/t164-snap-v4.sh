#!/system/bin/sh
K=/dev/kmsg
D=/data/local/tmp/t164
emit() { echo "T164: SNAP $*" > "$K"; }
mkdir -p "$D"
emit "V4_START pid=$$"
snap() {
  tag="$1"
  emit "${tag}_BEGIN"
  logcat -b all -d -v threadtime > "$D/logcat-$tag.txt" 2>&1
  {
    echo "date=$(date)"
    for p in sys.boot_completed dev.bootcomplete init.svc.zygote init.svc.zygote_secondary init.svc.surfaceflinger init.svc.vendor.vncserver init.svc.vendor.t164fbrelay init.svc.netd init.svc.vold init.svc.vendor.uinputd ro.hardware.egl ro.hardware.gralloc; do echo "prop $p=$(getprop $p)"; done
    echo '--- interesting processes ---'
    ps -A | grep -E 'system_server|zygote|surfaceflinger|vncserver|fb-relay|launcher|systemui|webview|quickstep|bootanim|\.android|\.google|netd|installd|dex2oat|uinputd|vold'
    echo '--- tcp ---'
    cat /proc/net/tcp
    echo '--- relay log ---'
    tail -45 "$D/relay.log" 2>&1
    echo '--- framebuffer summary ---'
    cat /proc/fb 2>&1
    ls -l /dev/fb0 /dev/graphics/fb0 /dev/uinput /dev/input/event0 2>&1
  } > "$D/status-$tag.txt" 2>&1
  while IFS= read -r line; do emit "$tag $line"; done < "$D/status-$tag.txt"
  dd if=/dev/fb0 of="$D/fb-$tag.raw" bs=4710400 count=1 2>"$D/dd-$tag.txt"
  sha256sum "$D/fb-$tag.raw" >> "$D/dd-$tag.txt" 2>&1
  timeout 12 screencap -p "$D/screen-$tag.png" >> "$D/dd-$tag.txt" 2>&1
  echo "screencap_rc=$?" >> "$D/dd-$tag.txt"
  while IFS= read -r line; do emit "$tag $line"; done < "$D/dd-$tag.txt"
  sync
}
sleep 20
snap t020
sleep 25
snap t045
sleep 60
snap t105
sleep 75
snap t180
sleep 90
snap t270
sleep 90
snap t360
sleep 120
snap t480
emit V4_DONE
sync

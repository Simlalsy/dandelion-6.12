#!/system/bin/sh
D=/data/local/tmp/t164
LOG="$D/cap2fb.log"
mkdir -p "$D"
while true; do
  /system/bin/screencap | /vendor/bin/cap2fb --fb /dev/fb0 --width 720 --height 1600 --stride 2944 --input-order auto 2>"$LOG"
  sleep 0.2
done

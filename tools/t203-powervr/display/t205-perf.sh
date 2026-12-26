#!/system/bin/sh
# T205 lightweight performance sampler: no continuous logcat, no periodic snapshots.
export PATH=/system/bin:/system/xbin:/vendor/bin:$PATH
OUT=/data/local/tmp/t205-perf.txt
exec >"$OUT" 2>&1
echo "T205_START date=$(date) uptime=$(cut -d' ' -f1 /proc/uptime) mono=$(cat /proc/uptime)"
echo "prop fps=$(getprop ro.boot.redroid_fps) width=$(getprop ro.boot.redroid_width) height=$(getprop ro.boot.redroid_height) dpi=$(getprop ro.boot.redroid_dpi)"
echo "prop egl=$(getprop ro.hardware.egl) gralloc=$(getprop ro.hardware.gralloc) vulkan=$(getprop ro.hardware.vulkan) gles=$(getprop ro.opengles.version) sf_fps=$(getprop ro.surface_flinger.max_frame_buffer_acquired_buffers) hwui=$(getprop debug.hwui.renderer) backend=$(getprop debug.renderengine.backend)"
echo "tools $(ls -l /system/bin/input /system/bin/dumpsys /system/bin/top 2>&1 | tr '\n' ' ' | cut -c1-280)"
echo "loadavg $(cat /proc/loadavg)"
echo "mem $(grep -E 'MemTotal|MemAvailable' /proc/meminfo | tr '\n' ' ')"
sleep 10
for pkg in flar2.devcheck ru.andr7e.deviceinfohw.pro com.android.dynsystem; do
  am force-stop "$pkg" >/dev/null 2>&1
done
input keyevent KEYCODE_HOME
sleep 3
echo "PREP pids=$(ps -A -o PID,NAME 2>/dev/null | grep -E 'devcheck|deviceinfo|dynsystem' | tr '\n' ' ')"
echo "CPU_GOV $(for p in /sys/devices/system/cpu/cpufreq/policy*; do echo -n "$(basename $p):$(cat $p/scaling_governor)/$(cat $p/scaling_cur_freq) "; done)"
echo "PRE_RESET uptime=$(cut -d' ' -f1 /proc/uptime)"
dumpsys gfxinfo com.android.launcher3 reset > /data/local/tmp/t205-gfx-reset.txt 2>&1
sleep 1
echo "SWIPES_BEGIN uptime=$(cut -d' ' -f1 /proc/uptime) mono=$(cat /proc/uptime)"
(
  i=0
  while [ "$i" -lt 14 ]; do
    input swipe 360 1320 360 330 160
    sleep 0.05
    i=$((i + 1))
  done
) &
WPID=$!
sleep 1
echo "MEASURE_WINDOW uptime=$(cut -d' ' -f1 /proc/uptime) mono=$(cat /proc/uptime)"
wait "$WPID"
echo "SWIPES_END uptime=$(cut -d' ' -f1 /proc/uptime) mono=$(cat /proc/uptime)"
VP=$(pidof vncserver | awk '{print $1}')
if [ -n "$VP" ]; then
  echo "VNC_THREADS pid=$VP"
  for t in /proc/$VP/task/*; do
    tid=${t##*/}
    echo "TH tid=$tid wchan=$(cat $t/wchan 2>/dev/null) stat=$(cat $t/stat 2>/dev/null)"
  done
  echo "VNC_STACKS"
  for t in /proc/$VP/task/*; do
    tid=${t##*/}
    echo "--- tid=$tid"
    cat $t/stack 2>&1 | head -n 14
  done
fi
timeout 5 dumpsys display > /data/local/tmp/t205-display.txt 2>&1
timeout 5 dumpsys SurfaceFlinger --latency > /data/local/tmp/t205-sf-latency.txt 2>&1
sleep 1
echo "GFXINFO_AFTER uptime=$(cut -d' ' -f1 /proc/uptime)"
timeout 8 dumpsys gfxinfo com.android.launcher3
echo "CPUINFO_AFTER uptime=$(cut -d' ' -f1 /proc/uptime)"
timeout 6 dumpsys cpuinfo
echo "T205_END uptime=$(cut -d' ' -f1 /proc/uptime) mono=$(cat /proc/uptime)"
dd if=/dev/fb0 of=/data/local/tmp/t203-fb.raw bs=2944 count=1600 2>/data/local/tmp/t205-dd.txt
logcat -d -v time 2>/dev/null | grep -E 'T201 fb mirror|T203 asynchronous|deferred zero|capture thread priority|T203 real vendor' | tail -n 20 > /data/local/tmp/t205-mirror-log.txt
sync

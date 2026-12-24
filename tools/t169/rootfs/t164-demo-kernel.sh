#!/system/bin/sh
D=/data/local/tmp/t164
mkdir -p "$D"
sleep 8
am start -W -n com.android.settings/.SubSettings -a android.intent.action.MAIN --es :settings:show_fragment com.android.settings.deviceinfo.firmwareversion.FirmwareVersionSettings > "$D/demo-am-direct.txt" 2>&1
sleep 8
uiautomator dump "$D/demo-ui-direct.xml" > "$D/demo-uiauto-direct.txt" 2>&1
screencap -p "$D/kernel-settings-direct.png"
if ! grep -qi 'Kernel version' "$D/demo-ui-direct.xml" 2>/dev/null; then
  am start -W -a android.settings.DEVICE_INFO_SETTINGS > "$D/demo-am-about.txt" 2>&1
  sleep 8
  uiautomator dump "$D/demo-ui-about.xml" > "$D/demo-uiauto-about.txt" 2>&1
  screencap -p "$D/kernel-settings-about.png"
fi
echo done > "$D/demo-done.txt"

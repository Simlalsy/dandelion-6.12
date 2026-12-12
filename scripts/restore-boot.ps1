param(
  [string]$Image = 'E:\dandelion-6.12\out\boot-backup-current.img'
)
$adb = 'E:\9a\ADB\adb.exe'
if (-not (Test-Path $Image)) { Write-Output "MISSING BACKUP: $Image"; exit 1 }

Write-Output '--- adb devices ---'
& $adb devices -l

Write-Output '--- push backup ---'
& $adb push $Image /cache/boot-restore.img

Write-Output '--- write boot partition ---'
& $adb shell 'dd if=/cache/boot-restore.img of=/dev/block/by-name/boot bs=4096'

Write-Output '--- sync + verify hash ---'
& $adb shell 'sync; sha256sum /dev/block/by-name/boot'
Write-Output 'expected: e0ea4088c6e8042166bdc71c040156e05c37933c736285e2e2b8714c47e10dc4'

Write-Output '--- cleanup ---'
& $adb shell 'rm -f /cache/boot-restore.img'
Write-Output 'DONE. Reboot with: adb reboot'

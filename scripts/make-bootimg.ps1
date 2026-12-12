param(
  [string]$Kernel  = 'E:\dandelion-6.12\out\Image.gz',
  [string]$Dtb     = 'E:\dandelion-6.12\out\dandelion.dtb',
  [string]$Ramdisk = 'E:\dandelion-6.12\out\ramdisk-stock.gz',
  [string]$Out     = 'E:\dandelion-6.12\out\boot-dandelion-612.img',
  [string]$Cmdline = 'bootopt=64S3,32N2,64N2 console=ttyS0,921600n8 earlycon=mtk8250,mmio32,0x11002000 loglevel=8 ignore_loglevel keep_bootcon androidboot.hardware=mt6765 androidboot.init_fatal_reboot_target=recovery androidboot.serialconsole=0 kpti=off cgroup_disable=pressure cgroup.memory=nokmem,nosocket nodebugmon noirqdebug kasan=off log_buf_len=4M printk.devkmsg=on firmware_class.path=/vendor/firmware'
)

$mk = 'E:\9a\ADB\mkbootimg.exe'
$missing = @()
foreach ($p in @($Kernel, $Dtb, $Ramdisk)) {
  if (-not (Test-Path $p)) { $missing += $p }
}
if ($missing.Count -gt 0) {
  Write-Output ("MISSING: " + ($missing -join ', '))
  exit 1
}

& $mk --kernel $Kernel --ramdisk $Ramdisk --dtb $Dtb --base 0x40000000 --kernel_offset 0x00080000 --ramdisk_offset 0x11b00000 --tags_offset 0x07880000 --dtb_offset 0x07880000 --pagesize 2048 --header_version 2 --os_version 17.0.0 --os_patch_level 2026-11 --cmdline $Cmdline -o $Out

if (Test-Path $Out) {
  $len = (Get-Item $Out).Length
  Write-Output ("OK  {0}  {1} MB  (free in 32MB partition: {2} MB)" -f $Out, [math]::Round($len/1MB,2), [math]::Round(32 - $len/1MB,2))
  if ($len -gt 33554432) { Write-Output 'WARN: exceeds 32MB boot partition' }
} else {
  Write-Output 'FAILED'
}

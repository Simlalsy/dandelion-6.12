param(
  [Parameter(Mandatory=$true)][string]$Path,      # relative path under master/ ; '' = root
  [Parameter(Mandatory=$true)][string]$OutName,   # filename to save as
  [string]$Dest = 'E:\9a\kernel\refs\anvil'
)
$ProgressPreference='SilentlyContinue'
$base='https://review.ozobot.com/plugins/gitiles/device/ozobot/anvil-kernel/+/refs/heads/master'
$url = if ([string]::IsNullOrEmpty($Path)) { "$base/?format=TEXT" } else { "$base/$Path" + "?format=TEXT" }
$log = "$Dest\_fetch.log"
function Log($m){ Add-Content -Path $log -Value $m -Encoding UTF8 }

try {
  $r = Invoke-WebRequest -Uri $url -UseBasicParsing -TimeoutSec 60 -UserAgent 'curl/8.5.0' -ErrorAction Stop
} catch {
  $code = $null
  if ($_.Exception.Response) { $code = [int]$_.Exception.Response.StatusCode }
  if (-not $code) { $code = 'ERR' }
  $msg = "MISS|$code|$Path|$($_.Exception.Message)"
  Write-Output $msg; Log $msg; exit 0
}

$raw = $r.Content
# Anubis challenge detection
if ($raw -match '<!doctype html>') {
  $msg = "BLOCKED_HTML|200|$Path|anubis_html"
  Write-Output $msg; Log $msg; exit 0
}
try {
  $bytes = [Convert]::FromBase64String(($raw -replace '\s',''))
} catch {
  $msg = "BAD_B64|200|$Path|$($_.Exception.Message)"
  Write-Output $msg; Log $msg; exit 0
}
if ($bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF) { $bytes = $bytes[3..($bytes.Length-1)] }
try {
  $txt = [Text.Encoding]::UTF8.GetString($bytes)
} catch {
  $txt = [Text.Encoding]::Latin1.GetString($bytes)
}
$full = Join-Path $Dest $OutName
[IO.File]::WriteAllBytes($full, $bytes)
$hash = (Get-FileHash -Algorithm SHA256 -Path $full).Hash.Substring(0,12)
$msg = "OK|$($bytes.Length)|$Path|-> $OutName | sha256:$hash | lines=$((Get-Content $full -ErrorAction SilentlyContinue | Measure-Object -Line).Lines)"
Write-Output $msg; Log $msg

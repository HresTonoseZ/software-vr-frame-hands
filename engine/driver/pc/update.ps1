<#
.SYNOPSIS
  FrameHands' PC driver updater. The driver runs it (hidden) when the Frame asks for another version: after you
  update FrameHands on the headset (About -> Check for updates) or go back to the previous version, the PC follows.

.DESCRIPTION
  Downloads framehands-win64.zip of release v<Version> from FrameHands' GitHub releases (only there), checks it
  against the release's .sha256 and puts its files into this driver folder. Files SteamVR has open (the driver DLL)
  can't be overwritten but can be renamed: they become *.old, which the driver deletes at its next start. VERSION is
  written last, so a cut-off update leaves the folder saying what it really holds. SteamVR uses the new driver from
  its next start, so once the files are in place this restarts SteamVR: closes it the way its own window's close does
  (every SteamVR process is asked to quit) and starts it again through Steam; a Frame that was streaming reconnects
  by itself. If SteamVR doesn't close, the driver's "restart required" prompt stays up instead.
  Progress for the driver (which passes it to the headset's window): update.state, one line: "downloading <v> <percent>",
  "installing <v>", "ready <v>" or "failed <v> <message>". Everything it did: update.log.
#>
param([Parameter(Mandatory)][string]$Version)
$ErrorActionPreference = 'Stop'
$Repo = 'HresTonoseZ/software-vr-frame-hands'
$asset = 'framehands-win64.zip'
$root = Split-Path -Parent $PSCommandPath
$state = Join-Path $root 'update.state'
$logFile = Join-Path $root 'update.log'

# The driver reads it every 2 s: if it has the file open just then, try again a moment later.
function Write-State([string]$s) {
  for ($i = 0; $i -lt 20; $i++) {
    try { [IO.File]::WriteAllText($state, "$s`n"); return } catch { Start-Sleep -Milliseconds 50 }
  }
}
function Write-Log([string]$s) {
  $line = "$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss') $s"
  Add-Content -Encoding UTF8 -Path $logFile -Value $line
}

# Closes SteamVR as its window's close button does, then starts it again (see the top).
function Restart-SteamVR {
  if (-not (Get-Process vrserver -ErrorAction SilentlyContinue)) { return }
  Start-Sleep -Seconds 2  # the driver reads "ready" first
  $monitor = Get-Process vrmonitor -ErrorAction SilentlyContinue | Select-Object -First 1
  if (-not $monitor -or -not $monitor.CloseMainWindow()) {
    Write-Log "could not close SteamVR to restart it; SteamVR asks for a restart instead"
    return
  }
  for ($i = 0; $i -lt 60 -and (Get-Process vrserver -ErrorAction SilentlyContinue); $i++) { Start-Sleep -Milliseconds 500 }
  if (Get-Process vrserver -ErrorAction SilentlyContinue) {
    Write-Log "SteamVR did not close; it asks for a restart instead"
    return
  }
  Start-Sleep -Seconds 3  # SteamVR may be starting again by itself (its own restart)
  if (-not (Get-Process vrserver -ErrorAction SilentlyContinue)) { Start-Process 'steam://rungameid/250820' }
  Write-Log "restarted SteamVR"
}

if ($Version -notmatch '^\d{1,4}\.\d{1,4}\.\d{1,4}$') { Write-State "failed 0.0.0 bad version"; exit 2 }
# Only one updater at a time (the driver checks too).
$mutex = New-Object System.Threading.Mutex($false, 'Local\FrameHandsPcUpdate')
if (-not $mutex.WaitOne(0)) { exit 0 }

$tmp = Join-Path ([IO.Path]::GetTempPath()) "framehands-pc-update-$PID"
try {
  if ((Test-Path $logFile) -and (Get-Item $logFile).Length -gt 200KB) { Remove-Item $logFile }
  Write-Log "update to $Version asked by the Frame"
  Write-State "downloading $Version 0"
  New-Item -ItemType Directory -Force $tmp | Out-Null
  [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
  $url = "https://github.com/$Repo/releases/download/v$Version/$asset"
  $zip = Join-Path $tmp $asset
  try {
    # By hand, for the percentage the headset shows.
    $req = [Net.HttpWebRequest]::Create($url)
    $req.Timeout = 30000
    $req.ReadWriteTimeout = 30000
    $resp = $req.GetResponse()
    $total = $resp.ContentLength
    $in = $resp.GetResponseStream()
    $out = [IO.File]::Create($zip)
    try {
      $buf = New-Object byte[] 65536
      $have = 0L
      $shown = [Diagnostics.Stopwatch]::StartNew()
      while (($n = $in.Read($buf, 0, $buf.Length)) -gt 0) {
        $out.Write($buf, 0, $n)
        $have += $n
        if ($total -gt 0 -and $shown.ElapsedMilliseconds -gt 250) {
          Write-State "downloading $Version $([int]($have * 100 / $total))"
          $shown.Restart()
        }
      }
    } finally { $out.Close(); $in.Close(); $resp.Close() }
    $sum = (Invoke-WebRequest -UseBasicParsing -Uri "$url.sha256").Content
  } catch {
    throw "release v$Version has no PC driver to download ($($_.Exception.Message))"
  }
  Write-State "downloading $Version 100"
  if ($sum -is [byte[]]) { $sum = [Text.Encoding]::ASCII.GetString($sum) }
  $expected = ($sum -split '\s+')[0].ToLower()
  $actual = (Get-FileHash -Algorithm SHA256 $zip).Hash.ToLower()
  if ($expected -ne $actual) { throw "the download is damaged (checksum mismatch)" }

  Expand-Archive -Path $zip -DestinationPath (Join-Path $tmp 'x')
  $src = Join-Path $tmp 'x\framehands'
  if (-not (Test-Path (Join-Path $src 'bin\win64\driver_framehands.dll'))) { throw "the package holds no PC driver" }
  $newVersion = (Get-Content (Join-Path $src 'VERSION') -TotalCount 1).Trim()
  if ($newVersion -ne $Version) { throw "the package is version $newVersion, not $Version" }

  Write-State "installing $Version"
  # Every file but VERSION, then VERSION.
  $files = Get-ChildItem -Recurse -File $src | Where-Object { $_.Name -ne 'VERSION' }
  foreach ($f in $files) {
    $rel = $f.FullName.Substring($src.Length + 1)
    $dst = Join-Path $root $rel
    New-Item -ItemType Directory -Force (Split-Path -Parent $dst) | Out-Null
    try {
      Copy-Item -Force $f.FullName $dst
    } catch {
      # In use (SteamVR has the DLL loaded): move it aside, then put the new one in its place.
      $old = "$dst.old"
      if (Test-Path $old) { Remove-Item -Force $old -ErrorAction SilentlyContinue }
      if (Test-Path $old) { $old = "$dst.$PID.old" }
      Move-Item -Force $dst $old
      Copy-Item -Force $f.FullName $dst
      Write-Log "$rel was in use: the new one is in place, the old one goes at SteamVR's next start"
    }
  }
  Copy-Item -Force (Join-Path $src 'VERSION') (Join-Path $root 'VERSION')
  Write-State "ready $Version"
  Write-Log "done: $Version is installed; SteamVR uses it from its next start"
  Restart-SteamVR
  exit 0
} catch {
  $msg = $_.Exception.Message -replace '[\r\n]+', ' '
  Write-State "failed $Version $msg"
  Write-Log "failed: $msg"
  exit 1
} finally {
  Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
  $mutex.ReleaseMutex()
}

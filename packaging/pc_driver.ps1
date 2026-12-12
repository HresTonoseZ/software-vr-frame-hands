<#
.SYNOPSIS
  Installs, updates or removes FrameHands' PC driver: the SteamVR driver a PC uses to get your hands from the
  Frame's tracker while the Frame streams to it (Steam Link refuses FrameHands' hand devices, so games on the PC get
  the hands from this driver). Used by Install.bat and Uninstall.bat.

.DESCRIPTION
  Install:
    - takes the newest release's framehands-win64.zip (checked against its .sha256), or this checkout's own build
      (build-pc\ or build-win\, made by packaging\package_pc.ps1) or dist\framehands-win64.zip;
    - copies the driver to %LOCALAPPDATA%\FrameHands\pc\framehands and registers it with SteamVR (vrpathreg),
      replacing any older registration of FrameHands' or UmeFrame's driver;
    - allows the hands in through Windows Firewall: inbound UDP 27870 from the local network (asks for
      administrator rights once).
  Nothing runs on its own: SteamVR loads the driver when it starts.
  -Uninstall: removes the registration, the folder (settings included) and the firewall rule.

.EXAMPLE
  .\packaging\pc_driver.ps1
  .\packaging\pc_driver.ps1 -Uninstall
#>
param(
  [switch]$Uninstall,
  [string]$Package = ''
)
$ErrorActionPreference = 'Stop'
$Repo = 'HresTonoseZ/software-vr-frame-hands'
$asset = 'framehands-win64.zip'
$root = Split-Path -Parent $PSScriptRoot
$home_ = Join-Path $env:LOCALAPPDATA 'FrameHands'
$dest = Join-Path $home_ 'pc\framehands'
$ruleName = 'FrameHands: hands from the Steam Frame'
$port = 27870

# ------------------------------------------------------------------ SteamVR

$vrpaths = Join-Path $env:LOCALAPPDATA 'openvr\openvrpaths.vrpath'

function Get-VrPathReg {
  $runtimes = @()
  if (Test-Path $vrpaths) {
    try { $runtimes = @((Get-Content $vrpaths -Raw | ConvertFrom-Json).runtime) } catch { }
  }
  try {
    $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -ErrorAction Stop).SteamPath
    if ($steam) { $runtimes += (Join-Path $steam 'steamapps\common\SteamVR') }
  } catch { }
  foreach ($r in $runtimes) {
    if (-not $r) { continue }
    $exe = Join-Path $r 'bin\win64\vrpathreg.exe'
    if (Test-Path $exe) { return $exe }
  }
  throw 'SteamVR was not found on this PC (no vrpathreg.exe). Install SteamVR from Steam and run this again.'
}

# Registered external drivers that are FrameHands' or UmeFrame's (driver name framehands or fht), or whose folder is
# gone: old copies to take out, so SteamVR loads only the one installed here.
function Get-OldRegistrations {
  if (-not (Test-Path $vrpaths)) { return @() }
  $list = @()
  try { $list = @((Get-Content $vrpaths -Raw | ConvertFrom-Json).external_drivers) } catch { return @() }
  $old = @()
  foreach ($d in $list) {
    if (-not $d) { continue }
    $manifest = Join-Path $d 'driver.vrdrivermanifest'
    $name = ''
    if (Test-Path $manifest) {
      try { $name = (Get-Content $manifest -Raw | ConvertFrom-Json).name } catch { }
    } elseif ((Split-Path -Leaf $d) -in @('framehands', 'fht')) {
      $name = Split-Path -Leaf $d
    }
    if ($name -in @('framehands', 'fht')) { $old += $d }
  }
  return $old
}

function Wait-SteamVrClosed {
  while (Get-Process vrserver -ErrorAction SilentlyContinue) {
    Write-Host 'SteamVR is running: close it (its driver files are in use), then press Enter here (or type s to skip the PC part).'
    $a = Read-Host
    if ($a -and $a.Trim().ToLower().StartsWith('s')) { return $false }
  }
  return $true
}

# ------------------------------------------------------------------ firewall

function Test-FirewallRule {
  $out = & netsh advfirewall firewall show rule name="$ruleName" 2>$null
  return ($LASTEXITCODE -eq 0 -and ($out -match [regex]::Escape($ruleName)))
}

# netsh needs administrator rights: run elevated (one UAC prompt).
function Invoke-Elevated([string]$arguments) {
  try {
    $p = Start-Process netsh -ArgumentList $arguments -Verb RunAs -WindowStyle Hidden -Wait -PassThru
    return $p.ExitCode -eq 0
  } catch {
    return $false
  }
}

function Add-FirewallRule {
  if (Test-FirewallRule) { Write-Host 'Windows Firewall: the rule for the hands is already there.'; return }
  Write-Host "Windows Firewall: allowing the hands in (UDP $port from the local network). Windows asks for administrator rights..."
  $ok = Invoke-Elevated "advfirewall firewall add rule name=`"$ruleName`" dir=in action=allow protocol=UDP localport=$port remoteip=localsubnet profile=any"
  if ($ok -and (Test-FirewallRule)) { Write-Host 'Windows Firewall: done.' }
  else { Write-Host "Windows Firewall: not changed. If the hands don't reach the PC, allow inbound UDP $port yourself." }
  # A block rule for SteamVR's server (an earlier 'Cancel' in Windows' firewall prompt) wins over any allow rule.
  $blocks = & netsh advfirewall firewall show rule name=all dir=in verbose 2>$null | Out-String
  if ($blocks -match '(?s)Action:\s+Block.{0,600}?vrserver\.exe') {
    Write-Host 'Note: Windows Firewall has a rule blocking vrserver.exe (SteamVR). Remove it in Windows Defender Firewall >'
    Write-Host '      Advanced settings > Inbound Rules, or the hands will not arrive.'
  }
}

function Remove-FirewallRule {
  if (-not (Test-FirewallRule)) { return }
  Write-Host 'Windows Firewall: removing the rule for the hands (Windows asks for administrator rights)...'
  if (-not (Invoke-Elevated "advfirewall firewall delete rule name=`"$ruleName`"")) {
    Write-Host "Windows Firewall: could not remove the rule '$ruleName'; remove it by hand if you like."
  }
}

# ------------------------------------------------------------------ package

function Get-DriverFolder {
  if ($Package) { return Expand-Package $Package }
  $dist = Join-Path $root 'dist'
  $zip = Join-Path $dist $asset
  $url = "https://github.com/$Repo/releases/latest/download/$asset"
  Write-Host 'Downloading the PC driver of the newest release...'
  try {
    New-Item -ItemType Directory -Force $dist | Out-Null
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile "$zip.tmp"
    $sum = (Invoke-WebRequest -UseBasicParsing -Uri "$url.sha256").Content
    if ($sum -is [byte[]]) { $sum = [Text.Encoding]::ASCII.GetString($sum) }
    $expected = ($sum -split '\s+')[0].ToLower()
    $actual = (Get-FileHash -Algorithm SHA256 "$zip.tmp").Hash.ToLower()
    if ($expected -ne $actual) { throw 'the download is damaged (checksum mismatch)' }
    Move-Item -Force "$zip.tmp" $zip
    return Expand-Package $zip
  } catch {
    Write-Host "Could not get it ($($_.Exception.Message)); using this folder's own build if there is one."
  }
  Remove-Item "$zip.tmp" -ErrorAction SilentlyContinue
  foreach ($b in 'build-pc', 'build-win') {
    $d = Join-Path $root "$b\driver\framehands"
    if (Test-Path (Join-Path $d 'bin\win64\driver_framehands.dll')) { return $d }
  }
  if (Test-Path $zip) { return Expand-Package $zip }
  throw "No PC driver found. Build it with packaging\package_pc.ps1, or put $asset into dist\."
}

function Expand-Package([string]$zip) {
  $tmp = Join-Path ([IO.Path]::GetTempPath()) "framehands-pc-$PID"
  Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
  Expand-Archive -Path $zip -DestinationPath $tmp
  $d = Join-Path $tmp 'framehands'
  if (-not (Test-Path (Join-Path $d 'bin\win64\driver_framehands.dll'))) { throw "$zip is not a FrameHands PC driver package" }
  return $d
}

# ------------------------------------------------------------------ uninstall

if ($Uninstall) {
  Write-Host 'Removing the FrameHands PC driver...'
  if (-not (Wait-SteamVrClosed)) { Write-Host 'Skipped.'; exit 0 }
  $reg = $null
  try { $reg = Get-VrPathReg } catch { Write-Host $_.Exception.Message }
  if ($reg) {
    $paths = @(Get-OldRegistrations) + @($dest) | Select-Object -Unique
    foreach ($d in $paths) { & $reg removedriver $d | Out-Null }
  }
  Remove-Item -Recurse -Force $home_ -ErrorAction SilentlyContinue
  Remove-FirewallRule
  Write-Host 'The FrameHands PC driver is removed. Restart SteamVR if it is running.'
  exit 0
}

# ------------------------------------------------------------------ install

Write-Host 'Installing the FrameHands PC driver (games on this PC get your hands while the Frame streams to it)...'
$reg = Get-VrPathReg
if (-not (Wait-SteamVrClosed)) { Write-Host 'Skipped the PC part.'; exit 0 }
$src = Get-DriverFolder

# Put the new copy next to the old one and switch over, so a failed copy leaves the old driver in place.
New-Item -ItemType Directory -Force (Split-Path -Parent $dest) | Out-Null
$staging = "$dest.new"
Remove-Item -Recurse -Force $staging -ErrorAction SilentlyContinue
Copy-Item -Recurse $src $staging
Remove-Item -Recurse -Force $dest -ErrorAction SilentlyContinue
Move-Item $staging $dest
if ($src -like "$([IO.Path]::GetTempPath())*") { Remove-Item -Recurse -Force (Split-Path -Parent $src) -ErrorAction SilentlyContinue }
$version = ''
try { $version = (Get-Content (Join-Path $dest 'VERSION') -TotalCount 1).Trim() } catch { }

foreach ($d in Get-OldRegistrations) {
  if ($d -ne $dest) {
    Write-Host "Taking out an older registration: $d"
    & $reg removedriver $d | Out-Null
  }
}
& $reg adddriver $dest | Out-Null
$registered = (Get-OldRegistrations) -contains $dest
if (-not $registered) { throw "SteamVR did not take the driver (vrpathreg adddriver $dest)" }
Write-Host "Driver $version`: $dest (registered with SteamVR). Settings, if you need any: $home_\driver.txt"
Write-Host 'Updates: the PC follows the headset. Update now in the headset window (About) updates this PC first while'
Write-Host 'you stream with hand tracking on; SteamVR then asks to restart to use it.' 

Add-FirewallRule
Write-Host ''
Write-Host 'PC part done. Start SteamVR (or restart it): the hands appear once the Frame streams to this PC with hand tracking on.'
exit 0

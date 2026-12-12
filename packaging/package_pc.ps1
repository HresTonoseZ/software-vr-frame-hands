<#
.SYNOPSIS
  Builds FrameHands' PC part (the SteamVR driver for a PC the Frame streams to) and packages it:
  dist\framehands-win64.zip and its .sha256. Needs Visual Studio (Desktop development with C++), which brings
  CMake; used by GitHub Actions and by hand.
#>
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root 'build-pc'
$dist = Join-Path $root 'dist'

# CMake on PATH, else the one Visual Studio ships.
$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $cmake) {
  $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
  if (Test-Path $vswhere) {
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($vs) {
      $c = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
      if (Test-Path $c) { $cmake = $c }
    }
  }
}
if (-not $cmake) { throw "CMake not found: install Visual Studio with 'Desktop development with C++'." }

# Visual Studio generator (CMake finds the compiler itself), 64-bit, static runtime (one DLL, nothing to install).
& $cmake -S $root -B $build -A x64
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }
& $cmake --build $build --config Release
if ($LASTEXITCODE -ne 0) { throw "Build failed" }

$driver = Join-Path $build 'driver\framehands'
if (-not (Test-Path (Join-Path $driver 'bin\win64\driver_framehands.dll'))) { throw "The build made no driver_framehands.dll" }

New-Item -ItemType Directory -Force $dist | Out-Null
$zip = Join-Path $dist 'framehands-win64.zip'
Remove-Item $zip, "$zip.sha256" -ErrorAction SilentlyContinue
# The zip holds one folder, framehands\ (the complete SteamVR driver folder).
Compress-Archive -Path $driver -DestinationPath $zip
$hash = (Get-FileHash -Algorithm SHA256 $zip).Hash.ToLower()
[IO.File]::WriteAllText("$zip.sha256", "$hash  framehands-win64.zip`n")
Write-Host "package: $zip (+ .sha256)"

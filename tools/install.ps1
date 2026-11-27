# Links the built package (dist\) into the MSFS 2024 Community folder, so a
# rebuild is live on the next sim start. -Uninstall removes the link only;
# landings in the work folder are never touched.
param([switch]$Uninstall)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$pkgName = 'abaza738-ingamepanels-butter'

$cfg = @("$env:APPDATA\Microsoft Flight Simulator 2024\UserCfg.opt",
         "$env:LOCALAPPDATA\Packages\Microsoft.Limitless_8wekyb3d8bbwe\LocalCache\UserCfg.opt") |
  Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $cfg) { throw "MSFS 2024 UserCfg.opt not found" }
$line = Select-String -Path $cfg -Pattern '^InstalledPackagesPath\s+"(.+)"' | Select-Object -First 1
if (-not $line) { throw "InstalledPackagesPath not found in $cfg" }
$community = Join-Path $line.Matches[0].Groups[1].Value 'Community'
$link = Join-Path $community $pkgName

if (Test-Path $link) {
  $item = Get-Item $link -Force
  if (-not ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    throw "$link is a real folder, not a link from this repo. Remove it yourself if it is an old copy."
  }
  $item.Delete()  # removes the junction only, not its target
}
if ($Uninstall) { Write-Host "removed $link"; return }

$target = "$root\dist\$pkgName"
if (-not (Test-Path $target)) { throw "build first: .\tools\build.ps1" }
New-Item -ItemType Junction -Path $link -Target $target | Out-Null
Write-Host "linked $link -> $target"

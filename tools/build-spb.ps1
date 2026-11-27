# Compiles the toolbar panel registration (.spb) and stores it in the package
# sources, where it is committed. Only needed when package\spb\PackageSources
# changes (panel id, url, size, icon). fspackagetool starts the sim in
# packaging mode to do this, so it takes a minute and needs MSFS 2024 installed.
param([string]$Sdk = $env:MSFS2024_SDK)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$pkgName = 'abaza738-ingamepanels-butter'
if (-not $Sdk) {
  $Sdk = (Get-ChildItem "$env:LOCALAPPDATA\MSFS2024SDK-*\MSFS 2024 SDK" -Directory | Sort-Object Name -Descending |
    Select-Object -First 1).FullName
}
$tool = "$Sdk\Tools\bin\fspackagetool.exe"
if (-not (Test-Path $tool)) { throw "fspackagetool not found under $Sdk" }

$proj = "$root\package\spb\butter-spb.xml"
& $tool $proj -nopause -rebuild
if ($LASTEXITCODE) { throw "fspackagetool failed ($LASTEXITCODE); see package\spb\_Temp\_RPTErrors.xml" }

$out = "$root\package\spb\Packages\$pkgName\InGamePanels\$pkgName.spb"
if (-not (Test-Path $out)) { throw "no .spb produced at $out" }
New-Item -ItemType Directory -Force "$root\package\$pkgName\InGamePanels" | Out-Null
Copy-Item $out "$root\package\$pkgName\InGamePanels\$pkgName.spb" -Force
Write-Host "spb: package\$pkgName\InGamePanels\$pkgName.spb"

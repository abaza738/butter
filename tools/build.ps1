# Builds Butter: runs the detector checks natively, compiles the WASM module
# with the MSFS 2024 SDK toolchain, and assembles the package in dist\.
#
#   .\tools\build.ps1                 # test + wasm + package
#   .\tools\build.ps1 -Sdk <path>     # SDK root (folder holding "WASM" and "SimConnect SDK")
#
# SDK: $env:MSFS2024_SDK, else the extracted copy in %LOCALAPPDATA%\MSFS2024SDK-*.
param(
  [string]$Sdk = $env:MSFS2024_SDK,
  [string]$NativeClang
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$pkgName = 'abaza738-ingamepanels-butter'

if (-not $Sdk) {
  $found = Get-ChildItem "$env:LOCALAPPDATA\MSFS2024SDK-*\MSFS 2024 SDK" -Directory -ErrorAction SilentlyContinue |
    Sort-Object Name -Descending | Select-Object -First 1
  if ($found) { $Sdk = $found.FullName }
}
if (-not $Sdk -or -not (Test-Path "$Sdk\WASM\llvm\bin\clang-cl.exe")) {
  throw "MSFS 2024 SDK not found. Set MSFS2024_SDK or pass -Sdk."
}

# Native compiler for the checks: -NativeClang, else clang++ on PATH, else the default LLVM install.
if (-not $NativeClang) {
  $NativeClang = (Get-Command clang++ -ErrorAction SilentlyContinue).Source
  if (-not $NativeClang) {
    $NativeClang = @("$env:ProgramFiles\LLVM\bin\clang++.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
  }
  if (-not $NativeClang) { throw "clang++ not found. Install LLVM or pass -NativeClang." }
}

$build = "$root\build"
New-Item -ItemType Directory -Force $build | Out-Null
$src = "$root\module\src"
$core = @("$src\detector.cpp", "$src\runway.cpp", "$src\record.cpp")

# 1. Detector checks, native.
& $NativeClang -std=c++17 -O2 -Wall -Wextra @core "$root\module\test\test_detector.cpp" -o "$build\test_detector.exe"
if ($LASTEXITCODE) { throw "native test build failed" }
$out = & "$build\test_detector.exe"
if ($LASTEXITCODE) { throw "detector checks failed" }
$out | Select-Object -Last 1
# Panel rendering of the record the C++ writer just produced (needs node).
if (Get-Command node -ErrorAction SilentlyContinue) {
  [IO.File]::WriteAllText("$build\sample.jsonl", ($out | Select-Object -First 1))
  node "$root\tools\check-render.js" "$build\sample.jsonl"
  if ($LASTEXITCODE) { throw "render checks failed" }
}

# 2. WASM module. Flags mirror the SDK's Microsoft.Cpp.MSFS.Common.targets (release).
$llvm = "$Sdk\WASM\llvm\bin"
$sysroot = "$Sdk\WASM\wasi-sysroot"
$cflags = @(
  '--target=wasm32-unknown-wasi', '/std:c++17', '/O2', '/Zc:__cplusplus', '/EHs-c-', '/GR-', '/GS-',
  "/clang:--sysroot=$sysroot", '/clang:-fstack-size-section', '/clang:-mbulk-memory',
  '/clang:-fvisibility=hidden', '/clang:-ffunction-sections', '/clang:-fdata-sections',
  '/clang:-fno-stack-protector', '/clang:-fno-exceptions', '/clang:-fms-extensions',
  '-Werror=return-type', '-Wno-unused-command-line-argument',
  '/D__wasi__', '/D_STRING_H_CPLUSPLUS_98_CONFORMANCE_', '/D_WCHAR_H_CPLUSPLUS_98_CONFORMANCE_',
  '/D_LIBCPP_HAS_NO_THREADS', '/D_WINDLL', '/DNDEBUG',
  "/I$Sdk\WASM\include", "/I$Sdk\SimConnect SDK\include"
)
$objs = @()
foreach ($f in $core + "$src\butter.cpp") {
  $o = "$build\" + [IO.Path]::GetFileNameWithoutExtension($f) + '.o'
  & "$llvm\clang-cl.exe" @cflags /c $f "/Fo$o"
  if ($LASTEXITCODE) { throw "compile failed: $f" }
  $objs += $o
}
$lib = "$sysroot\lib\wasm32-wasi"
$wasm = "$build\butter.wasm"
& "$llvm\wasm-ld.exe" --no-entry --stack-guard-page --allow-undefined --export-dynamic `
  --export malloc --export free --export __wasm_call_ctors --export-table --export mallinfo `
  --export mchunkit_begin --export mchunkit_next --export get_pages_state --export mark_decommit_pages `
  --export GetSimConnectVersion --export GetExtensionVersion --export GetExtensionVersionBuffer `
  --gc-sections -O3 --strip-debug `
  @objs -L $lib -lc++ -lc++abi -lc "$lib\libclang_rt.builtins-wasm32.a" -lc "$Sdk\WASM\WasmVersions\MSFS_WasmVersions.a" `
  -o $wasm
if ($LASTEXITCODE) { throw "link failed" }

# 3. Package: copy sources, add the module, regenerate layout.json (no BOM).
$dist = "$root\dist\$pkgName"
if (Test-Path $dist) { Remove-Item -Recurse -Force $dist }
Copy-Item -Recurse "$root\package\$pkgName" $dist
New-Item -ItemType Directory -Force "$dist\modules" | Out-Null
Copy-Item $wasm "$dist\modules\butter.wasm"

$entries = Get-ChildItem $dist -Recurse -File | Where-Object { $_.Name -notin 'layout.json', 'manifest.json' } |
  Sort-Object FullName | ForEach-Object {
    [ordered]@{
      path = $_.FullName.Substring($dist.Length + 1).Replace('\', '/')
      size = $_.Length
      date = $_.LastWriteTimeUtc.ToFileTimeUtc()
    }
  }
$json = [ordered]@{ content = @($entries) } | ConvertTo-Json -Depth 4
[IO.File]::WriteAllText("$dist\layout.json", $json, (New-Object Text.UTF8Encoding $false))

if (-not (Test-Path "$dist\InGamePanels\$pkgName.spb")) {
  Write-Warning "InGamePanels\$pkgName.spb missing: the toolbar button needs it. Run tools\build-spb.ps1 once."
}
Write-Host "package: $dist"

# Builds Butter, zips the package, tags the commit with the manifest version,
# and publishes a GitHub release with the zip attached (the file for flightsim.to).
#
#   .\tools\release.ps1
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$pkgName = 'abaza738-ingamepanels-butter'
Set-Location $root

$version = (Get-Content "$root\package\$pkgName\manifest.json" -Raw | ConvertFrom-Json).package_version
$tag = "v$version"
if (git -C $root status --porcelain) { throw "Commit your changes first." }
if (git -C $root tag -l $tag) { throw "$tag already exists. Bump package_version in manifest.json." }

& "$PSScriptRoot\build.ps1"

$zip = "$root\build\butter-$tag.zip"
Compress-Archive "$root\dist\$pkgName" $zip -Force

git -C $root tag $tag
git -C $root push origin $tag
if ($LASTEXITCODE) { throw "tag push failed" }
gh release create $tag $zip --title $tag --generate-notes
if ($LASTEXITCODE) { throw "release failed" }
Write-Host "released: $tag ($zip)"

# Butter

Landing monitor for Microsoft Flight Simulator 2024.

## Features

- Records every landing automatically
- Shows touchdown rate and G in a pop-up right after touchdown
- Toolbar panel with the runway, touchdown point, attitude, speeds, wind and bounces
- Full landing history
- Choice of units for vertical speed, speed, distance and weight

## Installation

1. Download the latest release.
2. Unzip it into your Community folder.
3. Keep Butter's button in the toolbar. The pop-up needs it.

## Uninstall

1. Delete `abaza738-ingamepanels-butter` from your Community folder.
2. To also delete your saved landings, delete `%APPDATA%\Microsoft Flight Simulator 2024\WASM\MSFS2020\abaza738-ingamepanels-butter`.

On the Microsoft Store version, that folder is under the sim's `LocalCache` folder instead.

## Data

Landings are saved to:

```
%APPDATA%\Microsoft Flight Simulator 2024\WASM\MSFS2020\abaza738-ingamepanels-butter\work\landings.jsonl
```

On the Microsoft Store version, the `WASM` folder is under the sim's `LocalCache` folder instead.

Units are in the field names (`rate_fpm`, `weight_kg`, ...). Positive values mean:

- `headwind_kt`: wind from ahead
- `crosswind_kt`: wind from the right
- `bank_deg`: right wing down
- `crab_deg`: nose right of track
- `centreline_offset_ft`: right of the centreline

Fields may be added in future versions but won't be renamed.

## Building

Requires the MSFS 2024 SDK (Core) and LLVM. Node.js is optional and adds the panel checks.

```powershell
.\tools\build.ps1     # build to dist\
.\tools\install.ps1   # link dist\ into Community
```

The SDK is found through `MSFS2024_SDK`, `%LOCALAPPDATA%\MSFS2024SDK-*`, or `-Sdk <path>`. Restart the sim after each build.

Run `.\tools\build-spb.ps1` only if you change the panel definition in `package\spb\PackageSources`.

### Releases

1. Bump `package_version` in `manifest.json` and commit.
2. Run `.\tools\release.ps1`.

It builds, zips the package to `build\butter-v<version>.zip`, pushes a `v<version>` tag, and creates a GitHub release with the zip attached. Requires the [GitHub CLI](https://cli.github.com) (`gh auth login`).

## License

MIT

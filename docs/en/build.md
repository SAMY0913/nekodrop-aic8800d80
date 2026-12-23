[简体中文](../build.md) · **English** · [Home](../../README.en.md)

# Build from source

This experimental port is intended for developers. Read the [hardware requirements](../../README.en.md#check-the-hardware-id) and the [recovery guide](recovery.md) first. Use a test PC with a working wired connection and run 64-bit PowerShell 7 as a standard user. You can build the software without taking control of the adapter.

## 1. Set up the build environment

| Tool | Tested configuration |
| --- | --- |
| Windows | Windows 10 x64, build 19045 |
| Rust | 1.100.1, x86_64-pc-windows-msvc, with Cargo |
| Windows build tools | VS Build Tools 2022, MSVC 14.44, Windows SDK 10.0.26100.0 |
| C compiler | Zig 0.14.1, C11 |
| Other tools | Git, CMake, Ninja, Python 3.13, PowerShell 7.2+ |
| Local driver catalog generation | Inf2Cat from the Microsoft WDK, with its matching DLLs and WindowsProtectedFiles.xml |

Start PowerShell 7 from an x64 developer command prompt. Check that the shell can find `rustc`, `cargo`, `cl`, `link`, `rc`, `mt`, `cmake`, `ninja` and `zig`. Use the [official Rust toolchain](https://www.rust-lang.org/tools/install) and the [Microsoft WDK](https://learn.microsoft.com/windows-hardware/drivers/download-the-wdk). If you use VS Code, open the upstream source directory from the same shell so it inherits the environment variables.

## 2. Set up two directories side by side

Start in an empty working directory. Keep the repositories separate and leave the client you currently use untouched.

~~~powershell
git clone https://github.com/SAMY0913/nekodrop-aic8800d80.git
git clone https://github.com/zheznanohana/nekodrop.git upstream
git -C upstream switch --detach b76a14a213b7e0ec2b9244f556be1680fc9c2b76
$src = (Resolve-Path .\upstream).Path
$kit = (Resolve-Path .\nekodrop-aic8800d80).Path
& "$kit\scripts\Prepare-Source.ps1" -Upstream $src
~~~

If you downloaded the source ZIP from the release page, skip the first clone and set `$kit` to the extracted directory containing `README.md`. The preparation script verifies the commit and working tree, checks and applies the [desktop patch](../../patches/nekodrop-aic.patch), then copies the source files for the radio backend, controller and tools. The patch targets the specific upstream commit shown above.

## 3. Build and run offline tests

~~~powershell
Set-Location $src
python -B -m unittest discover -s aicradio/tools
.\dev.ps1 check
.\dev.ps1 test
.\aicradio\build.ps1 -Zig zig.exe
Push-Location rust
cargo build --locked -p nekodrop-gpui
cargo test --locked -p nekodrop-core -p nekodrop-gpui -p nekodrop-win-shell -- aic_ aic:: new_offer_opens_only_once
Pop-Location
~~~

The example uses a development build, which was also used for pre-release checks. If you use a custom Cargo output directory, set `CARGO_TARGET_DIR` to an absolute path. For an optimized build, add `--release` to the Cargo build command and pass `-Profile release` when staging the files below. The radio program has a separate optimization setting in `build.ps1`.

You can stop here if you only want to study the code or run offline tests. The USB inspection tool requires a matching device to be connected.

## 4. Prepare local dependencies

- Locate a trusted installation of the [upstream 3.6.3 preview](https://github.com/zheznanohana/nekodrop/releases/tag/v3.6.3). Its application directory contains `nekodrop-engine.exe`, the protocol host, `modules.json`, `licenses` and the `awdl` subdirectory. Keep all components at the same version. Leave the LAN mode marker file in place even if the original installation only supports LAN transfers on this PC.
- Windows must already recognize the adapter and its vendor driver. The scripts check the INF hash, driver directory and signature for version 6.40.60.312. If the checks fail, stop and investigate. Do not edit the expected hashes. Staging copies the driver locally on your PC for recovery.
- Use the WDK's Inf2Cat to generate a local catalog file. Pass its full path if the tool is outside `PATH`. This build step leaves the system trust stores unchanged.

~~~powershell
Set-Location $src
.\aicradio\build.ps1 -Zig zig.exe -PrepareBinding -Inf2Cat Inf2Cat.exe
$stock = Read-Host 'Absolute path to the upstream application directory containing nekodrop-engine.exe'
$out = Join-Path $env:LOCALAPPDATA 'NekoDrop-AIC-LocalBuild'
& "$kit\scripts\Stage.ps1" -Checkout $src -StockApp $stock -Destination $out -Profile debug
~~~

Choose a new, absolute destination path outside both the upstream checkout and the original application directory. Use a local directory where other standard users have no write access. Use only scripts and programs you have reviewed and built from trusted sources. The staging script builds the controller and checks both modes. If any step fails, do not launch the incomplete build.

## 5. Run with the adapter

Verify that the wired adapter carries the default IPv4 route, the Wi-Fi interface is disconnected and Bluetooth is available. Close other applications using `awdl0` or the same device. Run `nekodrop-aic.exe` from the destination directory as a standard user and follow the [desktop client instructions](../../README.en.md#using-the-desktop-client). The prompt for administrator privileges appears when you click a mode button. The [recovery guide](recovery.md) explains how the driver is switched and restored.

The local deployment directory will contain private settings, vendor components, logs and machine-specific launch paths. Do not commit or share that directory. The source ZIP excludes these files.

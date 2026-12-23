**简体中文** · [English](en/build.md) · [首页](../README.md)

# 从源码构建

这是面向开发者的实验移植。先读[硬件条件](../README.md)和[恢复指南](recovery.md)。建议使用 PowerShell 7 x64，普通用户权限，在有线网络可用的测试机上操作。编译本身不需要接管网卡。

## 1. 环境

| 工具 | 已验证的配置 |
| --- | --- |
| Windows | 10 x64，19045 |
| Rust | 1.100.1，x86_64-pc-windows-msvc，带 Cargo |
| Windows 构建工具 | VS Build Tools 2022，MSVC 14.44，Windows SDK 10.0.26100.0 |
| C 构建 | Zig 0.14.1，C11 |
| 其他 | Git、CMake、Ninja、Python 3.13、PowerShell 7.2+ |
| 本地驱动目录文件 | 微软 WDK 的 Inf2Cat，需配套 DLL 与 WindowsProtectedFiles.xml |

在 x64 开发者终端内打开 PowerShell 7。确认能找到 rustc、cargo、cl、link、rc、mt、cmake、ninja、zig。使用 [Rust 官方工具链](https://www.rust-lang.org/tools/install) 和 [微软 WDK](https://learn.microsoft.com/windows-hardware/drivers/download-the-wdk)。如果用 VS Code，可从已加载这些环境变量的终端打开上游源码目录。

## 2. 准备两个并排的目录

在空工作目录中执行。两个仓库要互相独立，不要把补丁应用到正在使用的客户端。

~~~powershell
git clone https://github.com/SAMY0913/nekodrop-aic8800d80.git
git clone https://github.com/zheznanohana/nekodrop.git upstream
git -C upstream switch --detach b76a14a213b7e0ec2b9244f556be1680fc9c2b76
$src = (Resolve-Path .\upstream).Path
$kit = (Resolve-Path .\nekodrop-aic8800d80).Path
& "$kit\scripts\Prepare-Source.ps1" -Upstream $src
~~~

如果使用发行页的源码 ZIP，跳过第一个 clone，改用解压后包含 README.md 的目录作为 $kit。准备脚本会验证提交号与工作树，检查并应用[桌面补丁](../patches/nekodrop-aic.patch)，然后复制无线后端、控制器和工具源码。补丁不能直接应用于任意版本。

## 3. 编译和离线测试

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

默认示例使用开发构建。若使用 Cargo 自定义输出目录，请将 CARGO_TARGET_DIR 设为绝对路径。正式优化编译可另加 --release，后续打包传 -Profile release。发布前验证使用开发构建。无线程序优化级别由 build.ps1 单独控制。

只需要研究代码或运行离线测试时，到这里即可。USB 工具另需连接相符的硬件。

## 4. 准备本地依赖

- 从[原版 3.6.3 预览版](https://github.com/zheznanohana/nekodrop/releases/tag/v3.6.3)取得可信的已安装程序目录。它含 nekodrop-engine.exe、协议宿主、modules.json、licenses 和 awdl 子目录。不要用别的版本替换其中某一项。即使原版在本机只提供局域网功能，也不要删除它的局域网标记文件。
- 原厂设备必须已经由 Windows 正常识别。脚本核对 6.40.60.312 的 INF 哈希、目录和签名。拒绝匹配时请停下核查，不要手工替换哈希。打包仅在自己的电脑上复制一份驱动以备恢复。
- 运行 WDK 的 Inf2Cat 生成本地目录文件。若工具不在 PATH，请传全路径。构建步骤不会将目录文件加入系统信任。

~~~powershell
Set-Location $src
.\aicradio\build.ps1 -Zig zig.exe -PrepareBinding -Inf2Cat Inf2Cat.exe
$stock = Read-Host '原版程序目录的绝对路径（含 nekodrop-engine.exe）'
$out = Join-Path $env:LOCALAPPDATA 'NekoDrop-AIC-LocalBuild'
& "$kit\scripts\Stage.ps1" -Checkout $src -StockApp $stock -Destination $out -Profile debug
~~~

目标必须是新的绝对路径，不能放在上游目录或原版目录内。请使用本机专属、其他普通用户不可写的目录。只使用你亲自审查、从可信来源构建的脚本和程序。打包脚本会编译控制器并检查两个模式；若任意一步失败，不要运行未完成的目录。

## 5. 真机使用

检查有线网卡正在使用 IPv4 默认路由、无线接口未关联、蓝牙可用。关闭其他占用 awdl0 或同一设备的应用。以普通用户运行目标目录的 nekodrop-aic.exe，按[首页步骤](../README.md#实际怎么用)使用。点击模式按钮才会请求管理员授权，驱动切换和回收流程见[恢复指南](recovery.md)。

本地目录会包含私有配置、原厂组件、日志和本机启动路径，不要提交或转发。源码 ZIP 不包含这些内容。

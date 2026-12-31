[![Switch to English](assets/english.svg)](README.en.md) &nbsp; **简体中文** · [编译指南](docs/build.md) · [实测结果](docs/results.md) · [下载源码](https://github.com/SAMY0913/nekodrop-aic8800d80/releases)

![nekodrop × AIC8800D80 · AirDrop on Windows](assets/header.svg)

# 用 AIC8800D80 USB 网卡在 Windows 上隔空投送

**让一款 USB 无线网卡在 Windows 上收发原生隔空投送。** iPhone 和 iPad 使用系统自带的“隔空投送”，Windows 端使用加了 AIC 无线后端的 [nekodrop](https://github.com/zheznanohana/nekodrop)。在一台 Windows 10 电脑上，四个传输方向都完成过实机测试。


**[v0.2.0](CHANGELOG.md)** · 单击托盘图标即可唤回窗口，在“全部历史”旁点“保存目录”更改收件位置。遇到特定 USB 故障时，程序会尝试重启 Wi-Fi 接口并重连一次。[查看恢复条件与限制](docs/recovery.md)
[硬件核对](#先看硬件-id) · [适配路线](docs/how-it-works.md) · [编译与本地打包](docs/build.md) · [实测和局限](docs/results.md) · [退出与恢复](docs/recovery.md)

> [!IMPORTANT]
> 这是独立实验项目，发布的是源码和补丁。只验证过 **USB 368B:8D81、REV_0100、Wi-Fi 子接口 MI_02**。包装上同样写着“AIC8800D80”或“Wi-Fi 6”的产品可能采用不同的 USB ID、固件或接口布局。上游官方版本没有集成本项目的硬件支持。

> [!WARNING]
> 真机运行需要管理员授权，期间会临时切换 Wi-Fi 子接口的驱动。请保持有线联网，先备份原厂驱动，读完[恢复说明](docs/recovery.md)。仅按中国大陆测试条件设计。请遵守所在地频谱与设备使用规定。请勿关闭驱动签名验证、禁用安全启动或强行匹配别的设备。

## 先看硬件 ID

在设备管理器中找到无线网卡，打开 **属性 → 详细信息 → 硬件 ID**。实测配置如下。

| 项目 | 实测值 |
| --- | --- |
| Windows | Windows 10 x64，内部版本 19045 |
| 无线接口 | `USB\VID_368B&PID_8D81&REV_0100&MI_02` |
| 蓝牙接口 | 同一复合设备的 `MI_00`，由 Windows BTHUSB 管理 |
| 原厂驱动 | AIC 6.40.60.312，服务名 `aicusbwifi` |
| 固件 | LMAC `06090101`，程序还会校验 MAC 和 PHY 版本 |
| 联网方式 | 电脑有线联网，AIC 网卡在开始时处于未连接状态 |
| 苹果端 | 原生隔空投送，不需要安装配套 App |

先用普通用户权限执行以下命令。检查工具只读 USB 描述符，不安装驱动，不保存设备序列号。

```powershell
python -B .\aicradio\tools\inspect_usb.py
python -B -m unittest discover -s .\aicradio\tools
```

若型号、接口或端点不匹配，请停在这一步。检查通过只表示设备布局吻合，实际能否收发还要通过对端确认及文件校验。

## 为什么要写一个无线后端

支持普通 Wi-Fi 和蓝牙，并不能保证网卡可以处理 Apple Wireless Direct Link（AWDL）。这台机器的原厂驱动支持联网，但 Windows 常规接口无法提供 nekodrop 所需的完整无线收发能力。适配工作分成两部分。

1. 用 WinUSB 临时访问指定的 Wi-Fi 子接口，保留蓝牙及复合父设备的原厂绑定。新后端负责设备核验、信道选择、队列和回收。
2. 通过 nekodrop 的 radio_link v3 接口连接原版 `awdld.exe`。由现有引擎处理蓝牙发现、IPv6、Bonjour、收件询问和文件传输。桌面补丁在原生 GPUI 里提供接管、切换和释放按钮。

```mermaid
flowchart LR
    A["iPhone / iPad"] <-->|AWDL| B["AIC8800D80 · MI_02"]
    B <-->|WinUSB| C["AIC 无线后端"]
    C <-->|radio_link v3| D["awdld"]
    D <-->|awdl0 / IPv6| E["nekodrop AirDrop 引擎"]
    E <--> F["GPUI 雷达与收发确认"]
    F --> G["会话控制器"]
    G --> C
```

查看[具体实现和排查顺序](docs/how-it-works.md)，或从[固定上游版本的编译步骤](docs/build.md)开始。

## 实际怎么用

1. 按[构建指南](docs/build.md)生成独立目录，用普通用户运行 `nekodrop-aic.exe`。首次使用建议保留“接收前询问”。
2. 在雷达上方选择 **iPhone · 149** 或 **iPad · 6**。这是两组实测信道预设。系统弹出管理员提示后，核对程序与本机脚本路径，再确认。等待网卡就绪。
3. 从苹果设备发送时，打开“分享 → 隔空投送”，选中电脑窗口显示的名称，在电脑上确认。反向传输时，把苹果设备接收范围设为“所有人，10 分钟”，在电脑雷达里核对设备并选文件。
4. 收发完成后点 **释放网卡**。关闭面板可能只是隐藏到托盘，请确认已经恢复原厂驱动。不要在恢复期间拔卡。

### 哪些结果已经验证

| 方向 | 结果 | 证据 |
| --- | --- | --- |
| iPhone → Windows | 通过 | 原生界面收到实况照片的图片及视频；独立后端还测试过约 80 MB 的视频 |
| Windows → iPhone | 通过 | 原生界面文本送达；独立后端的约 40 MB 视频可播放 |
| iPad → Windows | 通过 | 同一张 14,269,006 字节的 PNG 两次接收，哈希一致 |
| Windows → iPad | 通过 | 独立后端发送测试文本并原样传回，按字节核对。尚未在最终 GPUI 版复测此方向 |

**速度有明显方向差异。** 独立后端实测 iPhone 发往电脑的约 80 MB 视频用时 29～30 秒；电脑发往 iPhone 的约 40 MB 视频用时约 103 秒。iPad 较慢。2 GiB 只做过电脑内部回环验证。测试数据来自不同阶段，不能视为通用性能保证。[详细结果与失败记录](docs/results.md)

## 源码范围与许可

本仓库按 [GPL-2.0-only](LICENSE) 提供。桌面代码的 GPUI 链接例外、原作者与引用来源见 [NOTICE.md](NOTICE.md)。不包含微软或厂商驱动二进制、固件、签名证书、私人文件和原版安装包。本项目与 Apple、AIC 及 nekodrop 上游无隶属关系。

遇到问题请提交操作系统版本、脱敏的硬件 ID、驱动版本、信道、传输方向和失败阶段。请去除设备实例序列号、照片、网络名称、用户路径及账号信息。

[参与贡献](CONTRIBUTING.md) · [行为准则](CODE_OF_CONDUCT.md) · [安全报告](SECURITY.md) · [更新记录](CHANGELOG.md) · [English](README.en.md)

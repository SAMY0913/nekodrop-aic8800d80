# 更新记录 · Changelog

## 0.1.0 — 2026-12-23

首次公开发布，面向 Windows x64 的源码实验版。

- 加入 AIC8800D80 无线后端，限定 368B:8D81 REV_0100 的 Wi-Fi 子接口 MI_02。
- 提供 nekodrop GPUI 定制补丁、信道 149 / 6 切换及退出恢复控制器。
- 整理实机方向、性能限制、离线测试及双语构建文档。公开打包脚本按驱动内容定位原厂包，不沿用开发机的 OEM 编号。
- 已知限制包括 iPad 较慢，电脑发往手机的吞吐较低，旧设备名称可能短暂残留。只发布源码，未提供签名安装器。

### English

First public experimental source release for Windows x64.

- AIC8800D80 radio for the 368B:8D81 REV_0100 Wi-Fi function MI_02.
- GPUI desktop patch, channel 149 and 6 presets, session controller and driver restoration.
- Bilingual guides, hardware measurements and offline tests. Public staging resolves the vendor driver by content instead of a machine-specific OEM slot.
- Known limitations include slow iPad transfers, low PC-to-phone throughput and stale discovery entries. No signed installer is included.

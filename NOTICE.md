# 许可与来源

本项目基于 zheznanohana/nekodrop 的固定提交进行修改，使用 GPL-2.0-only。适用于上游桌面端的 GPUI 链接例外按原范围延伸至本项目对相应桌面代码的修改，不适用于独立的无线后端、驱动或其他程序。请同时保留原作者和第三方声明。微软、AIC、Wintun 等二进制组件需自行取得，不随源码包分发。

# Attribution and licensing

This independent adaptation was prepared by SAMY0913 on 2026-12-23. It includes a new AIC8800D80 radio backend, an on-demand session controller, and changes to the nekodrop desktop client. The patch targets upstream commit [b76a14a213b7e0ec2b9244f556be1680fc9c2b76](https://github.com/zheznanohana/nekodrop/tree/b76a14a213b7e0ec2b9244f556be1680fc9c2b76). Original copyrights and license notices remain with their respective holders.

- [nekodrop](https://github.com/zheznanohana/nekodrop) by zheznanohana and contributors. [Credits](https://github.com/zheznanohana/nekodrop/blob/b76a14a213b7e0ec2b9244f556be1680fc9c2b76/docs/CREDITS.md). The workspace and our modifications use [GPL-2.0-only](LICENSE). We extend the [upstream GPUI linking exception](licenses/GPUI.md) to our changes in the GPUI client and the workspace code incorporated into that client, on the same terms and within the same scope. It does not cover the radio, drivers or separate programs. See the [dependency inventory](licenses/GPUI-dependencies.csv) and [Apache license](licenses/GPUI-LICENSE-APACHE.txt).
- [AIC Semiconductor / Tenda driver source maintained by shenmintao and contributors](https://github.com/shenmintao/aic8800d80/tree/097c6e10d90850a330d8e6926f775b403f767a28/drivers/aic8800/aic8800_fdrv), GPL-2.0-only. Reference for the USB transport, message structures, firmware initialization and device capabilities.
- [winawdl by raph559 and contributors](https://github.com/raph559/winawdl/tree/0db7031589dc2bca03c0893db341176376962047) and [OWL by the Open Wireless Link Project](https://github.com/seemoo-lab/owl/tree/da255a70f221784c836d943dd3f243bc798f223b). The radio uses the upstream MIT-licensed [radio_link.h](https://github.com/zheznanohana/nekodrop/blob/b76a14a213b7e0ec2b9244f556be1680fc9c2b76/radiocommon/include/radio_link.h). The AWDL daemon runs as a separate process.
- [Wintun](https://www.wintun.net/) by WireGuard LLC. Windows, Wintun, AIC and other third-party software are subject to their own terms. Obtain their files separately. This repository does not grant permission to redistribute a locally staged installation.

The source archive does not contain third-party application binaries or firmware. The project is provided without warranty. This is not an official release from nekodrop or Apple.

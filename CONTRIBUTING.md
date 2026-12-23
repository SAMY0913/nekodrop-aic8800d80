# 参与贡献 · Contributing

感谢你帮助验证这款网卡。中文和英文反馈都欢迎。

1. 先读[适配路线](docs/how-it-works.md)和[恢复说明](docs/recovery.md)。使用问题模板提交可复现步骤。安全问题请走[私密报告](SECURITY.md)。
2. 区分设备被识别、收到发现广播、对端实际发现、完成传输和驱动恢复。不要仅凭商品名称或相同 PID 扩大设备匹配。
3. 提交前运行下面的离线检查。修改驱动匹配、传输或恢复逻辑时，说明改动范围、退出保障和未测试的情况。
4. 修改桌面代码时，从固定上游基线生成补丁，包含新增文件。只提交相关代码及文档。若修改构建或使用流程，请同步更新英文文档。
5. 提交即表示你有权按本项目的[许可及适用例外](NOTICE.md)提供这些变更。请遵守[行为准则](CODE_OF_CONDUCT.md)。

~~~powershell
python -B scripts/check.py
python -B -m unittest discover -s aicradio/tools
~~~

## English

Reports and patches in English and Chinese are welcome. Read the [architecture](docs/en/how-it-works.md) and [recovery guide](docs/en/recovery.md) first. Use the issue templates for normal reports and [private reporting](SECURITY.md) for security concerns.

- Distinguish identification, discovery reception, recognition on the other device, actual file delivery and restoration. A product name or shared PID alone cannot establish compatibility.
- Run the offline checks above. Explain what changed, cleanup behavior and any gaps in testing.
- Regenerate desktop patches against the pinned upstream commit, including new files. Keep both sets of documentation in sync. Never submit driver binaries, credentials, personal files or raw logs.
- Contribute only changes you can provide under the [project license and relevant exception](NOTICE.md). Follow the [code of conduct](CODE_OF_CONDUCT.md).

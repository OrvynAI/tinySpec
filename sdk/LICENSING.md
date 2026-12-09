# 许可范围

按项目所有者授权，tinySpec SDK 与官方 hello App 的自有代码采用 MIT：

- `sdk/` 下的模板、最小示例、文档；许可见 `sdk/LICENSE`。导出的最小示例位于 `apps/minimal/`，同样适用MIT。
- `include/runtime_*.h` 公共接口、`support/app/memory.c`。
- `tools/app_builder.py`、`app_pack.py`、`profile.py`、`sdk.py`、`sdk_export.py`、`device.py`、`wire.py`。
- `tools/control.py`、`tools/tinyspec.py`、`tools/tinyspec_host/`主机客户端及生成的同源协议后端；`Docs/HOST_SDK.md`。
- 随 SDK 分发的自有资源生成器 `embed_wifi_portal.py`、`generate_ui_font.py`、`pcf_font.py`、`generate_status_icons.py`、`generate_uv_gauge.py`、`generate_wifi_qr.m`。
- `apps/hello/` 自有 C、头文件、Web、链接脚本、manifest；许可见 `apps/hello/LICENSE`。
- `Docs/SDK.md`、`SDK_API.md`、`RUNTIME_UPDATE.md`、`SDK_THIRD_PARTY.md`、随SDK导出的`Docs/RADIO.md`接口契约，以及随App导出的自有矩阵预览表。

上述范围的自有代码可按 `sdk/LICENSE` 使用。生成资源中包含的第三方字形、图标和数据保持原许可，见 `Docs/SDK_THIRD_PARTY.md`；不能把整个混合资源文件标为纯MIT素材。

此声明不对整个内部工程重新授权，不包含Runtime/IAP实现、内部模型/训练数据、采集数据库或未列出的第三方参考材料。分发SDK工具时保留本声明及MIT全文。

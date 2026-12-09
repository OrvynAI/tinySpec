# 内嵌 UI 字体

8/9/10/11/12px 英文、数字及 ASCII 符号使用 Inter Medium（500），
按原生字号生成 16 级灰度及 RLE 压缩字形，不缩放 12px 字形。
Inter 不含中文；中文保留文泉驿原生 12px 点阵回退，小于 12px 的中文请求也回退为 12px。
Inter 字源： https://github.com/google/fonts/tree/main/ofl/inter ，
文件 `Inter.ttf`，SIL OFL 1.1 许可见 `Inter-OFL.txt`，分发时保留许可。
App 的 text/ui_text/ui_field 小字均走 App 位图路径，支持 8–12px 整数字号；
默认 ASCII 标签为 10px，质量页小字为 12px；固定宽度栏位过长时逐级尝试更小原生字号。
奇数字号最后一次只传一行，避免覆盖下一行。
原 12px WenQuanYi Bitmap Song 点阵仅保留给中文回退，
许可见 `COPYING`。Runtime DISPLAY_TEXT 仍保持原有 6×12 ASCII 点阵。

16/20/24/32px 使用 MiSans Regular。字源为小米官方下载包
https://hyperos.mi.com/font-download/MiSans.zip 中的
`MiSans/ttf/MiSans-Regular.ttf`，许可见 `MiSans-LICENSE.pdf`。
本软件使用 MiSans 字体。字体文件用于本项目生成显示资源，字体权利归原权利人。

安装 Pillow 13.0.0 后，从根目录运行 `python3 tools/generate_ui_font.py`，
生成 App 的 `apps/hello/include/ui_font_assets.h`。PCF 解码器保留在
`tools/pcf_font.py`。中文回退保持原单色字形，其余小字使用 16 级灰度。
Wi-Fi/蓝牙使用独立 Inter 10px 字库，蓝牙 tinySpec 标题为原生 20px；电池数字为 Inter 8px。
生成器同时输出 ui_connection_font.h、ui_battery_font.h。连接页采用打包的 4-bit 灰度覆盖，
电池数字在实际填充色上与高对比前景混色，充电时仍不显示数字。
App 不再调用旧 DISPLAY_TEXT；Runtime 通用接口保持兼容，当前 App 英文数字不走其旧字库。
新增 16/20/24/32px 文案时需同步扩充生成器字符集。
Runtime 原有 ASCII 资源不再由此脚本生成，DISPLAY_TEXT 仍保持 6×12 字框和既有缩放。
设备沿用同步 DISPLAY_BITMAP 两行缓冲和协作停止，无需外置字库或新增 API，
不修改 Flash/RAM 布局。文泉驿正黑归档和许可保留供历史版本追溯。

紫外线页建议参考：
- https://www.who.int/news-room/fact-sheets/detail/ultraviolet-radiation
- https://www.who.int/news-room/questions-and-answers/item/radiation-protecting-against-skin-cancer
- https://www.hko.gov.hk/en/wxinfo/uvinfo/uvinfo.html

以显示到一位小数的估算 UVI 在 3.0 / 6.0 / 8.0 / 11.0 分档。
建议针对传感器当前位置的当前读数，给出立即遮阳、减少直晒、保护裸露皮肤等行动；
不使用全天预报式的午间安排，也不推算个人安全日晒时长。低档提示换到阳光下后
重新查看读数；中等及以上逐步加强防护，极高档提示立即避晒。

充电界面的主电量数字使用 Inter 72px、350 字重原生灰度字形；光带边缘采用 Q8 几何及覆盖率抗锯齿，文字不做整图缩放。

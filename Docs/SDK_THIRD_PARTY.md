# SDK 与官方 App 第三方资源

SDK和App自有代码采用MIT，第三方资源保持原许可；MIT不覆盖第三方字体、图标或数据。

| 资源 | 分发位置 | 保留内容 |
| --- | --- | --- |
| Lucide图标及派生位图 | assets/icons/lucide；App status_icon_assets.h | 上游LICENSE、README和原SVG |
| 文泉驿Bitmap Song 0.9.9字形（原README声明GPL v2及字体嵌入例外） | fonts/wqy-bitmapfont-pcf-0.9.9-0.tar.gz；App ui_font_assets.h 的12px字形 | 原字体源归档（含AUTHORS/README/COPYING）、fonts/COPYING |
| Inter 字形 | fonts/Inter.ttf；App 小字、连接页和电池字形 | fonts/Inter-OFL.txt（SIL OFL 1.1） |
| MiSans字形 | fonts/MiSans-Regular.ttf；App ui_font_assets.h 的较大字形 | 原TTF和MiSans-LICENSE.pdf |
| Colour/CIE派生色度图数据 | App spectrum_display.c | Docs/CRI_DATA_LICENSE.txt及代码中的来源说明 |

字体源与生成器随发行目录提供；正常编译使用冻结的生成头文件，不要求安装字体工具。修改Web后运行 `python3 tools/embed_wifi_portal.py`。生成字体需要Pillow，方法见 fonts/README.md；生成图标用 tools/generate_status_icons.py，UV表用 tools/generate_uv_gauge.py。Wi-Fi二维码生成器为macOS Objective-C工具，正常构建不需要运行。

Runtime以匹配设备的二进制提供，自有SDK/App的MIT授权不自动扩展到Runtime内部模型、驱动、ESP-IDF或其第三方组件。当前发行没有Runtime源码。对外发布前仍应完成Runtime二进制依赖的notice清单核对；候选SDK目录本身不表示已完成该发行审核。

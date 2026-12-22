# 通过 IAP 升级 Runtime

## 使用已发布 SDK/固件包

在新的发行目录执行，无需安装 ESP-IDF 或编译 Runtime：

```sh
python3 -m pip install -r requirements.txt
make verify
make device-info PORT=/dev/cu.usbmodemXXXX
make runtime-install PORT=/dev/cu.usbmodemXXXX
make app-status PORT=/dev/cu.usbmodemXXXX
```

`runtime-install` 按设备真实布局选择当前发行包的 `firmware/legacy/tinyspec_runtime.bin` 或 `firmware/ble-v2/tinyspec_runtime.bin`（旧单布局 SDK 保持原路径），检查 `sdk.json` 和镜像的发行哈希、镜像格式、ESP32-C3目标及容量。设备端先校验 product/board/chip（旧固件不支持产品描述时仍校验 target、启动契约和分区），然后进入 IAP，顺序执行 BEGIN、擦除、写入、提交、验证、启动。USB重枚举按设备序列号重连，歧义时停止；管理命令独占设备，不要同时打开 monitor 或其他控制台。

只更新 Runtime 前缀，不写 App 尾槽、IAP、Bootloader、NVS 或工厂标定分区。API/profile改变不等于启动契约改变；仅当 boot_profile_id 和 Flash布局匹配时允许升级。若不匹配，命令拒绝写入，应按明确的迁移流程处理，不能强行绕过或使用全片擦除。

Runtime升级保留 App 字节及索引，但不保证旧 App 可以继续执行。RAM地址、API及能力变化可能令旧包失效；此时安装同一 SDK 构建的完整 hello：

```sh
make app-install PACKAGE=official PORT=/dev/cu.usbmodemXXXX
make app-start PORT=/dev/cu.usbmodemXXXX
```

设备只有一个 App 槽，安装新包覆盖旧包。Runtime也不是双槽回滚方案。请使用稳定USB供电，写入期间不要拔线。

## 失败后恢复

若 Runtime写入中断，保留在 IAP 或按住用户恢复键启动到 IAP，从同一发行目录重新执行 `make runtime-install PORT=...`。不要把 `factory-install` 或 `iap-flash` 当作普通升级重试。

若已提示提交和验证完成、仅未确认启动，不必重新上传：

```sh
make boot-info PORT=/dev/cu.usbmodemXXXX
make runtime-verify PORT=/dev/cu.usbmodemXXXX
make runtime-start PORT=/dev/cu.usbmodemXXXX
```

后两项要求设备处于 IAP；释放用户键后再尝试启动。若设备已进入 Runtime，直接查询 `device-info` 和 `app-status`。保持升级失败、校验失败与仅启动受阻三种状态的区别。

## 完整工程维护者

工程根目录的 `make runtime-install PORT=...` 会先构建 Runtime，再通过同一 IAP管理协议安装。`make sdk-export` 将新的匹配 Runtime 与 SDK打包供后续发行。普通升级不要使用 IDF输出中的通用 `idf.py flash` 命令。

新boot_profile/分区迁移不属于本升级入口；首次空白设备安装仍使用完整工程 `factory-install`，单独IAP恢复使用 `iap-flash`。

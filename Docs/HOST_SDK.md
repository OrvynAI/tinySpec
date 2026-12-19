# 电脑端设备控制 SDK

设备App通过 `RuntimeApi` 调用硬件服务；电脑端通过 `tinyspec_host` 控制已运行的设备。两者随SDK一起分发。主机工具不要求重新烧录固件，但蓝牙/Wi-Fi业务接口依赖支持它们的官方App；自定义App需要自行提供对应协议。

## 安装与命令

在导出的SDK根目录安装，`ble`为可选依赖：

```sh
python3 -m pip install -e '.[ble]'
tinyspec capabilities --transport ble
tinyspec capabilities --transport wifi
tinyspec capabilities --transport usb
```

也可以不安装Python包，直接 `python3 tools/control.py ...`。在完整内部工程中使用此方式；旧 `tools/tinyspec.py scan/read` 保持兼容，标定控制台仍只用蓝牙，未增加USB入口或回退。

Runtime API 1.49 及 hello v126 支持三端公共命令。USB、Wi-Fi（设备热点或局域网）、BLE 使用相同的 CLI 子命令和参数。链路发现方式分别为 USB 枚举、设备 IP 或 DNS-SD、BLE 广播。运行公共查询前需先启用相应的无线连接页。

| 操作 | CLI |
| --- | --- |
| 设备、主板、启动、App | `info`、`board`、`boot`、`app status/start/stop` |
| 采集与诊断 | `read`、`stream`、`live`、`waveform`、`backlight`、`flash read/start/stop/reset/configure` |
| 持久设置 | `settings get/set/reset` |
| 配网 | `network status/scan/scan-results/save/connect/restore/forget` |
| 自主记录 | `recorder status/configure/read/start` |
| App 安装 | `update app --package hello.xapp` |
| 原始公共操作 | `command --op 0x66`，可选 `--hex` 指定二进制参数 |

```sh
tinyspec network save --transport usb --ssid 'My Wi-Fi'
tinyspec network restore --transport usb
tinyspec network status --transport usb
tinyspec settings set --transport wifi --host 192.168.4.1 --json-file changes.json
tinyspec recorder read --transport ble --device DEVICE_ADDRESS --batch 0 --row 0
tinyspec update app --transport wifi --host 192.168.4.1 --package hello.xapp
```

`network save` 只保存。`network connect` 先保存，再请求连接（API 1.52 优先尝试最近保存的网络，失败后尝试其他已保存网络）。最多保存三组，同名更新，新增第四组前需在设备网页删除一组；`network forget` 清除全部凭据。通过不回显的提示输入密码，或用 `--password-env VARIABLE_NAME` 从环境读取。用 `network status` 分别检查 `saved`、`connected` 和 `has_ip`。设备 HTTP 使用明文传输。BLE 请求切换到 Wi-Fi 后会断开，可改用 USB 或新 Wi-Fi 地址查看结果。

`changes.json` 例如 `{"manual_permille":500,"backlight_auto":0}`。客户端先读取设置，再把合并后的完整记录交给 Runtime 校验和保存。记录下载用 `next_batch`、`next_row` 和 `done` 翻页，配置间隔为 5–86400 秒、每批 1–8 条。自主记录启动要求电池供电并拔除 Type-C，随后关闭无线。

Python 端 `UsbClient.command(op, payload)`、`WifiClient.command(op, payload)` 和异步 `BleClient.command(op, payload)` 使用相同参数和返回数据。状态码和参数定义见 [Runtime SDK API](SDK_API.md)。

## USB更新和恢复

安装主机Python包不会自动选择固件包。通过 `--release` 或 `TINYSPEC_SDK` 指定完整发行目录；在未安装包、直接从SDK执行 tools/control.py 时可以自动找到该目录。

```sh
tinyspec update runtime --transport usb --port /dev/cu.usbmodemXXXX --release /path/to/sdk
tinyspec update app --transport usb --port /dev/cu.usbmodemXXXX --release /path/to/sdk
# 安装自己构建的App
tinyspec update app --transport usb --port /dev/cu.usbmodemXXXX --release /path/to/sdk --package /path/to/custom.xapp
tinyspec app start --transport usb --port /dev/cu.usbmodemXXXX
```

Runtime更新复用原有SDK的哈希、镜像、设备契约检查和IAP事务，不提供原始Flash地址写入。只写Runtime前缀，保留App尾槽；启动后核对API/RAM。App更新仍需协作停止旧App；安装后不会额外启动。故障恢复可使用 `tinyspec iap verify/start --transport usb ...`，两者要求已处于IAP；详见 [Runtime升级](RUNTIME_UPDATE.md)。

## Python调用

```python
import asyncio
from tinyspec_host import BleClient, WifiClient, UsbClient

async def acquire():
    async with BleClient(device="DEVICE_ADDRESS", timeout=10) as meter:
        sample = await meter.read("spectral")
        async for sample in meter.stream("color", count=10):
            print(sample)
asyncio.run(acquire())

wifi = WifiClient("192.168.4.1", timeout=5)
sample = wifi.read("spectral")
snapshot = wifi.live()
wifi.set_settings({"manual_permille":500})

with UsbClient(port="/dev/cu.usbmodemXXXX") as usb:
    print(usb.info())
    print(usb.app_status())
# 更新由安装器独占USB；先验证本地发行目录，随后自行打开/关闭连接
UsbClient(port="/dev/cu.usbmodemXXXX", release="/path/to/sdk").update("runtime")
```

Wi-Fi和USB接口为同步调用；BLE为异步调用。USB客户端同一时间只做一个操作，使用context manager或close释放串口锁；升级进度走stderr或构造参数progress指定的文件流。BLE单连接请求串行化；读取遇到断线最多重连一次到相同地址，控制命令不重放。Wi-Fi只有GET传输失败可以重试一次，POST（包括记录读取）均不重试；拒绝HTTP重定向且不使用系统HTTP代理。USB继续使用现有管理协议的超时与身份重连规则。

## 输出与数据语义

命令成功退出0，错误退出1，Ctrl-C退出130。stdout为JSON Lines，进度和诊断为stderr。统一传感器记录为 `type=tinyspec.sensor, version=1, transport, device, observed_at, kind, error`；成功时带 `timestamp_ms/integration_us/gain_milli/flags/values`。保留设备原始单位、标志和有符号错误码；错误记录不携带可误认为有效的新读数。observed_at是电脑时间，timestamp_ms是设备启动后的时间，两者不能混用。公共 read 申请相应采集窗口并返回最近缓存。通过时间戳判断读数新鲜度。

三端 CLI 的 `stream` 对缓存时间戳去重。USB Python 客户端还提供被动 App 日志流。日志依赖运行中的 App，队列溢出可能丢帧。

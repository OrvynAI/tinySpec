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
| HA 监测与实时广播 | `ha status/configure/start/cancel`、`ha live-status/live-enable/live-disable` |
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

## 统一连接配置（Runtime r83 起）

设备保持原有界面；配置功能通过公共指令提供，供后续桌面端复用。USB、Wi-Fi HTTP 和 BLE GATT 使用相同字段和工作流：

```sh
python3 tools/control.py connection status --transport usb --port /dev/cu.usbmodemXXXX
python3 tools/control.py connection status --transport wifi --host DEVICE_IP
python3 tools/control.py connection status --transport ble --device DEVICE_ADDRESS
python3 tools/control.py connection set --transport usb --port /dev/cu.usbmodemXXXX --link mqtt --data-mode compact
```

`connection status` 返回 MQTT 配置/连接状态、Wi-Fi IP/RSSI、BLE ready/advertising/connected 与 BTHome 开关。广播就绪不等于 HA 已接收，Wi-Fi 联网也不等于 MQTT 已连接。响应不含密码、用户名或 CA 内容。

`connection set --link off|ble|mqtt --data-mode compact|full` 复用原有配置命令，关闭发布后设置数据模式与 BTHome 开关，最后请求切换到已有连接/测量页。成功回执为 accepted，代表指令已接受，需随后查询实际状态确认连接成功。改变链路可能断开当前会话：收到最后回执后关闭客户端，再按目标链路重新连接。BLE 会话在收到回执之前不会被主动切断；离开页面后待客户端断开，后台释放 BLE。配置写入失败不自动重放，应先回读当前状态。

Wi-Fi 名称与密码沿用 `network save/connect`。MQTT Broker、传输方式和可选 TLS CA 也有统一配置入口（TCP 需 Runtime r93+）：

```sh
python3 tools/control.py mqtt configure --transport usb --port /dev/cu.usbmodemXXXX \
  --broker BROKER_IP --broker-port 8883 --username USER \
  --password-env TINYSPEC_MQTT_PASSWORD --ca broker-ca.pem --interval-s 10 --data-mode compact
python3 tools/control.py mqtt enable --transport usb --port /dev/cu.usbmodemXXXX
python3 tools/control.py mqtt status --transport wifi --host DEVICE_IP
```

`mqtt` 支持 status/configure/enable/disable/mode/reset/diagnostics。configure 默认 compact，完成后保持关闭，显式 enable 再连接；mode 需先 disable。默认使用 TLS 8883，CA 和主机名验证始终开启；显式 `--mqtt-transport tcp` 改用普通 TCP 1883，不要求 `--ca`。端口可用 `--broker-port` 自定义，传输方式不按端口猜测。旧固件仍可配置 TLS，TCP 会在写入前提示升级。原生 BLE compact 使用 BTHome 照度、电量；BLE full 为现有主动 GATT。MQTT full 保留 401 点光谱与 Ri。

普通局域网示例：`python tools/control.py mqtt configure --transport usb --port PORT --broker BROKER_IP --mqtt-transport tcp --username USER`。Python 工作流使用 `mqtt_requests("configure", broker="broker.local", tls=False)` 时端口默认 1883。

Python 桌面端可直接导入 `connection_requests`、`mqtt_requests` 和 `connection_decode`。它们不依赖串口、HTTP 或蓝牙实现；逐个发送生成的 `(opcode, payload)`，将响应交回生成器即可。同步客户端调用 `client.command(*request)`，BLE 客户端调用 `await client.command(*request)`。现有 HA 项目配置工具也复用这些工作流。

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

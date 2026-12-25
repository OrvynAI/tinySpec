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
| RTC 总开关（Runtime r115 起，详见 [RTC](RTC.md)） | `rtc status`、`rtc disable`、`rtc enable`，支持 USB、Wi-Fi、BLE |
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

Wi-Fi/Broker 配置通过公共指令提供，供桌面端复用；完整 App v172 的连接页 HA 标签可持久关闭或恢复上报。USB、Wi-Fi HTTP 和 BLE GATT 使用相同字段和工作流：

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

## 休眠期间 MQTT 定时上报（Runtime r111 起）

先保存 Wi-Fi/Broker 并开启 MQTT，再单独启用此选项。默认关闭，默认周期 60 秒，范围 15–3600 秒；建议先用 300 秒验证联网耗时与续航。

```sh
python3 tools/control.py mqtt sleep-status --transport usb --port /dev/cu.usbmodemXXXX
python3 tools/control.py mqtt sleep-configure --transport usb --port /dev/cu.usbmodemXXXX --sleep-enabled on --interval-s 300
python3 tools/control.py mqtt sleep-configure --transport usb --port /dev/cu.usbmodemXXXX --sleep-enabled off --interval-s 300
```

也支持 `--transport ble --device ADDRESS` 或 `--transport wifi --host DEVICE_IP`。返回 `enabled` 和 `interval_s`，表示已保存的休眠选项，不代表 MQTT 已启用或 Broker/HA 已收到数据。Python 可调用 `mqtt_requests('sleep-status')`、`mqtt_requests('sleep-configure', sleep_enabled=True, sleep_interval_s=300)`。旧固件不支持该子命令，需要先升级 Runtime；不要求为 Runtime 协议新增功能更新 IAP。

拔除 USB 后，普通手动/自动休眠会定时黑屏唤醒、采样、连接已存 Wi-Fi 并通过 MQTT 上报，收到对应 QoS1 确认后关闭无线和外设继续休眠。数据内容与 MQTT compact/full 设置一致；full 包含光谱。联网/采样窗口预算为 45 秒；r112 起每轮只遍历一次已存 Wi-Fi，全部失败或未保存网络时提前回睡，获取 IP 后才开启传感器采样。连续失败自动指数退避：默认 60 秒周期下，失败后分别睡眠 5、10、20、40、60 分钟，之后最多每小时尝试一次；较长的配置周期也作为退避起点，不会因退避缩短原周期。收到对应 MQTT 确认后清除失败计数，恢复原上报周期；成功但工作耗时超过周期时，再睡一个完整周期。TLS 仍校验 CA、主机名和设备时间，不会因休眠自动降级。正常睡眠不发布 offline，HA 实体按放宽后的数据过期时间判断失联。按键或接入 USB 退出；USB 在位不进入定时深睡，低压保护优先。

支持静默定时唤醒的现有 IAP 使用深睡；旧 IAP 自动浅睡回退，节电效果需分别实测。`mqtt disable` 暂停该功能但保留选项，`mqtt reset` 恢复关闭/60 秒。独立的 `ha start` 仍是 BTHome 照度/电量监测。此设置不改变 App 显式 `standby_timer()`、记录仪或低压保护。退避通过 Runtime 私有唤醒令牌跨深睡保留，不为每次失败写 NVS；按键/USB 唤醒退出后重新待机会重置退避。带回网络覆盖范围后，自动恢复最坏需等待当前退避（最长一小时）；需要立即联网时可手动唤醒。`sleep-status` 返回保存的基础周期，不是本轮有效退避时长。

**RTC 校时后无法回睡时**，Runtime r114 配合 ble-v2 IAP（boot profile 1414742922）在三次回睡失败后复位。若此时无 USB 且按键已松开，IAP 会在初始化屏幕之前改用仅按键和 USB 可唤醒的深睡。本轮定时任务中止，包括 MQTT、BTHome 和 App 定时唤醒。已保存的配置保留。按键或接入 USB 唤醒后，可重新进入定时待机。普通网络失败仍按上面的退避规则重试。仅升级 Runtime、保留旧 IAP 时不具备这项黑屏回睡保护。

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


## 连接页 HA 持久总开关（Runtime r116 / 完整 App v172 起）

连接页单击按 `Wi-Fi → Bluetooth → HA → Wi-Fi` 循环。HA 标签双击切换关闭/恢复上报；长按仍为下一页，单击后长按待机手势保持。关闭后显示 `REPORTING OFF (SAVED)` 和 `Stays off after restart`：重启、断电、普通深睡按键/USB 唤醒后仍然关闭，必须手动开启才恢复。此规则取代 r113–r115 的临时暂停。

总开关持久保存在 NVS，优先于 MQTT、BTHome 和低功耗上报的各自开关，取消尚未开始的监测并阻止定时恢复。启动时先加载总开关，再消费监测令牌或启动无线，避免重启后短暂发布。保存失败时不改变当前状态，页面提示失败；不能确认存储状态时阻止上报并显示控制不可用。重复提交同值不重复写 Flash。

Broker/密码/CA、Wi-Fi、上报周期、数据模式及各自启用选项保留。恢复总开关只解除阻止，不把原本关闭的上报打开，不自动重新布防已取消的独立 BTHome 监测。普通测量和手动 Wi-Fi/BLE 管理不受影响，暂停时状态栏不显示 HA 运行图标。清除用户 NVS 的工厂重置会清除此总开关记录，同时 MQTT/BTHome 本来就恢复默认关闭。

USB、Wi-Fi HTTP 和 BLE GATT 均可读取/保存。SDK/CLI 在写入前验证持久化协议版本，拒绝将旧固件的临时暂停当作保存成功：

```sh
python3 tools/control.py ha reporting-status --transport usb --port /dev/cu.usbmodemXXXX
python3 tools/control.py ha reporting-disable --transport usb --port /dev/cu.usbmodemXXXX
python3 tools/control.py ha reporting-enable --transport usb --port /dev/cu.usbmodemXXXX
python3 tools/control.py ha reporting-disable --transport wifi --host DEVICE_IP
python3 tools/control.py ha reporting-disable --transport ble --device DEVICE_ADDRESS
```

返回 `enabled`（总开关是否允许）和 `persistent: true`。Python 使用 `tinyspec_host.connection.ha_reporting_requests('status'|'enable'|'disable')`。总开关关闭时，仅执行 `mqtt enable` 或 `mqtt sleep-configure --sleep-enabled on` 不会解除阻止，需要同时开启总开关。深睡中先按键唤醒再连接。

旧版 Runtime 的 HA 页面显示不可用，不回退为临时或其他持久字段的改写。HA 仍是现有连接页内部标签，远程 page=6 仍打开 Bluetooth。

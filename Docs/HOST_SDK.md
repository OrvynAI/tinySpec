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

| 操作 | BLE | Wi-Fi | Type-C / USB |
| --- | --- | --- | --- |
| 发现 | 扫描tinySpec广播；多个匹配时拒绝隐式选择 | 指定设备IP；不做局域网扫描 | 枚举Espressif USB候选，连接后校验产品/契约 |
| 测量 | 6类缓存测量、连续读取、频闪波形 | 实时快照、6类缓存测量、401点相对谱（有效时） | 被动接收App的传感器日志事件，无主动采集RPC |
| 控制 | 标定背光租约（0..1000/query/release） | 设置读取/合并写入/重置；配网与扫描 | App状态/启动/停止；板级/启动诊断 |
| 设备记录 | 未提供 | 配置、状态、分页读取、启动 | 未提供记录读取命令 |
| 更新 | 未实现 | 未实现 | App安装、IAP升级Runtime、校验与启动 |

`capabilities`描述主机客户端已实现的操作，不代表某台设备此刻具备该能力；实际设备仍可能返回不支持/无传感器/未就绪。Wi-Fi和蓝牙不能远程打开设备上尚未启用的无线服务，先在设备上进入相应连接页。两种业务通道按官方App当前切换策略使用，不承诺并行保持连接。

```sh
# 蓝牙：扫描后用地址（macOS为UUID）选择，多个同名设备时不要只用名称
tinyspec scan --transport ble
tinyspec read --transport ble --device DEVICE_ADDRESS --kind spectral
tinyspec stream --transport ble --device DEVICE_ADDRESS --kind color --count 10 --interval 1
tinyspec waveform --transport ble --device DEVICE_ADDRESS
tinyspec backlight --transport ble --device DEVICE_ADDRESS --value query

# Wi-Fi：先连接设备热点，或使用设备所在局域网IP
tinyspec info --transport wifi --host 192.168.4.1
tinyspec live --transport wifi --host 192.168.4.1
tinyspec read --transport wifi --kind spectral
tinyspec stream --transport wifi --kind color --count 10
tinyspec settings get --transport wifi
tinyspec settings set --transport wifi --json-file changes.json
tinyspec network scan --transport wifi
tinyspec network scan-results --transport wifi
tinyspec network connect --transport wifi --ssid 'My Wi-Fi'
tinyspec recorder status --transport wifi
tinyspec recorder configure --transport wifi --interval-s 30 --flush-samples 4
tinyspec recorder read --transport wifi --batch 0 --row 0

# USB：管理和被动测量事件，stream要求官方App正在运行
tinyspec scan --transport usb
tinyspec info --transport usb --port /dev/cu.usbmodemXXXX
tinyspec board --transport usb --port /dev/cu.usbmodemXXXX
tinyspec app status --transport usb --port /dev/cu.usbmodemXXXX
tinyspec stream --transport usb --port /dev/cu.usbmodemXXXX --kind spectral --count 10
```

`changes.json`例如 `{"manual_permille":500,"backlight_auto":0}`。设置工具先读当前记录，保留页面排序、Ra来源、语言等未修改字段，再提交完整表单；设备做最终校验和持久化。配置写入不自动重试。`network connect`通过不回显的交互提示输入密码；脚本可用 `--password-env VARIABLE_NAME`，避免将密码放到命令行参数。当前设备HTTP是明文局域网接口，不提供TLS。

`recorder read`返回原始页及 `next_batch/next_row/done`，按返回游标继续读取。配置间隔为5..86400秒，flush_samples为1..8。`tinyspec recorder start --transport wifi`会请求熄屏记录，热点随后断开；设备要求电池供电且拔除Type-C，按键或接入Type-C退出。若POST超时，不应假定命令失败后重复提交。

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

命令成功退出0，错误退出1，Ctrl-C退出130。stdout为JSON Lines，进度和诊断为stderr。统一传感器记录为 `type=tinyspec.sensor, version=1, transport, device, observed_at, kind, error`；成功时带 `timestamp_ms/integration_us/gain_milli/flags/values`。保留设备原始单位、标志和有符号错误码；错误记录不携带可误认为有效的新读数。observed_at是电脑时间，timestamp_ms是设备启动后的时间，两者不能混用。BLE/Wi-Fi的read读取缓存，不能理解为触发一次新曝光。

BLE/Wi-Fi的stream按kind/error/timestamp去重，count是输出条数，0为持续运行；超过timeout未出现新时间戳会报错，不把旧缓存反复保存成新测量。单次read仍可能读到旧缓存，调用方须判断时效。USB数据流为 `acquisition=passive_app_log`，依赖App日志且可能丢包；本机事件队列溢出时报告dropped_events，无法检测设备日志队列里已经丢失的事件。不要把并行启动当作硬件同步曝光。

普通命令返回 `tinyspec.result` 包装原始数据，错误返回 `tinyspec.error`。波形、完整Wi-Fi快照、设备记录页保持各自结构，不把原始光谱通道、相对SPD、频闪波形混为一种values单位。`read --transport usb`及无线更新明确返回unsupported，不能静默换通道。

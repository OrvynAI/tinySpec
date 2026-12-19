# App 无线与网络 API

## 通用调用契约

```c
RuntimeWifiRequest request = {.op=W_WIFI_STATUS};
RuntimeWifiResponse response;
int rc = api->wifi_control(&request, sizeof(request), &response, sizeof(response));
```

- 必须从 App 入口任务调用，不可并发、不可从中断调用。请求结构零初始化；请求和响应内存不得重叠。两个 size 必须精确匹配类型大小。使用前检查 `api->version >= 0x00010009`（下述保存网络/切换模式命令需要 `0x0001000a`）、`api->size >= sizeof(RuntimeApi)` 和函数指针。manifest 可要求 `wifi` / `ble` capability。
- 0 表示命令已接受或同步操作成功；**连接、扫描、GATT、DNS 的最终完成必须轮询**，不能将命令返回 0 当作测试通过。
- 返回值：`WIRELESS_ERROR=-1` 驱动/协议错误，`STOPPED=-2` 收到 App STOP，`INVALID=-3` 参数错误，`BUSY=-4` 会话未打开、正在占用或操作冲突，`AGAIN=-5` 尚无结果/暂不可读写，`LIMIT=-6` 索引或容量超限。
- 合法指针和尺寸下，响应每次都会被覆盖。BLE 响应 `status` 可带 NimBLE 原始错误码，网络 `error` 可带原始 errno。参数/尺寸错误不要使用响应。返回值与事件 status 是两个层次。
- 请求数据在调用期间复制，无 App 指针、回调或缓冲区会被异步保留。异步回调、事件队列、DNS 名称和 GATT 数据都由 Runtime 持有。
- 由 App 显式 OPEN/CLOSE 管理会话。App 返回时自动关闭 sockets、BLE、Wi-Fi；调用 standby 前也会关闭，待机取消后需重新 OPEN。STOP 后仍允许 CLOSE。正常扫描/通信不阻塞等待远端；BLE OPEN 同步等待 host 就绪最多 3 秒，初始化/关闭还包括 IDF 驱动处理时间。NimBLE 关闭连接超时配置为 2 秒；实板仍须验证 STOP 时序。
- Wi-Fi/BLE 可同时 OPEN，启用 IDF 软件共存；共享射频下吞吐和扫描频度会互相影响，尚未实测。请在循环中 `sleep_ms(10~20)`，持续检查 `should_stop()`。
- 旧 API 1.8 `radio_scan` 仍可用，内部复用新会话；存在已打开的无线会话时返回 BUSY，不会关闭 App 的连接。

## Wi-Fi 操作

| 操作 | 请求字段与行为 |
| --- | --- |
| `W_WIFI_OPEN` | `mode=1 STA / 2 AP / 3 APSTA`。AP 模式设置 `ssid`、`ssid_len=1..32`、`password`、`password_len=0..63`、`auth=0开放/1 WPA2-PSK`、`channel=0默认/1..14`、`hidden=0/1`、`max_clients=0默认4/1..4`。WPA2 密码至少8字节。STA 凭据另用 CONNECT。 |
| `W_WIFI_CLOSE` | 停止扫描/连接，关闭网络 sockets，销毁接口并释放 Wi-Fi 驱动。重复 CLOSE 可用。 |
| `W_WIFI_STATUS` | 响应 `mode/connected/has_ip/scanning/reason`、STA 的 SSID/BSSID/RSSI/信道/auth、接口 MAC、IPv4/netmask/gateway、实际 TX 功率和省电模式。`reason` 为最后一次断连原因，未自动重连。 |
| `W_WIFI_CONNECT` | STA SSID、长度、密码、长度；`channel=0自动`，可选 `mac` 固定目标 BSSID（全0忽略）。异步连接，再轮询 STATUS 的 `has_ip`。切换网络先 DISCONNECT 并等 `connected=0`。 |
| `W_WIFI_DISCONNECT` | 主动断开 STA；App 决定何时重连。 |
| `W_WIFI_SCAN_START` | `active=0被动/1主动`、`hidden=0/1`、`channel=0全部`、`dwell_ms=0默认120/1..1500`。需要 STA 或 APSTA，异步启动。 |
| `W_WIFI_SCAN_RESULT` | `index` 从0开始；扫描未结束返回 AGAIN。首次取结果时保留最多16个最强 AP，并释放 IDF 扫描列表。响应 `scan_count` 为总数、`scan_stored` 为保留数量；SSID（不保证以0结尾，以 ssid_len 为准）、BSSID、RSSI、channel、auth 为当前条目。零结果的 index=0 返回成功且 count=0。 |
| `W_WIFI_SCAN_STOP` | 取消当前扫描，不保证保留取消前的结果。 |
| `W_WIFI_AP_CLIENTS` | AP/APSTA 的客户端列表；`index` 选择条目，响应 `clients` 总数、`mac/rssi_dbm`。越界返回 LIMIT，仍可读取 clients。 |
| `W_WIFI_SET_POWER_SAVE` | `value=0关闭/1最小调制解调器省电/2最大省电`。 |
| `W_WIFI_SET_TX_POWER` | `value=8..84`，单位 0.25dBm；驱动按硬件/地区限制量化，STATUS 可读实际值。 |
| `W_WIFI_SET_CHANNEL` | `channel=1..14`，20MHz 主信道；连接/热点/地区限制由驱动检查。 |
| `W_WIFI_SET_MAC` | `mode=1 STA / 2 AP`、`mac` 单播地址。仅在 STA 已断开、未扫描且无 AP 客户端时可用；内部停止再启动接口。 |
| `W_WIFI_SET_HOSTNAME` | `hostname`，1..31字节且以0结尾，STA 接口。 |
| `W_WIFI_SET_IPV4` | `mode=0` 启动 STA DHCP；`mode=1` 停止 DHCP 并设置 `ip/netmask/gateway/dns`。四字节数组均按网络字节顺序，如 `{192,168,1,20}`。 |
| `W_WIFI_SET_COUNTRY` | `hostname` 放两位大写地区代码及0结尾，如 `"CN"`；`active=1` 启用 802.11d，0关闭。有效代码/信道/发射功率由 IDF 检查。 |
| `W_WIFI_SET_PROTOCOL` | `mode=1 STA / 2 AP`；`value` 位掩码 1=b、2=g、4=n，可组合1..7。 |
| `W_WIFI_SET_BANDWIDTH` | `mode=1 STA / 2 AP`；`value=20/40` MHz，受协议及 AP/地区能力限制。 |
| `W_WIFI_SET_MODE` | API 1.10。mode=1/2/3，仅允许切换到本次 OPEN 已创建的接口；例如 OPEN APSTA 后切换 STA 可关闭热点而保留 STA。最初仅 OPEN STA 时要使用 AP，需 CLOSE 后重新 OPEN APSTA。 |
| `W_WIFI_SAVE_NETWORK` | API 1.10。仅在 STA 已连接并取得 IP 时保存当前 SSID/密码至 Runtime NVS `app_wifi/station`；不会向 App 返回密码。写入/提交失败返回 ERROR。API 1.52 起同名更新、最多保存三组，满额的新 SSID 返回 LIMIT。 |
| `W_WIFI_RESTORE_NETWORK` | API 1.10。读取已保存的配置并异步连接；没有记录返回 AGAIN。API 1.52 起按最近配置顺序依次尝试最多三个网络，取得 IP 后停止；连接失败或单次超时则尝试下一个。最终结果仍通过 STATUS 确认。 |
| `W_WIFI_SAVED_LIST` | API 1.52。按 index (0–2) 查询已保存网络，返回 ssid、ssid_len 和 scan_count（记录数量），越界返回 AGAIN；不返回密码。 |
| `W_WIFI_SAVED_DELETE` | API 1.52。通过 ssid 和 ssid_len 删除指定记录。连接尝试期间返回 BUSY；已经建立的 STA 连接继续工作。 |
| `W_WIFI_SAVED_CHECK` | API 1.52。通过 ssid 和 ssid_len 检查是否可保存；同名或有空位返回 OK，三组已满且为新名称返回 LIMIT。 |
| `W_WIFI_FORGET_NETWORK` | API 1.10。删除保存记录；不主动断开当前连接。 |

Wi-Fi 驱动配置使用 RAM storage；只有 App 显式调用 SAVE_NETWORK 才把一组 SSID/密码写入 Runtime NVS。记录为固定100字节版本格式，不序列化 IDF 私有结构，不记录密码日志。当前沿用项目 NVS 配置，未另外启用加密；PHY 校准仍属于 IDF 管理。响应 auth 为 IDF Wi-Fi auth 枚举（例如0开放、3 WPA2-PSK），与 OPEN 请求中简化的 auth 取值不同。AP 默认使用 IDF 的 IPv4/DHCP server 配置；此版本仅开放 STA 静态 IPv4 配置。

## BLE 操作

当前同时支持 **1 个 BLE 连接**，中心或外设角色均可。最大首选 MTU 为247，统一数据缓冲上限244字节，普通写入/通知还受协商 `MTU-3` 限制。所有地址和128位 UUID 的字节数组为 BLE 小端顺序，打印常规冒号地址/UUID 时需倒序格式化。

| 操作 | 请求字段与行为 |
| --- | --- |
| `W_BLE_OPEN` | `value` 选择 IO 能力（`W_BLE_IO_*`，无输入输出用3）；`active=1` 要求 MITM；`name` 可选，最多31字节；`server_security` 位0要求自定义服务读写加密、位1要求认证。`length=0` 使用默认服务 UUID，或 `length=32` 且 data 前16字节服务 UUID、后16字节特征 UUID。支持 Secure Connections，会话配对，不持久保存 bonding。 |
| `W_BLE_CLOSE` | 取消扫描/广播/连接尝试，停止 host/controller，清除事件队列和服务值，释放资源。 |
| `W_BLE_STATUS` | ready/scanning/advertising/connected、当前连接 handle/mtu、GATT busy、服务 attr_handle、累计 dropped、RSSI、本机 identity 地址和类型；已连接时还含 peer identity 地址、interval、latency、supervision_timeout、properties 安全状态位（加密1/认证2/bonded4）。 |
| `W_BLE_EVENT` | 非阻塞取一个事件；队列为空返回 AGAIN。必须持续轮询，否则16槽事件队列会溢出。 |
| `W_BLE_SCAN_START` | `duration_ms=10..60000`、`active=0被动/1主动`、`filter_duplicates=0/1`。`interval_min` 为扫描间隔、`interval_max` 为监听窗口（均0取默认，否则4..16384单位0.625ms，窗口不应大于间隔）。收到广播产生 SCAN，结束产生 SCAN_DONE。 |
| `W_BLE_SCAN_STOP` | 取消扫描。 |
| `W_BLE_ADV_DATA` | `value=0广播数据/1扫描响应`，`length<=31`，`data` 是原始 AD TLV 数据。 |
| `W_BLE_ADV_START` | `value=0可连接/1不可连接`；`duration_ms=0持续/1..60000`；`interval_min/max` 为0默认或合法0.625ms单位（32..16384）。 |
| `W_BLE_ADV_STOP` | 停止广播；连接后广播不自动重启，由 App 决定。 |
| `W_BLE_SET_NAME` | `name` 修改 GAP 设备名，不自动重写广播 TLV。 |
| `W_BLE_SET_RANDOM_ADDRESS` | `address` 设置随机 identity 地址，由 NimBLE 校验地址位；仅在无扫描、广播、连接或连接尝试时可用，后续 GAP 操作选择该 identity。 |
| `W_BLE_CONNECT` | `address_type=0 public/1 random`、address，`duration_ms=100..60000`；异步连接，等待 CONNECT 事件 status=0。 |
| `W_BLE_CONNECT_CANCEL` | 取消连接尝试。 |
| `W_BLE_DISCONNECT` | 断开当前连接，等待 DISCONNECT。 |
| `W_BLE_DISC_SERVICES` | 发现全部主服务；事件包含 UUID、起止句柄。 |
| `W_BLE_DISC_CHARACTERISTICS` | `handle/end_handle` 为服务范围；事件包含 value handle、definition handle（放 end_handle 字段）、properties 和 UUID。 |
| `W_BLE_DISC_DESCRIPTORS` | `handle/end_handle` 为特征 value handle 到下一特征之前/服务末尾；事件含描述符句柄和 UUID。 |
| `W_BLE_READ` | `handle` 读取远端属性，READ 事件返回数据。仅普通单次读取，不自动续读长属性；超244字节截断且事件 status=4。 |
| `W_BLE_WRITE` | `handle/length/data`，有响应写，最终结果见 WRITE 事件。 |
| `W_BLE_WRITE_NO_RESPONSE` | 同上，无响应写；返回0仅表示本机接受，不表示对端确认。 |
| `W_BLE_EXCHANGE_MTU` | 协商 MTU，见 MTU 事件/STATUS。 |
| `W_BLE_PAIR` | 为当前连接发起安全过程，见 SECURITY/PASSKEY 事件。 |
| `W_BLE_PASSKEY` | `value=事件 properties 中的 action`：INPUT=2、DISPLAY=3时 passkey=0..999999；CONFIRM=4时 passkey=0拒绝/1接受数值比较（显示数字在事件 status）。未开放 OOB pairing。 |
| `W_BLE_UNPAIR` | 按 address_type/address 删除 peer 安全记录并终止相关连接；此版不做跨重启 bonding。 |
| `W_BLE_UPDATE_PARAMS` | `interval_min/max=6..3200`（1.25ms）、`latency=0..499`、`supervision_timeout=10..3200`（10ms），超时还须大于2倍有效连接间隔。异步见 PARAMS 事件。 |
| `W_BLE_SERVER_VALUE` | `length/data` 更新 Runtime 自定义特征的可读值；不会自动通知。 |
| `W_BLE_NOTIFY` / `W_BLE_INDICATE` | 将 length/data 发给当前连接的自定义特征订阅者；成功须结合订阅与发送事件判断。 |
| `W_BLE_SET_TX_POWER` | `value=0..11`，对应 -24,-21,…,0,+3,+6,+9dBm，设置 controller 默认功率，硬件实际支持由 IDF 检查。 |

默认自定义服务 UUID：`c0ffee00-0054-494e-5953-504554530001`；特征 UUID：`c0ffee00-0054-494e-5953-504554530002`，支持 read/write/write without response/notify/indicate，CCCD 自动生成。外设写入产生 SERVER_WRITE，App 收到后可用 SERVER_VALUE 更新读值，也可用 NOTIFY 回复。写请求队列已满时返回 ATT 资源不足；无响应写无法向远端保证错误传达。GAP/GATT 标准服务同时存在。

中心设备订阅远端通知：先发现描述符，找到 UUID 0x2902 的 CCCD，再用 WRITE 写 `{1,0}`（notify）、`{2,0}`（indicate）或 `{0,0}`（关闭）。远端数据见 NOTIFY 事件，properties=0通知/1指示。App 不需要处理底层 ATT 指示确认。

发现事件的 `status=0` 表示一个结果，`status=14`（NimBLE EDONE）表示发现结束；其他非0为错误。一次只允许一个客户端发现/读写/MTU过程，STATUS.busy 为1时返回 BUSY。SERVER_VALUE 和通知不受客户端过程占用影响。INDICATE 事件也报告通知发送，properties 区分 notify/indicate，status=14 可表示指示确认。

16槽事件队列满时丢弃新事件并累计 dropped（SERVER_WRITE 有响应请求另回 ATT 错误）。dropped 增加后不能假定事件流完整，尤其不能静默信任发现列表；应重新执行相关过程，或关闭并重开会话。STATUS 可恢复连接/扫描状态，但不能恢复丢失的数据。大于244字节的接收数据会截断并报告 status=4，不支持长写、任意动态服务树、多连接或 Mesh。

## IPv4 TCP/UDP 与 DNS

先 OPEN Wi-Fi 并确认联网或热点接口可用。Runtime 最多管理4个 socket 槽；App 得到的是槽编号，不是系统 fd。端口使用主机数字（1..65535），IP 使用四字节网络顺序。所有 send/receive/connect/accept 均为非阻塞，AGAIN 时由 App 等待并重试。

| 操作 | 请求字段与行为 |
| --- | --- |
| `W_NET_OPEN` | `type=1 TCP/2 UDP`，响应 socket。 |
| `W_NET_CLOSE` | socket，释放槽。App 返回/无线 CLOSE 也会释放。 |
| `W_NET_CONNECT` | socket、ip、port；TCP 通常先返回 AGAIN，再通过 STATUS 确认。UDP 可连接默认对端。 |
| `W_NET_STATUS` | socket，响应 connected、对端 ip/port；未完成返回 AGAIN；异步错误写入 error。 |
| `W_NET_BIND` | socket、本地 ip/port；`{0,0,0,0}` 为全部接口，port=0自动分配，响应 port 为实际端口。 |
| `W_NET_LISTEN` | TCP socket，监听 backlog=2。 |
| `W_NET_ACCEPT` | 监听 socket，成功响应新的 socket、对端 ip/port。槽满会关闭该新连接并返回 LIMIT。 |
| `W_NET_SEND` | socket、length<=512、data；port非0时按 ip/port sendto，否则按已连接对端发送。响应 length 是实际发送长度，TCP 部分发送时应推进缓冲后重试。 |
| `W_NET_RECEIVE` | socket、length=0默认512/1..512；响应 data/length、来源 ip/port。TCP length=0为 EOF；UDP 也可能收到空数据报。UDP 超过接收缓冲的数据按 socket 语义截断，不自动组包。 |
| `W_NET_SHUTDOWN` | socket，value=0读/1写/2双向；TCP 可先关闭写方向，再读取响应/EOF，最后 CLOSE。 |
| `W_NET_SET_OPTION` | socket、value=0关/1开；type=1 REUSEADDR、2 KEEPALIVE、3 TCP_NODELAY、4 BROADCAST。 |
| `W_NET_DNS_START` | hostname，1..63字节且0结尾；异步提交解析，仅一项未完成查询。 |
| `W_NET_DNS_RESULT` | 成功时响应 IPv4 ip；尚未完成 AGAIN，失败 ERROR。 |

清理时关闭全部 sockets；DNS 无法取消 lwIP 内部查询，但不保存 App 内存，旧 App 的待完成结果会被丢弃，新查询在旧查询收尾前返回 BUSY。此版是明文 socket 层，无 TLS/HTTP/MQTT 包装或 IPv6，App 可在此基础上实现协议。socket 的单次发送上限512字节不限制连接的总数据量。


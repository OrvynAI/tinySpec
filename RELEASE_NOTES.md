tinySpec SDK v2.4 · Runtime r122 (API 1.57) · hello v173 · legacy / ble-v2
对比 v2.3（r117 / hello v172 / API 1.56）
### 新增
- [runtime] AHT30 温湿度查询：新增可选 AHT30 异步采集、CRC 与传感器状态检查。USB OIAP、Wi-Fi 和 BLE 共用 0x6b 查询，首次触发、后续轮询，缺失或读取失败不提供有效数值；现有设备不要求安装 AHT30。 运行 tinyspec environment --transport usb --port …，或选择 wifi/ble；见 Docs/AHT30.md。 legacy/ble-v2；需要实际安装 AHT30。完整 hello 未增加温湿度页面、自动周期采集或 HA 温湿度上报。
- [runtime] 独立受热估计标志：0x6b 固定返回 20 字节 <iiIII>：采集状态、m°C、0.001 %RH、采集时间和 thermal_flags。bit0 表示预计受热或历史未知；即使标志置位，采集成功的温湿度仍返回。运行时间累积、成功低功耗时间扣除热预算；这是经验提示，不是温度补偿或精度结论。 CLI 输出 thermal_flags 与 heated；App 可用 query_read 读取并自行决定显示。 两布局、三种传输；不兼容开发阶段未发布的 16 字节环境响应。
- [runtime] I²C 地址应答诊断：新增 0x6c 查询，请求为 0x08–0x77 范围内的一个地址字节，返回 4 字节有符号 ESP-IDF 探测结果。通过既有总线互斥及电源生命周期执行，忙或暂停与地址未应答分别报告。 使用通用查询接口；无新增独立 CLI 子命令，协议与示例见 Docs/AHT30.md。 两布局；仅探测 ACK，不写传感器寄存器。
- [runtime] 逐台 UV 响应倍率：读取主校准记录及带 magic、范围和 CRC 校验的独立 UV 扩展。有效倍率以 Q16.16 随 UV 原始帧传递；无有效 UV 记录按单位倍率工作。UV 帧 count=2，values[0] 保留 ADC、values[1] 为倍率，flags bit7 表示有效 UV 标定。Runtime 的逐台标定 BLE 状态和写入协议同步支持 UV 扩展。 读取 sensor UV 缓存或 0x5e UV 帧；逐台写入需配合维护者独立蓝牙标定控制台，该控制台不包含在公开 SDK 中。 legacy/ble-v2；既有有效主校准记录不允许补写或覆盖。相同光场响应传递，不宣称跨光源或绝对 UV 精度。
### 改进
- [app] UV/UVI、网页及 GLASS 一致应用倍率：完整 hello v173 在曝光归一化后应用逐台 UV 倍率一次，再进入现有 SHSE-UV 线性 UVI 模型并将负值归零；热点网页与 GLASS UV 相对响应采用同一倍率规则。原始 ADC 显示和导出不改写，JSON 保留倍率及有效标志。 设备 UV 页、GLASS 页和热点 Web；无有效逐台记录时自动使用单位倍率。 完整最新 App，保留 GLASS、P01、Ra 来源、现有按键/待机、电池与充电显示、HA 和 RTC 设置；没有重新训练 UV 模型。
- [sdk] 环境命令与公开协议文档：主机 CLI 支持自动轮询温湿度、解析独立受热状态并保留受热时成功采集的数值。SDK 纳入 Docs/AHT30.md，公开 API 文档解释 UV 元数据与环境协议。 安装 SDK 主机依赖后使用 tinyspec environment；自定义 App 查阅 Docs/SDK_API.md。 USB、Wi-Fi、BLE。SDK 不包含 Runtime/IAP 实现、标定数据库、手册 PDF 或标定控制台。
### 修复
- [runtime] legacy 固件容量适配：将 MQTT 纳入现有 -Os/-flto 优化，保持原 Flash 布局与功能。r122 legacy 为 1569488/1572864 B，余 3376 B；ble-v2 为 1572320/2097152 B。未删除 MQTT、TLS 或证书校验。 无需配置；使用相应布局的配套冻结固件。 两布局构建通过；此次优化后的 MQTT/TLS 实板回归待验。
### 兼容
- [sdk] API 1.57 与匹配 Runtime/App：相对 v2.3 的 API 1.56，当前 API 1.57；legacy/ble-v2 profile_id 为 1414742923/1414742924，App RAM 基址为 1070203600/1070203648。Flash 分区和 boot_profile_id 保持，普通升级不更新 IAP。新 hello 要求 API 1.57。 先更新匹配 Runtime，再安装本次对应完整 hello；自定义 App 用本 SDK 重新构建。 旧非 BLE IAP 按既有契约兼容 legacy 包。超过旧格式 2 倍范围的可见光校准系数仍需 IAP 0.2.2+calq16 或后续兼容版本。
### 升级
- 先备份设置和记录，按设备实际布局执行 make runtime-install PORT=…，再 make app-install PACKAGE=official PORT=…。App RAM 与 API 已变，不能承诺旧 App 可继续运行；自定义 App 须重新构建。
- 普通升级保留 IAP、使用原布局；SDK 不执行跨布局迁移，不包含 IAP 二进制或新 IAP 画面。不为 API 更新要求改写 IAP。
- Runtime 仅更新前缀，App 安装覆盖尾槽；本次未实板验证设置、记录和标定逐字节保留，升级前自行备份。UV 校准扩展缺失时单位倍率运行，不自动补写已有效记录。
- UV 数据消费者需处理 count=2 与 Q16.16 倍率；环境客户端必须按固定 20 字节新协议解析。开发阶段 16 字节环境响应不受支持。
### 已知问题
- 部分 r118/hello v173 设备发生过整屏冻结，维护跳转后可见恢复；具体根因及永久修复未完成。本版不宣称解决该故障。
- legacy Runtime 仅余 3376 B；后续增加 Runtime 功能须重新检查容量。
- 热提示使用未经整机标定的经验阈值，清除标志不等于温湿度准确；AHT30 缺失或读数错误时无有效数值，当前 App 没有温湿度显示页。
### 验证
- make env-check 通过，ESP-IDF v6.2.0（已允许的 a602e67b… 兼容提交）、GCC 15.2.0。make check 共 602 项，580 通过、22 跳过；首次沙箱内本地网络受限，放行后全量重跑通过。
- legacy/ble-v2 Runtime 与完整 hello 构建及双布局导出通过；冻结 SDK 143 个文件校验通过。独立 GCC 15.2.0 构建两布局 hello/minimal，两个 hello 与发行二进制逐字节一致。
- 对照 v2.3 冻结包核对实际导出差异；未变化的完整 App 主入口保留，UV/GLASS/网页倍率路径及温湿度协议有主机测试覆盖。未连接或写入设备。
- 本次冻结 r122/hello v173 未烧录。两布局 IAP→Runtime→App、App 停止替换、睡眠/唤醒、无线与外设测量恢复、MQTT/TLS 和 HA/RTC/记录回归仍待实板验证。
- r120/r121 曾有 USB 温湿度及 r121 启动恢复历史证据，不代替最终 r122 20 字节协议验证；Wi-Fi/BLE 温湿度、UV 标定读回/显示一致性、参考仪表精度与电池供电睡眠电流仍待验证。

tinySpec SDK v2.4 · Runtime r122 (API 1.57) · hello v173 · legacy / ble-v2
Changes since v2.3 (r117 / hello v172 / API 1.56)
### Added
- [runtime] AHT30 temperature and humidity queries：Adds optional asynchronous AHT30 acquisition with CRC and sensor-status checks. USB OIAP, Wi-Fi and BLE share query 0x6b: start on the first call and poll for completion. Missing sensors and failed reads have no valid measurements. Existing devices do not require an AHT30. Run tinyspec environment --transport usb --port …, or select wifi/ble; see Docs/AHT30.md. Both layouts; requires installed AHT30 hardware. Full hello adds no temperature/humidity page, automatic periodic acquisition or HA environmental reporting.
- [runtime] Independent estimated thermal status：Query 0x6b returns a fixed 20-byte <iiIII> response: sensor status, m°C, 0.001 %RH, timestamp and thermal_flags. Bit 0 indicates estimated heating or unknown history. Successful values remain available when the flag is set. Active time accumulates and successful low-power time reduces the empirical heat budget. This is an estimate, not temperature compensation or an accuracy guarantee. The CLI exposes thermal_flags and heated. Apps may use query_read and choose their own display policy. Both layouts and all three transports; replaces the unpublished 16-byte development response.
- [runtime] I²C address acknowledgement diagnostics：Adds query 0x6c with a one-byte address in 0x08–0x77 and a four-byte signed ESP-IDF probe result. Uses the existing bus lock and power lifecycle. Busy/paused dispatch is distinct from an address not acknowledging. Use the generic query interface. No dedicated CLI subcommand is added; protocol details are in Docs/AHT30.md. Both layouts; probes ACK only and does not write sensor registers.
- [runtime] Per-device UV response factors：Reads an independent UV extension after validating the main calibration record, magic, range and CRC. Valid Q16.16 factors travel with raw UV frames; missing/invalid UV records use unity. UV count=2: values[0] is unchanged ADC, values[1] is the factor, and flag bit 7 marks valid UV calibration. Runtime per-device BLE calibration status and writes support the extension. Read the UV sensor cache or UV frames through 0x5e. Per-device writes require the maintainer’s separate BLE calibration console, which is not bundled in this public SDK. Both layouts. Existing valid main records cannot be overwritten or supplemented. Transfers response within the same light field; no absolute or cross-source UV accuracy claim.
### Improved
- [app] Consistent UV factors across device, web and GLASS：Full hello v173 applies the per-device factor once after exposure normalization, then uses the existing SHSE-UV linear UVI model with negative values clamped to zero. Hotspot web and GLASS UV relative response follow the same factor rule. Raw ADC display/export stays unchanged and JSON retains factor and validity metadata. Use the UV page, GLASS page and hotspot web. Unity applies automatically without a valid per-device record. Complete current App retaining GLASS, P01, Ra source, key/standby behavior, battery/charging display, HA and RTC settings. The UV model was not retrained.
- [sdk] Environment command and public protocol documentation：The host CLI polls environmental acquisition, decodes independent thermal status and preserves successful values even when heating is flagged. The SDK includes Docs/AHT30.md and public API documentation for UV metadata and environmental queries. Install SDK host dependencies and use tinyspec environment; custom App authors should consult Docs/SDK_API.md. USB, Wi-Fi and BLE. The SDK excludes Runtime/IAP implementations, calibration databases, manual PDFs and the calibration console.
### Fixed
- [runtime] Legacy firmware size fit：Includes MQTT in existing -Os/-flto optimization while retaining the Flash layout and features. r122 legacy is 1,569,488/1,572,864 B, leaving 3,376 B; ble-v2 is 1,572,320/2,097,152 B. MQTT, TLS and certificate verification remain present. No setting is required; install the frozen matching firmware for the device layout. Both layouts build successfully; board-level MQTT/TLS regression after this optimization is pending.
### Compatibility
- [sdk] API 1.57 and paired Runtime/App：API advances from v2.3’s 1.56 to 1.57. Legacy/ble-v2 profile IDs are 1414742923/1414742924 and App RAM bases are 1070203600/1070203648. Flash partitions and boot_profile_id stay unchanged; ordinary upgrades retain IAP. New hello requires API 1.57. Update the matching Runtime first, then install this release’s full hello. Rebuild custom Apps with this SDK. Existing non-BLE IAPs retain legacy-package compatibility under supported contracts. Visible-channel coefficients beyond the old 2× format still require IAP 0.2.2+calq16 or a later compatible version.
### Upgrade
- Back up settings and logs, then run make runtime-install PORT=… followed by make app-install PACKAGE=official PORT=… for the actual device layout. App RAM/API changed; old App compatibility is not guaranteed. Rebuild custom Apps.
- Ordinary upgrades retain IAP and layout. The SDK does not perform layout migration and contains no IAP binary or new IAP screen. No IAP rewrite is required for the API upgrade.
- Runtime updates the prefix and App installation replaces the tail slot. Byte-for-byte retention of settings, logs and calibration has not been board-verified for this release; back up first. Missing UV extensions use unity and valid records are not automatically supplemented.
- UV consumers must handle count=2 and the Q16.16 factor. Environmental clients must decode the fixed 20-byte response; the unpublished 16-byte development format is unsupported.
### Known issues
- Some r118/hello v173 hardware experienced a frozen display and visibly recovered after maintenance handoff. Root cause and a permanent fix remain unresolved; this release does not claim to fix it.
- Legacy Runtime has only 3,376 B remaining; further Runtime features require renewed size checks.
- Thermal flags use empirical thresholds without system calibration. A cleared flag does not establish measurement accuracy. Missing/failed AHT30 readings are invalid; the App has no environmental page.
### Validation
- make env-check passed using ESP-IDF v6.2.0 (allowed compatible commit a602e67b…) and GCC 15.2.0. make check ran 602 tests: 580 passed, 22 skipped. The initial sandbox run was blocked by local networking; the full rerun with network permission passed.
- Both Runtime/full hello layouts built and exported successfully. All 143 frozen SDK files verified. Independent GCC 15.2.0 builds of hello/minimal passed for both layouts; both hello packages matched release binaries byte for byte.
- Exported differences were checked against frozen v2.3. The complete App main entry is unchanged; host tests cover UV/GLASS/web factor paths and the environmental protocol. No device was connected or written.
- Frozen r122/hello v173 was not flashed for this release. Both layouts still need board checks for IAP→Runtime→App, App stop/replacement, sleep/wake, radio and sensor recovery, MQTT/TLS, HA/RTC and logging.
- Historical r120/r121 USB environmental reads and r121 boot recovery do not validate the final r122 20-byte protocol. Wi-Fi/BLE environmental reads, UV calibration readback/display consistency, reference accuracy and battery sleep current remain pending.

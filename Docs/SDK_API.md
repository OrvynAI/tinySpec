# Runtime API 开发约定

公开入口为 `include/runtime_api.h`，所有结构使用固定宽度字段，不暴露 ESP-IDF 类型。详细字段、单位、错误码和尺寸要求以随 SDK 冻结的头文件为准。

Wi-Fi/BLE/socket各操作的字段、单位和事件顺序见 [无线接口契约](RADIO.md)；发行版只保留该文的API部分，不包含历史App页面导航说明。

| 服务 | 接口 | 约定 |
| --- | --- | --- |
| 基础 | millis / sleep_ms / should_stop / log / key_pressed | 定期检查停止；日志字节只借用到调用返回，投递尽力而为 |
| 显示 | display_fill / display_get_info / display_draw | RGB565为本机uint16_t；绘图同步；ASCII与基础图形/位图 |
| 流式绘图 | display_stream_begin / acquire / submit / end | 只在App入口任务使用；Runtime双缓冲；submit/end后租约失效，提前退出也须end |
| 背光 | display_set_backlight / display_calibration_backlight | 0..1000；标定接口有120秒租约及特殊查询/释放值 |
| 测量 | sensor_cached / sensor_read | 缓存读取不启动曝光；同步读取有等待、超时与停止 |
| 曝光诊断 | sensor_fixed_gain / sensor_fixed_exposure / sensor_manual_exposure | 新鲜采集、阻塞且协作停止；结束恢复自动曝光；不要替代日常后台采样 |
| 频闪 | flicker_cached / flicker_focus | 完整窗口与同帧摘要；focus为后台采集优先级 |
| 光谱与光质 | spectrum_cached / light_quality_cached | 401点相对SPD；Ri/Ra、Duv、EML、CS、PPFD独立有效标记 |
| 植物 | plant_cached / plant_focus | 独立P01模型；focus开启后台推理；DLI12不是日累计 |
| 电源 | power_read | 后台1Hz缓存，电量为电压曲线估计 |
| 待机 | standby / take_sleep_state / save_sleep_state | 深睡不返回，重新启动；只有1字节App状态，读取一次 |
| 无线 | radio_scan / wifi_control / ble_control / net_control | 有界扫描或状态/事件轮询；无线控制只允许入口任务调用 |
| 记录 | recorder_control | 低功耗循环原始通道记录；RUN前关闭Wi-Fi/BLE；新镜像可能覆盖旧记录 |
| 设置 | settings_control | 入口任务调用；完整校验记录并持久提交后应用；当前字段围绕官方App |
| Flash | app_flash_info | 只读容量信息，free不是已擦除空间，不授予任意写权限 |

## 生命周期

App入口由Runtime任务执行。建议所有公开调用放在入口任务内；严格遵守头文件的单任务限制。App停止采用协作机制：循环检查 should_stop，阻塞接口处理 STOPPED，退出前停止活动、释放屏幕租约、关闭无线等资源，然后返回0。不得在入口返回后留下回调、任务或指向App代码/数据的引用。超时不会强制解除映射后覆盖仍在执行的代码。

App与Runtime共用地址空间，没有沙箱隔离。SDK未开放通用任务、堆分配、文件系统、任意NVS、TLS、GPIO/I²C/SPI；不调用私有驱动符号。后台传感器和电源服务由Runtime掌握采样节奏，重复读可能得到相同timestamp；按时间戳去重，不以读取次数作为采样次数。

多数缓存读取失败时保持输出不变；BUSY可能是尚无首帧或瞬时锁竞争。无线响应即使出错也可能包含原生status/errno，不能套用传感器规则。请求/响应不重叠，长度按头文件要求传递。无效哨兵值、valid位和flags须分别处理，0不等同无效。

Lux/XYZ/CCT/Duv、可配置首页Ra、谱推导光质Ra及植物模型的来源不同，不能混淆。模型ID和标定ID随读数提供。日常可见光为默认验证范围；精度结论只能覆盖实际验证的日光、室内照明、屏幕、手电筒等光源。频闪包含时钟与混叠限制，UV等工程估计不能据此承诺未验证精度。

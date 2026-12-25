# tinySpec SDK 开发与发行

## 工程维护者导出

从完整当前 App 构建，不以旧隔离 App 为模板：

```sh
make env-check
make check
make sdk-export SDK_OUTPUT=/absolute/path/to/new/tinyspec-sdk
```

`sdk-export` 分别构建 legacy 和 ble-v2 的 Runtime 与完整 hello，再从各自匹配 ELF 提取 App RAM 地址与架构参数，检查代码/常量窗口和包身份，导出双布局 `sdk.json`（format_version=2）。无论完整工程当前 LAYOUT 参数为何，SDK 都导出两套布局；任一布局失败不产生发行目录。地址及限制仍以 `targets/esp32c3/profile.json` 为源；不手填 RAM 地址，不修改 build 下生成文件。

导出目录必须不存在，失败不会留下半成品发行目录。使用明确允许清单，包含公开头文件、共享工具、完整 App 的 C/头文件/Web 源码和资源、最小示例、匹配固件与许可证。排除 Runtime/IAP 源码、Runtime ELF、数据库、逐台标定记录、USB备份、local.mk、私有配置和工作输出。App 的旧矩阵预览表在导出时放入 App include，并改成本地引用。

发行目录包含 `SHA256SUMS.json`（完整文件清单），以及 `firmware/legacy/`、`firmware/ble-v2/` 各自的 `runtime-build.json`（内部构建身份）、`app-package.json`、Runtime 二进制及预编译完整 hello。两套布局共用完整 App 源码，分别冻结 profile、RAM、架构和 Runtime 哈希。所有文件均以生成时的实际内容冻结；发布前在干净目录构建 hello 和 minimal。源码工作区和设备已安装版本须分别记录。

## 独立开发

在导出目录安装 `requirements.txt`。编译器版本从 `sdk.json` 读取；可使用 Espressif 工具安装器安装匹配的 RISC-V 工具链，将编译器放到 PATH 或传入 GCC 的绝对路径。构建只调用 GCC、链接器和 objdump，不检查 IDF 仓库或调用 idf.py。当前主机安装工具使用 POSIX 文件锁，支持 macOS/Linux；Windows 请使用带 USB 访问的 Linux 环境，尚无原生 Windows 支持。

```sh
make app-build APP=minimal GCC=/path/to/riscv32-esp-elf-gcc
make app-build APP=hello GCC=/path/to/riscv32-esp-elf-gcc
make app-install APP=hello PORT=/dev/cu.usbmodemXXXX
make app-start PORT=/dev/cu.usbmodemXXXX
make app-status PORT=/dev/cu.usbmodemXXXX
make monitor PORT=/dev/cu.usbmodemXXXX
```

也可安装预编译官方包：`make app-install PACKAGE=official PORT=...`。安装前校验本地布局，写入前再以设备真实 API、RAM 地址、capabilities 检查；旧 App 必须协作停止才会覆盖。

自建 App 放在 `apps/<name>/src/` 和 `include/`，入口为 `src/main.c` 的 `int app_main(const RuntimeApi *api)`。从 minimal 复制 manifest 和 app.ld，为 App 分配独立非零 app_id，再运行 `make app-build APP=<name>`；工具链由根 Makefile 共享。C 代码使用 freestanding 环境，只有共享 memory.c 的 memcpy/memset/memmove/memcmp，不能默认使用完整 libc、浮点数学库、ESP-IDF 或 FreeRTOS 符号。

`manifest.json` 指定 app_version、min_runtime_api、required_capabilities、stack_size 和 auto_start。默认构建两套布局，输出为 `build/layouts/<layout>/apps/<name>/<name>.xapp` 及哈希元数据；`LAYOUT=legacy` / `LAYOUT=ble-v2` 可只构建指定布局。安装默认自动识别设备布局，显式布局或自定义包与设备不匹配时在写入前拒绝；不执行重分区或 IAP 更新。当前 XAN3 不内嵌完整 profile，分发时应一并提供对应 SDK/profile 元数据，不跨产品混装。

## 兼容性与发布门槛

SDK 内每套布局与其各自一份确切 Runtime 二进制匹配，API版本、profile、RAM、映射窗口不能靠开发者手改规避校验。新 App 使用新 API 时提高 min_runtime_api。可选接口调用前检查 version、size 和函数指针；capabilities 仅表示设备功能，不能用作访问权限。

API函数表以追加为原则；既有字段的偏移和含义不得静默变化。改变固定尺寸请求/响应结构、RAM布局或ABI时更新 profile_id，重建 Runtime/App。不同 profile 是否可继续运行旧 App 要单独验证，不因相同 API 主版本便承诺二进制兼容。仅启动/RTC 契约或 Flash 分区及写入边界改变时更新 boot_profile_id 并更新 IAP；Runtime API 升级不得要求更新 IAP。

完整 hello 回归需保留 GLASS、P01、UV、Ra来源、按键/待机组合、电池反色与充电显示、热点Web。实板验证覆盖 IAP→Runtime→App 启动、App停止与替换、休眠/唤醒、无线与测量恢复，证据记入 BUILD_VALIDATION。发布说明应注明已完成的实板验证及待验证项。

## 独立 SDK 双仓库

完整工程保留原 Gitee 仓库，公开 SDK 在旁边的独立目录管理，禁止把完整工程的 Git 历史推送至 SDK 仓库。`sdk/` 只是发行模板，不能直接作为 SDK 仓库。

```sh
# 首次若远端已有内容，先 clone；空远端可由 sdk-sync 初始化 main
git clone git@github.com:OrvynAI/tinySpec.git ../tinyspec-sdk
make sdk-sync SDK_REPO=../tinyspec-sdk
```

`SDK_REPO` 必须在完整工程之外。同步前要求目标仓库干净且 origin 匹配；构建、导出和哈希验证通过后，只删除上一版清单拥有的过期文件，保留 `.git` 和其他仓库文件。导出文件与仓库自有文件冲突时停止。脚本不自动提交、打 tag、推送或连接设备。若同步后需要再次运行，先提交或移走目标目录的未提交修改。

发布前在独立目录执行 `make verify`，并用 sdk.json 要求的编译器构建 hello 和 minimal。检查 `git diff` 和 Runtime/App 实际版本后提交。SDK 自有代码许可见根目录 LICENSE，混合资源许可范围见 sdk/LICENSING.md。

仅调整导出/同步工具不涨 Runtime 号；若 Runtime 实现有新改动，仍按完整工程发布约定递增，重复构建同一发布不重复涨号。源码构建验证不代表实板已安装或验收。

### GitHub 与 Gitee 同步

SDK 的 GitHub 为 `git@github.com:OrvynAI/tinySpec.git`，Gitee 为 `git@gitee.com:orvyn/tinySpec.git`；完整工程的 Gitee 地址保持不变。独立 SDK 仓库保留 origin 的 GitHub fetch 地址，同时给 origin 配置两个 push URL：

```sh
# 在独立 SDK 仓库运行；以下 push URL 配置只需一次
git remote add gitee git@gitee.com:orvyn/tinySpec.git
git remote set-url --add --push origin git@github.com:OrvynAI/tinySpec.git
git remote set-url --add --push origin git@gitee.com:orvyn/tinySpec.git
git remote -v
# 提交 SDK 变更后，普通推送会依次更新两个仓库
git push origin main
# 也可从完整工程运行 make sdk-push SDK_REPO=../tinyspec-sdk
# 有发行 tag 时也明确推送至两个仓库
git push origin tag <tag-name>
```

两个服务之间不具备原子事务；任一推送失败时修复连接或历史分歧，再运行同一条普通推送即可，已同步的一端会显示 up-to-date。不要使用 force 或 mirror 推送覆盖远端。`make sdk-sync` 保留独立目录的 `.git`，因此后续导出不会丢失双仓库配置。新 clone 需要重新配置本地 push URL。

### 双仓库 Release

- 每次发行必须在 COS JSON 内保存详细中英文双语更新说明：`notes` 提供可直接显示的完整说明，`changelog` 按新增、改进、修复、兼容变化等分类列出条目，注明 Runtime/App 归属、具体行为变化、使用入口及适用范围；同时记录升级要求、已知问题和实际验证范围。与上一正式发行逐项核对，不用笼统文案或外链代替内容，不把源码变化当作已交付功能。GitHub/Gitee Release 说明与 JSON 中的事实保持一致。

- 每次 SDK 正式发行同时向 COS 发布该冻结 SDK 内的 Runtime `.bin` 和完整 hello App `.xapp`，并更新固定的 `firmware/latest.json`。COS 面向用户提供二进制下载；每项记录 SDK 标签关联及 Runtime/App 各自版本，详见 [COS 固件清单](https://tinspec-1391837347.cos.ap-guangzhou.myqcloud.com/firmware/latest.json)。必须从本次已验证 SDK 提取，不能重新构建另一份二进制作为同次发行。即使固件未变化也更新 SDK 发行关联，保留原 Runtime/App 版本号和哈希。
- GitHub/Gitee 正式 Release、GitHub Latest 及 COS 二进制公开下载都核验通过后，最后更新固定清单并核验。服务之间没有原子事务；任一环节失败不得宣称整次发行完成，沿用同一 SDK 标签补齐，不为重试重新涨号。

- 首发为 `v1.0`，常规 SDK 更新递增小版本（`v1.1`、`v1.2`…），有破坏性兼容变更时递增主版本并将小版本归零。以两边实际发布记录和标签为准。重复构建、验证与同一发行重试沿用原版本。
- AI 在主机检查、SDK 校验和独立构建通过并同步 SDK 提交后，使用指向同一 SDK 提交的标签，在 [GitHub](https://github.com/OrvynAI/tinySpec/releases) 和 [Gitee](https://gitee.com/orvyn/tinySpec/releases) 创建同名正式 Release（`prerelease=false`）。发布说明记录变更、Runtime/API/App 版本及验证范围。有发行附件时，两边使用同一份已验证文件。
- 每次正式发布新版 SDK 时，显式将 GitHub Release 设为 Latest。使用 GitHub Release API 时传入 `make_latest: "true"`，并在发布后确认 [GitHub Latest](https://github.com/OrvynAI/tinySpec/releases/latest) 指向本次发行标签。
- 发布前检查两边是否已有同名标签和 Release。若单边成功且标签指向预期提交，沿用同一版本补齐另一边；发现已存在的同名标签指向不同提交时，先查明冲突，禁止强制改标签或覆盖现有 Release。发布后核对两边标签指向、Release 状态和已上传附件，并报告链接。
- API 凭据从本机安全存储或被 Git 忽略的项目根目录 `.release-tokens.env` 读取。令牌只用于对应服务的认证，不写入 SDK、发布说明或构建日志。

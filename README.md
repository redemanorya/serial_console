# 串口调试平台 — 嵌入式串口调试

## Windows 下载与更新

在 GitHub Releases 的 Assets 中选择 Windows x64 安装包 `*-Windows-x64-Setup.exe` 或便携包 `*-Windows-x64.zip`，两者均附带 `.sha256` 校验文件。

安装版默认安装到 `%LOCALAPPDATA%\Programs\serial_console`，首次安装可自选目录。开始菜单和 Windows 已安装的应用中显示为 `serial console`。升级时关闭正在使用的串口会话和程序，再运行新版安装包覆盖安装。用户配置仍存放在 AppData 中。

从 v2.0.2 起，Windows 发行包可从「帮助 → 关于与更新」检查、下载并验证后续正式版。确认重启后更新到当前目录。安装版使用 Setup，便携版使用 ZIP。更新前请保存日志并结束占用程序文件的其他进程。旧版首次升级到 v2.0.2 仍需按原方式下载。

Windows 正式版优先读取 GitHub Releases 的 `releases/latest/download/latest.json`。清单缺失、格式异常、找不到对应的包或请求失败时，改查一次 GitHub Releases API。有效清单显示相同或更早的版本时不再请求 API。预发布版和其他平台沿用 API 检查。

启用「自动检查更新」后，启动时复用 24 小时内的成功结果。运行期间每天检查一次。后台失败只记日志，手动检查可跳过结果缓存。若服务返回限流信息，客户端在恢复时间前跳过对应来源，其他来源仍可使用。界面中的检查时间按本地时间显示。

### 安全校验

Windows 版可在「帮助 → 关于与更新 → 安全校验」查看结果。首帧显示约 1.5 秒后，后台验证包内清单的签名，并检查主程序、CLI、更新助手、`qt.conf` 和 `platforms/qwindows.dll`。点击「完整检查」可核对清单中全部发布文件。检查期间可取消，不会删除、修复或执行文件，也不会读取用户日志。清单外的新增文件不在检查范围内。

校验手动下载的软件包时，可拖入或选择保留原始文件名的 Windows x64 正式版 ZIP 或 Setup.exe。优先使用同目录的 `.sha256` 和 `.sha256.sig`，缺少时仅从该版本的 GitHub Release 获取缺少的附件，不上传本地软件包。没有签名的旧版无法确认来源。首次下载时请从可信发布页获取软件，自检依赖运行中的程序和内置公钥可信。

### 本地制作安装包

构建新版本前，在 `src/gui/qml/ReleaseNotes.js` 中按版本号（如 `v2.0.2`）填写分组说明，保留 `var notes =` 后的标准 JSON 格式。打包脚本和「关于与更新」共用这些说明。通过备用 API 发现更新时显示 GitHub Release 说明。

先在 MSYS2 UCRT64 中构建并运行 `bash package.sh`。脚本会在压缩前生成 `integrity.json` 并用已有发布密钥签名。两个文件都位于便携目录内，随 ZIP 和 Setup 一起分发。仅制作无签名的测试包时可使用 `UNSIGNED_TEST_BUILD=1 bash package.sh`，这种包无法通过软件自检。随后在 PowerShell 中使用 Inno Setup 6.7.4 的 `ISCC.exe` 制作安装包。传入与便携包一致的版本号。

```powershell
$package = @{
    Version = '2.0.2'
    PortableDirectory = '.\dist\SerialDebugPlatform-v2.0.2-Windows-x64-LogColor'
    Iscc = "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
}
.\deploy\build-installer.ps1 @package
```

便携包生成后，`deploy/write-update-manifest.ps1` 自动创建 UTF-8 的 `dist/latest.json`。将安装包输出到同一目录后，脚本会核对两个包和各自的 SHA-256，更新清单中的版本、生成时间、说明、文件名、字节数和摘要。请保留默认的 ZIP 顶层目录名（带 `-LogColor`）。

Windows 构建使用 .NET Framework 4.x 的 C# 编译器生成更新助手。正式发布时在持有匹配密钥的本机执行 `.\deploy\sign-update.ps1 -Version 2.0.2`。同一版本的 Release 需包含 `latest.json`、ZIP、Setup 和各自的 `.sha256`、`.sha256.sig` 共七个文件。客户端只从指定仓库下载，并用内置公钥验证校验文件的签名和包的 SHA-256。重新构建会改变校验值，不能混用不同构建的签名。仓库仅包含更新公钥，CI 无本地签名密钥，CI 产物需要补齐匹配签名才能用于在线安装。

## 多会话串口工作区

在「设置 → 串口会话」中选择同时打开的上限，默认 4 个，最多 8 个。6 个或 8 个会话分两排，其余数量单排显示。拖动竖分隔线调整相邻栏宽度，拖动双排之间的横分隔线调整两排高度。窗口较窄时可横向滚动，日志会跟随各栏宽度换行。

每栏的「TS」控制本会话的时间戳显示，设置随会话保存。通过栏位齿轮或右键「更改配置」打开串口参数表单，可拖动标题栏移动，也可拖动边缘或角落缩放。

### v2.0.2 串口操作

- 点击日志区域选中一栏，Ctrl+滚轮临时调整该栏字号，Ctrl+0 恢复默认。设置支持 10–36 px 字号和独立时间戳配色。
- 接收模式选择 HCI (H4) 后按协议长度分帧，点击查看字段。其他模式支持按空闲间隔、固定长度、HEX 分隔符分包。
- 混合日志保留「自动」或「文本」，在对应串口栏点击「HCI 解析」即可为已缓存和后续日志添加可展开的注释。选中文字后右键「解析选中数据」可单独解析。右键「清除解析结果」只关闭注释，复制、搜索、导出继续使用原文。
- 「信号」可操作 DTR、RTS，切换可能使设备复位。硬件流控时 RTS 由驱动管理。定时发送立即发出首条，断线或写入失败时停止。
- 新建或更改串口配置时可管理常用波特率和选择流控。
- v2.0.2 及以后配套 CLI 可用 `-p COM9 --wait-for "Ready" --timeout 10 --json` 等待新 RX，或使用 `--wait-hex "AA BB"`。可组合单次 `--send` 或 `--send-hex`。超时退出码 5。匹配按连续字节进行，完整帧仍需按协议验证。

## 何时调用此 Skill

在以下场景应主动使用本 skill：

- 嵌入式设备已通过串口连接 PC，需要**查看实时日志**判断运行状态
- 烧录固件后需要**验证启动过程**，确认有无复位循环、HardFault 或初始化失败
- 需要通过串口**发送测试命令**（如自定义串口通信协议帧、AT 指令等）并观察设备响应
- 需要在调试中**定位崩溃点**：设备反复复位或卡死，需通过日志缩小范围
- 用户提到“串口调试平台”“串口日志”“serial-debug”“看日志”“发命令测试”等关键词
- 用户已打开串口调试平台 GUI，需要配合 CLI 完成自动化操作

## GUI / CLI 分工原则

| 职责 | GUI | CLI |
|------|:---:|:---:|
| 创建/配置串口会话 | ✅ 主 | ✅ 辅助 |
| 实时查看日志 | ✅ 主 | ✅ 辅助 |
| 自动化测试 | ❌ | ✅ 主 |
| 批量发送命令 | ❌ | ✅ 主 |
| 日志导出 | ✅ | ✅ |
| 终端交互（SSH/CMD） | ✅ | ✅ |
| AI Agent 调用 | ❌ | ✅ 唯一 |

> **原则**: GUI 是给人看的，CLI 是给 AI/脚本用的。所有自动化操作必须走 CLI。

## 调用的核心工具

本 skill 全程通过 **Bash 工具** 调用 `serial-monitor-cli.exe` 与 GUI 交互。

| 工具 | 用途 | 说明 |
|------|------|------|
| **Bash** | 执行 CLI 命令 | 所有 `$CLI --xxx` 操作均通过 Bash 发出 |
| **Read** | 读取源码/配置文件 | 分析日志前查阅协议定义、引脚映射、调试配置 |
| **Grep** | 搜索代码 | 查找复位标志位定义、模块 TAG、协议命令 ID 等 |

> 本 skill **不使用** Python 串口库（pyserial）直接读写串口——当 GUI 连接 COM 口时，
> 串口被独占，只能通过 CLI IPC 通道操作。仅在 GUI 未运行时才考虑直接 Python 操作。

---

## 快速启动检查清单

每次新会话开始前，按顺序检查：

```bash
# 1. 确认 GUI 是否运行
"$CLI" --list

# 2. 若返回 "GUI 服务未运行"，启动 GUI
#    启动方式: 双击 serial-monitor.exe 或通过命令行启动

# 3. 确认目标串口已连接
"$CLI" --get-status
#    期望输出: [OK] (tab_index=N, type=serial)  — 表示已连接
#    若未连接: "$CLI" --connect COMX --baudrate 115200

# 4. 查看当前所有 Tab
"$CLI" --list-tabs
```

---

## 环境初始化

### 优先: 使用环境变量 (推荐)

在 Shell 配置 (`.bashrc`) 或会话开头设置:

```bash
# === 串口调试平台配置 ===
# 工具安装目录 (根据实际路径修改)
export EMBER_TOOL="/d/serial_console"
# MSYS2 UCRT64 路径
export MSYS2_UCRT="/d/msys64/ucrt64"

# 运行时 PATH
export PATH="${MSYS2_UCRT}/bin:${MSYS2_UCRT}/share/qt6/bin:${PATH}"
export QT_PLUGIN_PATH="${MSYS2_UCRT}/share/qt6/plugins"

# CLI 快捷方式（优先使用已验证的发布包）
RELEASE_DIR="${EMBER_TOOL}/dist/SerialDebugPlatform-v2.0.2-Windows-x64-LogColor"
CLI="${RELEASE_DIR}/serial-monitor-cli.exe"
GUI="${RELEASE_DIR}/serial-monitor.exe"
```

### 备选: Python 串口 (GUI 未运行时)

```bash
# pySerial 已安装在 MSYS2 Python 中
PYTHON="/d/msys64/ucrt64/bin/python"
```

> ⚠️ GUI 连接串口时，Python 直接打开同一 COM 口会报 `PermissionError`。此时必须走 CLI。

### 路径映射

| 组件 | 路径 |
|------|------|
| 工具安装目录 | `${EMBER_TOOL}/` |
| CLI 可执行文件 | `${RELEASE_DIR}/serial-monitor-cli.exe` |
| GUI 可执行文件 | `${RELEASE_DIR}/serial-monitor.exe` |
| Qt6 运行时 | `${MSYS2_UCRT}/bin/` |
| 日志缓冲区 | 10000 行 (GUI 内存中) |

---

## CLI 命令速查

### 状态与信息

| 命令 | 说明 |
|------|------|
| `$CLI --list` | 列出可用串口设备 |
| `$CLI --get-status` | 显示当前连接状态（含 Tab 索引、类型、RX/TX 统计） |
| `$CLI --get-logs N` | 获取最近 N 条日志，单次最多 500 条 |
| `$CLI --get-hci N -p PORT --json` | 只读查询最近 1–500 条缓存记录中的 HCI、ACL/L2CAP 和 LMP 帧，指定目标串口 |
| `$CLI --list-tabs` | 列出所有 Tab（串口/终端/SSH） |

### 连接管理

| 命令 | 说明 |
|------|------|
| `$CLI --connect PORT` | 通过 GUI 连接指定串口 |
| `$CLI --connect PORT --baudrate RATE` | 连接并指定波特率（支持自定义值如 `500000`） |
| `$CLI --switch-tab INDEX` | 切换到指定 Tab |
| `$CLI --close-tab INDEX` | 关闭指定 Tab |
| `$CLI --activate-window` | 激活（前置）GUI 窗口 |

### 数据发送

| 命令 | 说明 |
|------|------|
| `$CLI --send "text" -p PORT` | 发送文本（自动追加 CRLF） |
| `$CLI --send-hex "AA BB CC" -p PORT` | 发送 HEX 数据（空格分隔，大小写不敏感） |
| `$CLI --send-file FILE -p PORT` | 发送二进制文件（Base64 编码传输） |

### 日志控制

| 命令 | 说明 |
|------|------|
| `$CLI --clear` | 清空 GUI 日志缓冲区（需配合 `-p PORT`） |
| `$CLI --pause` | 暂停日志输出（日志继续缓冲但不刷新到 GUI） |
| `$CLI --resume` | 恢复日志输出 |
| `$CLI -p PORT -f "KEYWORD"` | 实时监听 + 过滤关键词 |
| `$CLI -p PORT --hex` | HEX 显示模式（原始字节可视化） |
| `$CLI -p PORT --json` | JSON 输出模式（每行一个 JSON 对象，供 AI 解析） |
| `$CLI -p PORT -o FILE` | 监听并同时保存日志到文件 |
| `$CLI -p PORT --no-timestamp` | 不显示时间戳 |

### 终端管理

| 命令 | 说明 |
|------|------|
| `$CLI --create-terminal [SHELL]` | 创建本地终端 Tab（默认 cmd.exe），返回 tab_index |
| `$CLI --create-ssh TARGET` | 创建 SSH 终端（`user@host` 格式） |
| `$CLI --ssh-host HOST --ssh-user USER` | SSH 连接参数（替代 `--create-ssh TARGET`） |
| `$CLI --ssh-port PORT` | SSH 端口（默认 22） |
| `$CLI --terminal-input TEXT --tab-index N` | 向终端 Tab N 发送文本（自动追加 `\r\n`） |
| `$CLI --subscribe-tab INDEX` | 订阅终端 Tab 输出 → 进入终端交互模式 |
| `$CLI --subscribe-tab INDEX --raw-output` | 终端交互 + 原始字节模式（完整 ANSI 体验） |

---

## 交互模式

### 串口交互模式 (`--cli`)

```bash
"$CLI" -p COM7 --cli
```

进入后可用命令：

| 命令 | 说明 |
|------|------|
| `help` / `h` / `?` | 显示帮助 |
| `connect PORT [BAUD]` | 连接串口 |
| `disconnect` / `disc` | 断开串口 |
| `status` / `s` | 查看连接状态 |
| `list` / `ls` | 列出可用串口 |
| `tabs` | 列出所有 Tab |
| `tab N` | 切换活动 Tab |
| `close N` | 关闭 Tab N |
| `send TEXT` | 发送文本（自动追加 CRLF） |
| `sendhex HEX` | 发送 HEX 数据 |
| `sendfile FILE` | 发送二进制文件 |
| `clear` / `c` | 清空日志 |
| `filter KW` | 设置过滤关键词 |
| `hex` / `text` | 切换 HEX/文本显示模式 |
| `timestamp` / `ts` | 切换时间戳显示 |
| `export FILE` | 导出日志为 JSON |
| `term [SHELL]` | 创建本地终端 Tab |
| `ssh USER@HOST [PORT]` | 创建 SSH 终端 Tab |
| `sub N` | 订阅终端 Tab → 切换到终端交互模式 |
| `input TEXT` | 向当前终端发送文本 |
| `quit` / `q` | 退出 CLI（GUI 继续运行） |
| *直接输入任意文本* | 自动作为串口数据发送 |

### 终端交互模式 (`--subscribe-tab`)

```bash
"$CLI" --subscribe-tab 0
```

进入后，直接输入即可向终端发送命令。特殊命令以 `:` 开头：

| 命令 | 说明 |
|------|------|
| `:help` / `:h` | 显示帮助 |
| `:tabs` | 列出所有 Tab |
| `:tab N` | 切换并订阅 Tab N |
| `:close N` | 关闭 Tab N |
| `:sub N` | 订阅 Tab N 输出 |
| `:unsub` | 取消订阅 |
| `:raw` | 切换原始字节输出模式 |
| `:quit` / `:q` | 退出（仅 `:q`，`q` 会发送到终端） |
| *直接输入任意文本* | 自动发送到终端（自动追加 `\r\n`） |

---

## 调试工作流

### 1. 建立连接

```bash
# 确认 GUI 已连接目标串口
"$CLI" --get-status

# 如未连接，通过 CLI 连接（串口需要确认实际串口，这里以 `COM5` 为例，并且支持自定义波特率）
"$CLI" --connect COM5 --baudrate 115200
```

### 2. 抓取并分析启动日志

```bash
# 清空旧日志后等待设备启动
"$CLI" --clear
sleep 3

# 获取启动日志
"$CLI" --get-logs 80
```

**日志分析关注点**（通用，也可以根据开发者具体说明进行判断）：

| 检查项 | 判断方法 |
|--------|---------|
| 是否反复复位 | 相同启动日志周期性出现 |
| 复位原因 | 查找复位标志寄存器打印（如 `Reset Flag = 0x...`） |
| 系统时钟是否正确 | 查找 `SystemCoreClock` 或时钟配置日志 |
| 外设初始化是否完成 | 查找各模块 init / power-on 日志 |
| 是否有 HardFault / assert | 查找异常、错误关键字 |

> **经验**: 如果启动日志有规律地中断并重复，说明存在看门狗或其他周期性复位。
> 中断点之后到复位之间的代码即为阻塞/崩溃位置。

### 3. 添加定位日志

如果启动日志不足以定位问题，在可疑代码路径中添加调试打印：

```c
// 嵌入式调试打印示例 (根据实际平台调整 printf / SEGGER_RTT / UART)
printf("[TRACE] function_name: checkpoint N\n");
```

重新编译烧录后回到步骤 2，根据新增日志缩小问题范围。

### 4. 发送测试命令

> ⚠️ **执行到本步骤时，主动向用户询问以下信息**：
>
> 1. **通信协议格式** — 帧头、长度、命令字、校验方式？（以Hex发送还是ASCII形式发送）
> 2. **当前可用的 COM 口号和波特率** — 使用 `$CLI --list` 确认
> 3. **需要测试的具体命令列表** — 按优先级排列
> 4. **每发一条命令后的等待时间** — 设备处理命令需要多久？
> 5. **预期的正常响应格式** — 返回值范围、状态码含义？

**通用发送模板**（待根据实际协议调整）：

```bash
# 清空旧日志
"$CLI" --clear

# 发送测试命令
"$CLI" --send-hex "<帧头> <命令> <长度> <数据> <校验>" -p <PORT>

# 等待设备处理
sleep 2

# 检查响应
"$CLI" --get-logs 20
```

**批量测试模板**：

```bash
CLI="${EMBER_TOOL}/build/bin/serial-monitor-cli.exe"
PORT="COM5"

# 定义测试命令列表（格式: "描述:HEX数据"）
COMMANDS=(
    "PING:AA 55 00 01 00 01"
    "VERSION:AA 55 F0 01 00 F1"
)

for entry in "${COMMANDS[@]}"; do
    desc="${entry%%:*}"
    hex="${entry##*:}"
    echo "=== $desc ==="
    "$CLI" --send-hex "$hex" -p "$PORT"
    sleep 1
    "$CLI" --get-logs 8
done
```

### 5. 验证响应

在返回的日志中确认：
- 命令是否被正确解析（查找命令名/ID 对应的日志）
- 响应帧是否返回（二进制响应可能在日志中显示为乱码，这是正常的——`FF 55` 在文本模式下显示为 `�U`）
- 业务逻辑是否正确执行（查找对应的功能模块日志）

---

## 高级功能

### 快捷命令和发送记录

在串口分栏的发送栏打开「命令」。快捷命令支持名称、备注、HEX 或文本格式，以及文本行尾。点击命令条目可填入发送栏，点击条目旁的「发送」可直接发送到面板标题标注的串口。

在「快捷命令」页点击「导出」，逐条勾选或全选后，可将选中的命令保存为 UTF-8 JSON。点击「导入」并选择该文件，校验通过后会按文件顺序追加命令，同名条目各自保留。

发送记录按串口保存，默认每个串口 30 条，可在「发送记录」中调整上限。GUI 或 CLI 成功发送的文本和 HEX 都会记入记录。可以从记录回填发送栏或存为快捷命令。

### 自定义波特率

创建会话或更改配置时，波特率下拉框末尾有"自定义..."选项。选中后可手动输入任意波特率值（1 ~ 2^31-1），无上限限制。

CLI 也支持任意波特率：

```bash
"$CLI" --connect COM7 --baudrate 500000   # 自定义波特率
"$CLI" --connect COM7 --baudrate 2000000   # 高速波特率
```

### 更改串口配置 (无需重建会话)

右键 Tab 标签 → **"更改配置"** → 断开串口 → 弹出配置窗口（可修改串口号/波特率/数据位/校验位/停止位）→ 保存后自动重连，日志中插入 `--- 已重连 @ 波特率 数据位校验位停止位 ---` 分隔线。取消则用旧参数重连。

### 蓝牙日志解析

`"$CLI" --get-hci 120 -p COM9 --json` 通过 IPC 读取指定会话，独立于 GUI 解析开关。`data.frames` 按原始顺序返回，`row` 是本次查询窗口内从 0 开始的首行。`line_count` 标明跨行数，`complete=false` 表示数据不足。`raw` 为提取的协议字节，原始串口字节仍可通过 `--get-logs` 的 `raw_hex` 获取。

`complete=true` 只表示长度满足要求。请另看 `validation` 与 `warnings`。旧版 GUI 没有这些字段时，应按未校验处理。

| `validation` | 含义 |
|---|---|
| `incomplete` | 字节不足，暂不检查参数 |
| `unchecked` | 已识别帧，尚无对应参数校验规则 |
| `valid` | 本工具检查的参数符合范围 |
| `invalid` | 参数越界或使用了保留值，具体原因见 `warnings` 数组 |

本轮按 [Bluetooth Core 7.0 LMP 参数表](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core_v7.0/out/en/br-edr-controller/link-manager-protocol-lmp--specification.html) 检查 `Key_Size` 和 `Power_Adj_Req`。例如 `LMTX:20 15` 长度完整，但按操作码 16 解读时 `key_size=21`，超出 7–16 字节的范围。界面用橙色标出“参数异常”，展开可查看原始字节和原因。功率回复 `Power_Adj_Rsp` 仅解码三个调制模式的状态，保留位非零时单独列出，校验状态为 `unchecked`。

可选的 `context_hint` 是推测。对于带链路编号的 `<CT-I>` 功率控制日志，解析器回看最多 4 行、250 毫秒。它会核对升功率（`FE 1F 01`、`INC`）或降功率（`FE 1F 00`、`DEC`）的请求及可见的 `cur`、`rst` 数值。方向矛盾、端口变化、重连、记录缺口或其他事务都会阻止关联。单独查询一行时仍会报告参数异常。

带 LMP 标记的已知指令若被其他带标签的日志打断，`mixed_log=true`，界面显示“疑似日志混入”。`raw` 仅包含混入前的协议字节，缺字节时保留 `complete=false` 和 `validation=incomplete`。对可识别的 `<CT-I>` SET_AFH 片段，仅在同端口、同一时间戳且连续的后 4 行内查找纯 HEX 续行。拼接长度和参数检查通过时，`candidate_raw` 单独给出候选字节，原文、行数和后续日志均不变。

HCI 混行也遵循以上规则。带 `TX`、`RX`、`H4` 或 `HCI` 标记的日志中，解析器需要先读到已知的命令操作码、事件码或可识别的 ACL 句柄，再遇到调试标签才会提示混行。若长度字段尚未收全，`header_incomplete=true`，此时 `expected_size` 仅表示帧头所需字节数。候选必须来自一条纯 HEX 续行，符合 H4 长度及已覆盖的字段检查。ACL 仅对带完整 L2CAP 数据的首片提供候选。缺少端口、时间戳或连续记录的选区只提示混行。

例如下列三行来自同一批接收数据。

```text
TX:01 03 14 <CT-I> 0lad9
02 00 08
RX:04 0e 07 01 03 14 00 00 08 f3
```

第一行显示 Read Link Quality，保留 `raw=01 03 14` 和 `complete=false`。候选为 `01 03 14 02 00 08`。对于 Read Link Quality 和 Read RSSI，解析器用同批相邻的完整请求或成功的命令完成事件核对操作码和连接句柄。两者一致时显示依据，发现冲突时撤回候选。第三行仍独立显示链路质量 243。候选不会写回原文、导出文件或串口。

跳频校验依据 [LMP 参数表](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core_v7.0/out/en/br-edr-controller/link-manager-protocol-lmp--specification.html) 和 [基带规范 §2.3.1](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core_v7.0/out/en/br-edr-controller/baseband--bb--specification.html)。

- `SET_AFH` 检查 27 位偶数时刻和模式。启用时检查信道图保留位及至少 20 个使用信道，关闭时忽略信道图。无法从单帧判断切换时刻相对控制器当前时钟是否合适。
- `CHANNEL_CLASSIFICATION` 按 40 组统计 79 个信道。最后一组仅代表信道 78。分类值 2 会触发告警并列出涉及的信道。`good_channels`、`bad_channels`、`unknown_channels` 和 `reserved_channels` 均按信道数统计。

### 日志导出格式

GUI 设置 → 日志导出 → 可选 JSON 或纯文本格式。切换后无需重启 GUI 即可生效。

---

## JSON 输出模式

`--json` 标志使 CLI 输出机器可解析的 JSON，适合 AI Agent 消费：

```bash
# 获取日志的 JSON 格式
"$CLI" --json --get-logs 5
```

### 日志条目结构

```json
{
  "timestamp": "17:51:12.366",
  "level": "INFO",
  "text": "TAS5751M: PowerOn done",
  "raw_hex": "54 41 53 35 37 35 31 4D 3A 20 ...",
  "port": "COM7"
}
```

### 状态查询结构

```json
{
  "success": true,
  "data": {
    "port": "COM7",
    "connected": true,
    "tab_index": 0,
    "type": "serial",
    "buffer_size": 5234,
    "rx_bytes": 12345,
    "tx_bytes": 678
  }
}
```

---

## 常见问题排查

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| CLI 返回 exit 127 | PATH 缺少 Qt DLL | 确认 `${MSYS2_UCRT}/bin` 在 PATH 中 |
| `--get-status` 返回 `GUI 服务未运行` | GUI 未启动 | 启动 `serial-monitor.exe` |
| `--get-status` 返回无连接 | 串口未连接 | GUI 中右键会话 → 连接；或 `$CLI --connect COMX` |
| `--send-hex` 成功但无响应 | 设备未运行或协议不匹配 | 检查日志是否有周期性复位，确认协议帧格式 |
| `--send-hex` 成功但无响应 | 波特率不匹配 | 检查设备实际波特率，使用 `--baudrate` 指定正确值 |
| 日志出现 `�U` 等乱码 | HEX 未开启时的二进制数据 | 正常现象，加 `--hex` 查看原始字节 |
| Python 直接打开串口报 PermissionError | GUI 已占用该 COM 口 | 通过 CLI 发送，或关闭 GUI 连接 |
| `--subscribe-tab` 退出后 GUI 打印乱码 | 终端输出被重定向 | 使用 `:quit` 正常退出，而非 `Ctrl+C` |

---

## AI 自动化流程参考

### 场景: 固件烧录后自动验证

```bash
# 1. 确认连接
"$CLI" --get-status

# 2. 清空旧日志
"$CLI" --clear

# 3. 触发设备复位 (根据实际硬件调整)
"$CLI" --send-hex "AA 55 11 01 00 12" -p COM7

# 4. 等待启动完成
sleep 3

# 5. 抓取启动日志
"$CLI" --json --get-logs 100

# 6. AI 解析 JSON 输出，检查关键日志
```

### 场景: 远程终端持久化操作

```bash
# 1. 创建终端
TAB_IDX=$("$CLI" --json --create-terminal bash | jq '.data.tab_index')

# 2. 订阅终端输出 (进入交互模式)
"$CLI" --subscribe-tab "$TAB_IDX"

# 3. 发送命令 (通过 --terminal-input)
"$CLI" --terminal-input "ls -la" --tab-index "$TAB_IDX"
"$CLI" --terminal-input "cd /project && make" --tab-index "$TAB_IDX"

# 4. 完成后关闭
"$CLI" --close-tab "$TAB_IDX"
```

---

## 版本信息

| 项目 | 值 |
|------|-----|
| 工具名称 | 串口调试平台 |
| 版本 | 2.0.2 |
| 平台 | Windows 10 x64+ |
| 运行时 | Qt 6.11, MSYS2 UCRT64 |
| IPC 名称 | `serial_monitor_ipc` |

# 串口调试平台 — 嵌入式串口调试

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
RELEASE_DIR="${EMBER_TOOL}/dist/SerialDebugPlatform-v2.0.0-rc1-Windows-x64-LogColor"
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
| CLI 可执行文件 | `${EMBER_TOOL}/dist/SerialDebugPlatform-v2.0.0-rc1-Windows-x64-LogColor/serial-monitor-cli.exe` |
| GUI 可执行文件 | `${EMBER_TOOL}/dist/SerialDebugPlatform-v2.0.0-rc1-Windows-x64-LogColor/serial-monitor.exe` |
| Qt6 运行时 | `${MSYS2_UCRT}/bin/` |
| 日志缓冲区 | 10000 行 (GUI 内存中) |

---

## CLI 命令速查

### 状态与信息

| 命令 | 说明 |
|------|------|
| `$CLI --list` | 列出可用串口设备 |
| `$CLI --get-status` | 显示当前连接状态（含 Tab 索引、类型、RX/TX 统计） |
| `$CLI --get-logs N` | 获取最近 N 条日志（缓冲区上限 10000 行） |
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

## 高级功能 (v2.0.0-rc1)

### 自定义波特率

创建会话或更改配置时，波特率下拉框末尾有"自定义..."选项。选中后可手动输入任意波特率值（1 ~ 2^31-1），无上限限制。

CLI 也支持任意波特率：

```bash
"$CLI" --connect COM7 --baudrate 500000   # 自定义波特率
"$CLI" --connect COM7 --baudrate 2000000   # 高速波特率
```

### 更改串口配置 (无需重建会话)

右键 Tab 标签 → **"更改配置"** → 断开串口 → 弹出配置窗口（可修改串口号/波特率/数据位/校验位/停止位）→ 保存后自动重连，日志中插入 `--- 已重连 @ 波特率 数据位校验位停止位 ---` 分隔线。取消则用旧参数重连。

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
| 版本 | 2.0.0-rc1 |
| 平台 | Windows 10 x64+ |
| 运行时 | Qt 6.11, MSYS2 UCRT64 |
| IPC 名称 | `serial_monitor_ipc` |

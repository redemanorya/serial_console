# 串口调试平台 — 嵌入式串口调试
对应skill.md见仓库：https://github.com/redemanorya/serial_console_skill.git

## 下载和更新

Windows x64 可以在发布页下载安装包 `*-Setup.exe` 或便携包 `*-Windows-x64.zip`。两个包均附 SHA-256 文件。安装版可运行新版安装包覆盖更新，便携版可解压 ZIP 后从同一目录启动 GUI 和 CLI。 [GitHub Releases](https://github.com/redemanorya/serial_console/releases)

应用内「工具 → 设置 → 检查更新」会提示可用版本并提供发布页入口。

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

> **原则**: GUI 是给开发者看的，CLI 是给 AI agent用的。所有自动化操作必须走 CLI。

## 高级功能

### 多会话串口工作区

在「设置 → 串口会话」中调整同时打开的上限，默认 4 个，最多 8 个。6 个和 8 个会话分两排，其余数量单排展示。每排可拖动竖分隔线调整栏宽，双排可拖动横分隔线调整行高。日志随栏宽自动换行。

每栏的「TS」独立控制时间戳，偏好随会话保存。调低上限后，已打开的会话会继续运行。

### 快捷命令和发送记录

在串口分栏的发送栏打开「命令」。快捷命令支持文本和 HEX，可保存名称、备注及文本行尾。发送记录按串口保存，默认每个串口保留 30 条，可从记录回填发送栏或存为命令。

点击「导出」后可逐条勾选或全选，保存为 UTF-8 JSON。点击「导入」选取文件，校验通过后按文件顺序追加。同名命令各自保留。

### 自定义波特率

创建会话时，可用波特率下拉框的「自定义…」输入波特率。在「更改配置」中，可选择预设值或直接输入波特率。

CLI 也支持任意波特率：

```bash
"$CLI" --connect COM7 --baudrate 500000   # 自定义波特率
"$CLI" --connect COM7 --baudrate 2000000   # 高速波特率
```

### 更改串口配置 (无需重建会话)

点击会话栏的齿轮，或右键选择「更改配置」，可修改串口号、波特率、数据位、校验位和停止位。拖动标题栏移动弹窗，拖动边缘或角落缩放。编辑期间维持原连接，保存后按新参数重连，并在日志中标记。

### 日志导出格式

GUI 设置 → 日志导出 → 可选 JSON 或纯文本格式。切换后无需重启 GUI 即可生效。

---

## JSON 输出模式

`--json` 标志使 CLI 输出机器可解析的 JSON，适合 AI Agent 消费：

```bash
# 获取日志的 JSON 格式
"$CLI" --json --get-logs 5
```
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
| 版本 | 2.0.1 |
| 平台 | Windows 10 x64+ |
| 运行时 | Windows 发布包内置 Qt 6 |
| IPC 名称 | `serial_monitor_ipc` |

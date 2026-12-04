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

### 快捷命令和发送记录

在串口分栏的发送栏打开「命令」。快捷命令支持文本和 HEX，可保存名称、备注及文本行尾。发送记录按串口保存，默认每个串口保留 30 条，可从记录回填发送栏或存为命令。

点击「导出」后可逐条勾选或全选，保存为 UTF-8 JSON。点击「导入」选取文件，校验通过后按文件顺序追加。同名命令各自保留。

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
| 版本 | 2.0.0 |
| 平台 | Windows 10 x64+ |
| 运行时 | Windows 发布包内置 Qt 6 |
| IPC 名称 | `serial_monitor_ipc` |

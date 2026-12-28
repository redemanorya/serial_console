# 串口调试平台开发与交付说明

## 项目信息

| 项目 | 内容 |
|------|------|
| 产品名 | 串口调试平台 |
| 当前版本 | 2.0.2 |
| 语言标准 | C++17 |
| UI | Qt 6 QML / Qt Quick Controls 2 |
| 构建系统 | CMake 3.16+ / Ninja |
| 许可证 | MIT |
| 已验证平台 | Windows 10 x64+，MSYS2 UCRT64 |

工程名为 `serial_console`。Windows 安装版在开始菜单中显示为“serial console”。

## Windows 构建依赖

在 MSYS2 UCRT64 环境安装：

```bash
pacman -S --needed \
  mingw-w64-ucrt-x86_64-toolchain \
  mingw-w64-ucrt-x86_64-cmake \
  mingw-w64-ucrt-x86_64-ninja \
  mingw-w64-ucrt-x86_64-qt6-base \
  mingw-w64-ucrt-x86_64-qt6-declarative \
  mingw-w64-ucrt-x86_64-qt6-serialport \
  mingw-w64-ucrt-x86_64-rapidjson \
  mingw-w64-ucrt-x86_64-spdlog \
  mingw-w64-ucrt-x86_64-fmt
```

## 构建和测试

```bash
./scripts/make.sh rebuild
```

等价的手动命令：

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=ON
cmake --build build --parallel 8
ctest --test-dir build --output-on-failure
```

主要构建产物：

- `build/bin/serial-monitor.exe`：GUI。
- `build/bin/serial-monitor-cli.exe`：CLI，通过 IPC 操作 GUI 中的会话。
- `build/bin/serial-update.exe` 用于验证并应用 Windows 更新。构建需要 .NET Framework 4.x 编译器。
- Windows 的六组 CTest 覆盖串口日志、蓝牙界面、CLI 通信、连接向导、屏幕取色和更新校验。

## 打包发布

完成 Release 构建后，在持有发布密钥的机器上使用 MSYS2 UCRT64 构建便携版。

```bash
bash package.sh
```

在 PowerShell 中按 [README](README.md#本地制作安装包) 构建安装包并签署两份校验文件。正式版附件包括 `latest.json`、Windows x64 ZIP 和 Setup.exe，以及两个包各自的 `.sha256` 和 `.sha256.sig`。使用同一套已验证的构建。无发布密钥时可用 `UNSIGNED_TEST_BUILD=1 bash package.sh` 制作测试包。

源码交付包不应包含 `.git/`、`build*/`、部署临时目录或 `dist/` 二进制产物。二进制包与源码包分别分发。

## 更新检查

Windows 正式版优先读取最新 Release 下的 `latest.json`，读取失败时回退到 GitHub Releases API。自动检查复用 24 小时内的成功结果。手动检查跳过结果缓存，并遵守各更新源的限流时间。

构建参数 `SERIAL_UPDATE_REPOSITORY` 定义更新源，默认使用 `redemanorya/serial_console`。正式版由维护者上传本地签名包。CI 的 Windows 测试包缺少签名，不能覆盖正式版。

## 目录说明

| 路径 | 用途 |
|------|------|
| `src/` | GUI、CLI 和核心库源码 |
| `tests/` | 串口日志与 IPC 测试 |
| `resources/` | 应用图标和运行资源 |
| `cmake/` | CMake 查找模块 |
| `scripts/` | 构建和启动脚本 |
| `dist/` | 便携版和发布压缩包，不进入源码包 |

## 发布前检查

1. 更新 `CMakeLists.txt`、Inno Setup 配置和发布说明中的版本号。
2. 从空的 `build/` 目录完成 Release 构建。
3. 运行全部 CTest 测试。
4. 运行 `package.sh`，再从 `dist` 目录启动 GUI/CLI 验证。
5. 计算并核对 SHA-256。
6. 使用实际板卡完成基本收发、持续日志、断线重连和目标协议验证。

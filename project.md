# 串口调试平台开发与交付说明

## 项目信息

| 项目 | 内容 |
|------|------|
| 产品名 | 串口调试平台 |
| 当前版本 | 2.0.0-rc2 |
| 语言标准 | C++17 |
| UI | Qt 6 QML / Qt Quick Controls 2 |
| 构建系统 | CMake 3.16+ / Ninja |
| 许可证 | MIT |
| 已验证平台 | Windows 10 x64+，MSYS2 UCRT64 |

内部 CMake 工程名仍为 `EmberInterDebugTool`，用于保持旧配置和升级兼容；用户界面、文档和发布包统一使用“串口调试平台”。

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
- `build/bin/serial_log_tests.exe`、`cli_ipc_tests.exe`：测试程序。

## 打包发布

完成 Release 构建后，在 MSYS2 UCRT64 中运行：

```bash
./package.sh
```

输出：

- `dist/SerialDebugPlatform-v2.0.0-rc1-Windows-x64-LogColor/`：固定便携目录，GUI 和 CLI 路径随版本更新保持一致。
- `dist/SerialDebugPlatform-v2.0.0-rc2-Windows-x64.zip`：二进制发布包，文件名随版本更新。
- 同名 `.sha256`：压缩包校验值。

源码交付包不应包含 `.git/`、`build*/`、部署临时目录或 `dist/` 二进制产物。二进制包与源码包分别分发。

## 更新检查

Windows 便携版启用自动检查后在每次启动时查询一次 GitHub Releases，也可在设置中手动检查。发现兼容的新版时会显示版本、发布说明和发布页入口，用户可择时下载并替换便携版。RC 版可以发现更新的 RC 或正式版，正式版只提示正式版。

构建参数 `SERIAL_UPDATE_REPOSITORY` 定义更新源，默认使用 `redemanorya/serial_console`。公开 Release 需附带 `*-Windows-x64.zip`，建议同时上传同名 `.sha256`。Windows CI 根据发布标签设置 `SERIAL_APP_VERSION`，使用 `package.sh` 生成 ZIP 和校验文件。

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

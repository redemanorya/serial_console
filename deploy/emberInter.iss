; 串口调试平台 - Inno Setup 安装脚本
; 用法: 完成 package.sh 后，在 deploy 目录运行 ISCC emberInter.iss

#define MyAppName "串口调试平台"
#define MyAppCnName "串口调试平台"
#define MyAppVersion "2.0.0-rc2"
#define MyAppPublisher "EmberInter"
#define MyAppExeName "serial-monitor.exe"

[Setup]
AppId={{B8F7A3D2-9C4E-4A1B-8F6D-3E2C5A7B9D1F}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
; 保留旧安装目录以支持原位升级并沿用现有配置。
DefaultDirName={commonpf32}\EmberInterDebugTool
DefaultGroupName=串口调试平台
AllowNoIcons=yes
OutputDir=..\dist
OutputBaseFilename=SerialDebugPlatform-Setup-{#MyAppVersion}
Compression=lzma
SolidCompression=yes
WizardStyle=modern
PrivilegesRequired=admin
DisableProgramGroupPage=yes
SetupIconFile=..\resources\icons\app.ico
UninstallDisplayIcon={app}\serial-monitor.exe

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式"; GroupDescription: "快捷方式:"; Flags: checkedonce

[Files]
Source: "..\dist\SerialDebugPlatform-v2.0.0-rc1-Windows-x64-LogColor\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\串口调试平台 (GUI)"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"
Name: "{group}\串口调试平台 (CLI)"; Filename: "{app}\serial-monitor-cli.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\串口调试平台"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "启动 串口调试平台"; Flags: nowait postinstall skipifsilent shellexec

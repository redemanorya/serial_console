; 串口调试平台 Windows x64 安装脚本。通过 build-installer.ps1 传入版本和载荷目录。

#ifndef ReleaseVersion
#error Missing ReleaseVersion. Use build-installer.ps1.
#endif
#ifndef PayloadDir
#error Missing PayloadDir. Use build-installer.ps1.
#endif

#define MyAppName "serial console"
#define MyAppPublisher "EmberInter"
#define MyAppExeName "serial-monitor.exe"

[Setup]
AppId={{B8F7A3D2-9C4E-4A1B-8F6D-3E2C5A7B9D1F}
AppName={#MyAppName}
AppVersion={#ReleaseVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\serial_console
DefaultGroupName={#MyAppName}
PrivilegesRequired=lowest
MinVersion=10.0
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
DisableProgramGroupPage=yes
CloseApplications=yes
RestartApplications=no
OutputDir=..\dist
OutputBaseFilename=SerialDebugPlatform-v{#ReleaseVersion}-Windows-x64-Setup
Compression=lzma
SolidCompression=yes
WizardStyle=modern
SetupIconFile=..\resources\icons\app.ico
UninstallDisplayName={#MyAppName}
UninstallDisplayIcon={app}\{#MyAppExeName}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式"; Flags: unchecked

[Files]
Source: "{#PayloadDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "启动 {#MyAppName}"; Flags: nowait postinstall skipifsilent

; GoodyBox 安装程序脚本（Inno Setup 6）
; 打包源：build/Release（完整运行环境：exe + Qt 运行库 + 插件 + RapidOCR 引擎）
; 编译：ISCC.exe packaging\GoodyBox.iss

#define MyAppName "GoodyBox"
; 版本单源 = CMakeLists.txt project()：发版时用 ISCC /DMyAppVersion=x.y.z 传入
; CMake 里的同一版本号，此处 #define 仅为缺省兜底（未传 /D 时编译用）
#ifndef MyAppVersion
#define MyAppVersion "0.8.0"
#endif
; 构建时间戳进文件名：修复期间版本号未变，同名包易新旧混淆
#define BuildStamp GetDateTimeString("yyyymmdd_hhnn", "", "")
#define MyAppPublisher "GoodyBox"
#define MyAppExeName "GoodyBox.exe"
#define MyAppAssocName "GoodyBox 截图"
#define SourceDir "..\build\Release"
; T-074 M3 的 dsh 运行时联网下载步骤已随 v0.6.0 摘除：T-078 起对话主界面
; 切换为官方 DeepSeek Harness 桌面端，node/dsh npm 运行时退役；桌面端改由
; GoodyBox 应用内安装向导按需下载静默装（T-083），本安装器不联网

[Setup]
; AppId 沿用发版历史 GUID：同产品升级链连续（安装过旧版的机器原地升级）
AppId={{01FA8E05-78BD-4319-9057-8EFB7C998BD7}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir=..\dist
OutputBaseFilename=GoodyBox-Setup-{#MyAppVersion}-{#BuildStamp}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
SetupIconFile=GoodyBox.ico
UninstallDisplayIcon={app}\GoodyBox.exe
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
UninstallDisplayName={#MyAppName}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

; build/Release 即完整运行目录（含 RapidOCR 引擎与 Qt 插件），整体递归复制；
; 排除单元测试程序与开发运行残留：GoodyBox.ini（含本机 API Key，严禁打包；
; 数据身份与品牌解耦，配置文件名不随品牌改名）、
; webview2-data/tempGoodyBox/crash（用户数据与转储）、*.pdb/*.exp/*.lib（符号
; 与链接产物）、*.log/dbg_run.txt/t_out.txt（调试残留）
[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Excludes: "goodybox_domain_tests.exe,GoodyBox.ini,webview2-data,tempGoodyBox,crash,*.pdb,*.exp,*.lib,*.log,dbg_run.txt,t_out.txt"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "GoodyBox.ico"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; IconFilename: "{app}\GoodyBox.ico"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; IconFilename: "{app}\GoodyBox.ico"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

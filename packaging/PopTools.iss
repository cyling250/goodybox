; PopTools 安装程序脚本（Inno Setup 6）
; 打包源：build/Release（完整运行环境：exe + Qt 运行库 + 插件 + RapidOCR 引擎）
; 编译：ISCC.exe packaging\PopTools.iss

#define MyAppName "PopTools"
#define MyAppVersion "0.6.0"
; 构建时间戳进文件名：修复期间版本号未变，同名包易新旧混淆
#define BuildStamp GetDateTimeString("yyyymmdd_hhnn", "", "")
#define MyAppPublisher "PopTools"
#define MyAppExeName "PopTools.exe"
#define MyAppAssocName "PopTools 截图"
#define SourceDir "..\build\Release"
; T-074 M3 的 dsh 运行时联网下载步骤已随 v0.6.0 摘除：T-078 起对话主界面
; 切换为官方 DeepSeek Harness 桌面端，node/dsh npm 运行时退役；桌面端改由
; PopTools 应用内安装向导按需下载静默装（T-083），本安装器不联网
#define WebView2BootstrapperUrl "https://go.microsoft.com/fwlink/?linkid=2124701"

[Setup]
AppId={{01FA8E05-78BD-4319-9057-8EFB7C998BD7}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir=..\dist
OutputBaseFilename=PopTools-Setup-{#MyAppVersion}-{#BuildStamp}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
SetupIconFile=PopTools.ico
UninstallDisplayIcon={app}\PopTools.exe
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
UninstallDisplayName={#MyAppName}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

; build/Release 即完整运行目录（含 RapidOCR 引擎与 Qt 插件），整体递归复制；
; 排除单元测试程序与开发运行残留：PopTools.ini（含本机 API Key，严禁打包）、
; webview2-data/tempPopTools/crash（用户数据与转储）、*.pdb/*.exp/*.lib（符号
; 与链接产物）、*.log/dbg_run.txt/t_out.txt（调试残留）、dsh_poc.exe（已退役）
[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Excludes: "poptools_domain_tests.exe,PopTools.ini,webview2-data,tempPopTools,crash,*.pdb,*.exp,*.lib,*.log,dbg_run.txt,t_out.txt,dsh_poc.exe"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "PopTools.ico"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; IconFilename: "{app}\PopTools.ico"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; IconFilename: "{app}\PopTools.ico"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent


; ============================================================
; T-074 M3：安装过程联网装配 WebView2。官方 DeepSeek Harness 桌面端不在
; 安装器编排：由 PopTools 应用内安装向导按需下载静默装（T-083）。
; ============================================================
[Code]

procedure ExecPs(const FileName: String; var ResultCode: Integer);
begin
  Exec('powershell.exe', '-NoProfile -ExecutionPolicy Bypass -File "' +
       ExpandConstant(FileName) + '"', '', SW_SHOW, ewWaitUntilTerminated, ResultCode);
end;

// WebView2 运行时检测（Win11 自带；Win10 早期版本缺失时装 Evergreen 引导器）
procedure EnsureWebView2();
var
  PsFile, Script: String;
  ResultCode: Integer;
begin
  if RegKeyExists(HKLM, 'SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}') or
     RegKeyExists(HKCU, 'SOFTWARE\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}') then
    exit;
  WizardForm.StatusLabel.Caption := '正在安装 WebView2 运行时（约 2MB）...';
  WizardForm.ProgressGauge.Style := npbstMarquee;
  try
    PsFile := ExpandConstant('{tmp}\install_webview2.ps1');
    Script :=
      '$ErrorActionPreference = "Stop";' + #13#10 +
      'Invoke-WebRequest -Uri "' + ExpandConstant('{#WebView2BootstrapperUrl}') + '" -OutFile "' +
      ExpandConstant('{tmp}\webview2setup.exe') + '";' + #13#10 +
      'Start-Process -FilePath "' + ExpandConstant('{tmp}\webview2setup.exe') + '" -ArgumentList "/silent /install" -Wait;';
    SaveStringToFile(ExpandConstant(PsFile), Script, False);
    ExecPs(PsFile, ResultCode);
  except
    // WebView2 缺失不阻断（Win11 自带；失败机器首启 dsh 状态页会提示）
  end;
  WizardForm.ProgressGauge.Style := npbstNormal;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then
  begin
    EnsureWebView2();
  end;
end;

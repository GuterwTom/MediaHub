; MediaHub Windows 安装包脚本（Inno Setup 6/7 通用）
; 用法：ISCC.exe MediaHub.iss                （版本默认 1.0.0）
;       ISCC.exe "/DMyAppVersion=1.0.1" MediaHub.iss
; 或统一走：.\package.ps1 -Installer [-Version 1.0.1]
; 源目录固定取 dist\MediaHub-<版本>-win64（即 package.ps1 的绿色版产物）

#ifndef MyAppName
  #define MyAppName "MediaHub"
#endif

#ifndef MyAppVersion
  #define MyAppVersion "1.0.0"
#endif

#define MyAppPublisher "MediaHub"
#define MyAppExeName "MediaHub.exe"
#define SrcDir "..\dist\MediaHub-" + MyAppVersion + "-win64"

[Setup]
AppId={{8F3A6C2E-5D41-4B77-9E2A-7C4B1D9E3A61}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\MediaHub
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
OutputDir=..\dist
OutputBaseFilename=MediaHub-{#MyAppVersion}-setup
SetupIconFile=..\assets\icon\mediahub.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
MinVersion=10.0
AllowNoIcons=yes
DisableWelcomePage=no
LicenseFile=

[Languages]
Name: "chinese"; MessagesFile: "compiler:Languages\ChineseSimplified.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "vcredist"; Description: "安装 VC++ 运行库（首次使用必需，已装过可跳过）"; GroupDescription: "运行环境:"; Flags: checkedonce

[Files]
Source: "{#SrcDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\卸载 {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\_运行库\vc_redist.x64.exe"; Parameters: "/install /quiet /norestart"; StatusMsg: "正在安装 VC++ 运行库..."; Flags: waituntilterminated runhidden; Tasks: vcredist
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: filesandordirs; Name: "{app}\logs"

[Code]
// 卸载时提示：用户数据（浏览历史、设置、WebView2 缓存）默认保留
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usPostUninstall then
  begin
    if MsgBox('是否一并删除 MediaHub 的用户数据（浏览历史、设置、登录状态、缓存）？' + #13#10 +
              '选择“否”将保留这些数据，重新安装后可继续使用原设置。',
              mbConfirmation, MB_YESNO) = IDYES then
    begin
      DelTree(ExpandConstant('{userappdata}\MediaHub'), True, True, True);
      DelTree(ExpandConstant('{localappdata}\MediaHub'), True, True, True);
      RegDeleteKeyIncludingSubkeys(HKCU, 'Software\MediaHub');
    end;
  end;
end;

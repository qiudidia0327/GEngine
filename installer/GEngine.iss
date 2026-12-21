; GEngine Windows installer script (Inno Setup 6.5+)
; Build with scripts\build_installer.ps1 (stages release files and calls ISCC.exe).
;
; Preprocessor defines supplied by build_installer.ps1:
;   MyVersion  - e.g. 4.2.0
;   StageDir   - absolute path to the staged release tree
;   OutputDir  - absolute path to the dist directory

#ifndef MyVersion
  #define MyVersion "4.2.0"
#endif
#ifndef StageDir
  #define StageDir "..\build_agent\installer\stage"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif

[Setup]
AppId={{6C2E9B7A-4F3D-4E8B-9A51-8E2F0B7C2800}
AppName=GEngine
AppVersion={#MyVersion}
AppVerName=GEngine {#MyVersion}
AppPublisher=GEngine
AppComments=GEngine 游戏引擎 — 游戏引擎，难点消失
VersionInfoVersion={#MyVersion}
VersionInfoProductName=GEngine
VersionInfoProductVersion={#MyVersion}
VersionInfoDescription=GEngine {#MyVersion} 安装程序
VersionInfoCompany=GEngine
DefaultDirName={autopf}\GEngine
DefaultGroupName=GEngine
DisableProgramGroupPage=yes
DisableWelcomePage=no
AllowNoIcons=yes
LicenseFile=LICENSE.txt
OutputDir={#OutputDir}
OutputBaseFilename=GEngine-Setup-{#MyVersion}
SetupIconFile=..\assets\branding\ge-icon.ico
UninstallDisplayIcon={app}\bin\GEEditor.exe
UninstallDisplayName=GEngine {#MyVersion}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
WizardSizePercent=110
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
ShowLanguageDialog=no
CloseApplications=yes
RestartApplications=no
SetupLogging=yes

[Languages]
Name: "chinesesimplified"; MessagesFile: "ChineseSimplified.isl"

[Messages]
WelcomeLabel1=欢迎安装 GEngine {#MyVersion}
WelcomeLabel2=本向导将引导您完成 GEngine 游戏引擎 {#MyVersion} 的安装。%n%nGEngine 是一款轻量、开源、节点式的游戏引擎：界面直观，支持蓝图与 Lua 脚本，内置 AI 助手与 MCP 支持，并可一键打包独立 Windows 游戏。%n%n继续前请关闭其他正在运行的应用程序。点击“下一步”开始。
LicenseLabel=请在继续安装前阅读以下许可与说明。
SelectDirLabel3=安装程序将把 GEngine {#MyVersion} 安装到下面的文件夹中。%n%n如需更改位置，点击“浏览”。建议保留默认路径以避免权限问题。
SelectComponentsLabel2=请选择要安装的组件；取消勾选可跳过不需要的内容（CLI 命令行 gengine、MCP 与捆绑 Python 均可按需选择）。点击“下一步”继续。
SelectTasksLabel2=请选择安装程序要执行的附加任务，然后点击“下一步”。%n%n“安装时自动配置 stdio MCP”会把 .mcp.json 写入安装目录；“在桌面创建 MCP 一键启动快捷方式”仅在勾选 MCP 组件时显示，双击即可拉起本地 MCP HTTP 服务。
FinishedLabel=GEngine {#MyVersion} 已安装完成。%n%n勾选下方选项可立即启动 GEngine 编辑器或 MCP HTTP 服务；若已安装 CLI 组件，可在新终端中运行 gengine --version 验证。点击“完成”结束安装向导。

[Types]
Name: "full"; Description: "完整安装（推荐）"
Name: "custom"; Description: "自定义安装"; Flags: iscustom

[Components]
Name: "core"; Description: "GEngine 编辑器与运行时（必需）"; Types: full custom; Flags: fixed
Name: "cli"; Description: "命令行工具 gengine（GEngine-CLI 与全局 gengine 命令，加入用户 PATH）"; Types: full custom
Name: "examples"; Description: "示例模板与文档（templates、docs）"; Types: full custom
Name: "mcp"; Description: "MCP AI 开发支持（stdio 配置、HTTP 启停脚本、一键安装脚本）"; Types: full custom
Name: "python"; Description: "捆绑 Python 3.12 Embedded（系统没有 Python 时供 MCP 使用，约 25 MB）"; Types: full custom

[Tasks]
Name: "startmenuicon"; Description: "创建开始菜单快捷方式"; GroupDescription: "附加任务："
Name: "desktopicon"; Description: "创建桌面快捷方式"; GroupDescription: "附加任务："; Flags: unchecked
Name: "mcp_stdio"; Description: "安装时自动配置 stdio MCP（写入 .mcp.json）"; GroupDescription: "MCP 组件："; Components: mcp
Name: "desktopmcpicon"; Description: "在桌面创建“GEngine MCP 一键启动”快捷方式（双击启动 MCP HTTP 服务）"; GroupDescription: "MCP 组件："; Components: mcp

[Files]
; --- Core editor / runtime (required) ---
Source: "{#StageDir}\bin\*"; DestDir: "{app}\bin"; Excludes: "GEngine-CLI.exe,gengine.cmd"; Components: core; Flags: ignoreversion recursesubdirs createallsubdirs
; --- Optional CLI component: gengine command on PATH ---
Source: "{#StageDir}\bin\GEngine-CLI.exe"; DestDir: "{app}\bin"; Components: cli; Flags: ignoreversion
Source: "{#StageDir}\bin\gengine.cmd"; DestDir: "{app}\bin"; Components: cli; Flags: ignoreversion
Source: "{#StageDir}\assets\*"; DestDir: "{app}\assets"; Components: core; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#StageDir}\README.md"; DestDir: "{app}"; Components: core; Flags: ignoreversion
Source: "{#StageDir}\CHANGELOG.md"; DestDir: "{app}"; Components: core; Flags: ignoreversion
Source: "{#StageDir}\LICENSE.txt"; DestDir: "{app}"; Components: core; Flags: ignoreversion
Source: "{#StageDir}\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Components: core; Flags: ignoreversion
; CMakeLists.txt is the engine-root marker used by ge::paths::EngineRoot() (along with assets\).
Source: "{#StageDir}\CMakeLists.txt"; DestDir: "{app}"; Components: core; Flags: ignoreversion

; --- Examples & docs ---
Source: "{#StageDir}\templates\*"; DestDir: "{app}\templates"; Components: examples; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#StageDir}\docs\*"; DestDir: "{app}\docs"; Components: examples; Flags: ignoreversion recursesubdirs createallsubdirs

; --- MCP component ---
Source: "{#StageDir}\tools\mcp\*"; DestDir: "{app}\tools\mcp"; Components: mcp; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#StageDir}\scripts\install_mcp.ps1"; DestDir: "{app}\scripts"; Components: mcp; Flags: ignoreversion
Source: "{#StageDir}\scripts\start_mcp_http.ps1"; DestDir: "{app}\scripts"; Components: mcp; Flags: ignoreversion
Source: "{#StageDir}\scripts\notify_env_change.ps1"; DestDir: "{app}\scripts"; Components: cli; Flags: ignoreversion
Source: "{#StageDir}\安装MCP.bat"; DestDir: "{app}"; Components: mcp; Flags: ignoreversion
Source: "{#StageDir}\启动MCP服务.bat"; DestDir: "{app}"; Components: mcp; Flags: ignoreversion
Source: "{#StageDir}\停止MCP服务.bat"; DestDir: "{app}"; Components: mcp; Flags: ignoreversion
Source: "{#StageDir}\查看MCP状态.bat"; DestDir: "{app}"; Components: mcp; Flags: ignoreversion

; --- Optional bundled Python Embedded ---
Source: "{#StageDir}\python\*"; DestDir: "{app}\python"; Components: python; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\GEngine 编辑器"; Filename: "{app}\bin\GEEditor.exe"; Parameters: "--no-agent"; WorkingDir: "{app}"; Components: core; Tasks: startmenuicon
Name: "{group}\GEngine 命令行 (CLI)"; Filename: "{app}\bin\GEngine-CLI.exe"; WorkingDir: "{app}"; Comment: "GEngine 通用命令行工具（交互模式，非 AI 客户端）"; Components: cli; Tasks: startmenuicon
Name: "{group}\用户手册（README）"; Filename: "{app}\README.md"; Components: core; Tasks: startmenuicon
Name: "{group}\MCP 一键安装（生成 .mcp.json）"; Filename: "{app}\安装MCP.bat"; WorkingDir: "{app}"; Components: mcp; Tasks: startmenuicon
Name: "{group}\启动 MCP HTTP 服务"; Filename: "{app}\启动MCP服务.bat"; WorkingDir: "{app}"; Components: mcp; Tasks: startmenuicon
Name: "{group}\停止 MCP HTTP 服务"; Filename: "{app}\停止MCP服务.bat"; WorkingDir: "{app}"; Components: mcp; Tasks: startmenuicon
Name: "{group}\卸载 GEngine"; Filename: "{uninstallexe}"; Components: core; Tasks: startmenuicon
Name: "{userdesktop}\GEngine"; Filename: "{app}\bin\GEEditor.exe"; Parameters: "--no-agent"; WorkingDir: "{app}"; Components: core; Tasks: desktopicon
Name: "{userdesktop}\GEngine MCP 一键启动"; Filename: "{app}\启动MCP服务.bat"; WorkingDir: "{app}"; IconFilename: "{app}\bin\GEEditor.exe"; Components: mcp; Tasks: desktopmcpicon

[Run]
Filename: "{app}\bin\GEEditor.exe"; Parameters: "--no-agent"; WorkingDir: "{app}"; Description: "立即启动 GEngine 编辑器"; Flags: nowait postinstall skipifsilent; Components: core
Filename: "powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File ""{app}\scripts\start_mcp_http.ps1"""; WorkingDir: "{app}"; Description: "立即启动 MCP HTTP 服务（http://127.0.0.1:8765/mcp）"; Flags: runhidden nowait postinstall skipifsilent unchecked; Components: mcp
Filename: "powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File ""{app}\scripts\notify_env_change.ps1"""; WorkingDir: "{app}"; Flags: runhidden nowait; Components: cli

[Registry]
Root: HKA; Subkey: "Software\GEngine"; ValueType: string; ValueName: "InstallPath"; ValueData: "{app}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\GEngine"; ValueType: string; ValueName: "Version"; ValueData: "{#MyVersion}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\GEngine"; ValueType: string; ValueName: "EditorExe"; ValueData: "{app}\bin\GEEditor.exe"; Flags: uninsdeletekey

[UninstallRun]
Filename: "powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File ""{app}\scripts\notify_env_change.ps1"""; Flags: runhidden; Components: cli; RunOnceId: "CliEnvNotify"

[UninstallDelete]
Type: files; Name: "{app}\.mcp.json"
Type: filesandordirs; Name: "{app}\build_agent"
Type: filesandordirs; Name: "{app}\build"
Type: filesandordirs; Name: "{app}\logs"
Type: filesandordirs; Name: "{app}\.autosave"
Type: files; Name: "{app}\user_settings.json"
Type: files; Name: "{app}\editor_layout.ini"

[Code]
function NeedsAddPath(Param: string): Boolean;
var
  PathValue: string;
begin
  Result := True;
  if not RegQueryStringValue(HKCU, 'Environment', 'Path', PathValue) then Exit;
  if Pos(';' + Lowercase(Param) + ';', ';' + Lowercase(PathValue) + ';') > 0 then
    Result := False;
end;

procedure AddCliToUserPath();
var
  PathValue, BinDir: string;
begin
  BinDir := ExpandConstant('{app}\bin');
  if not RegQueryStringValue(HKCU, 'Environment', 'Path', PathValue) then
    PathValue := '';
  if Pos(';' + Lowercase(BinDir) + ';', ';' + Lowercase(PathValue) + ';') > 0 then Exit;
  if Trim(PathValue) = '' then
    PathValue := BinDir
  else
    PathValue := PathValue + ';' + BinDir;
  RegWriteExpandStringValue(HKCU, 'Environment', 'Path', PathValue);
  Log('CLI: added ' + BinDir + ' to user PATH');
end;

procedure RemoveCliFromUserPath();
var
  PathValue, NewPath, Part: string;
  Rest: string;
  P: Integer;
  BinDir: string;
begin
  if not RegQueryStringValue(HKCU, 'Environment', 'Path', PathValue) then Exit;
  BinDir := Lowercase(ExpandConstant('{app}\bin'));
  Rest := PathValue;
  NewPath := '';
  while Rest <> '' do
  begin
    P := Pos(';', Rest);
    if P = 0 then
    begin
      Part := Rest;
      Rest := '';
    end
    else
    begin
      Part := Copy(Rest, 1, P - 1);
      Rest := Copy(Rest, P + 1, Length(Rest));
    end;
    if Trim(Part) <> '' then
    begin
      if Lowercase(Trim(Part)) <> BinDir then
      begin
        if NewPath <> '' then NewPath := NewPath + ';';
        NewPath := NewPath + Trim(Part);
      end;
    end;
  end;
  if NewPath <> PathValue then
    RegWriteExpandStringValue(HKCU, 'Environment', 'Path', NewPath);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
    RemoveCliFromUserPath();
end;

function CheckPythonPath(const P: String): String;
begin
  Result := '';
  if (P <> '') and FileExists(P) and (Pos('DoubaoWork', P) = 0) and (Pos('sandbox_runtime', P) = 0) then
    Result := P;
end;

function PythonInDir(const Dir: String): String;
begin
  Result := '';
  if Dir <> '' then
    Result := CheckPythonPath(AddBackslash(Dir) + 'python.exe');
end;

function TryRegistryPython(const Ver: String): String;
var S: String;
begin
  Result := '';
  if RegQueryStringValue(HKCU, 'Software\Python\PythonCore\' + Ver + '\InstallPath', 'ExecutablePath', S) then
  begin
    Result := CheckPythonPath(S);
    if Result <> '' then Exit;
  end;
  if RegQueryStringValue(HKCU, 'Software\Python\PythonCore\' + Ver + '\InstallPath', '', S) then
  begin
    Result := PythonInDir(S);
    if Result <> '' then Exit;
  end;
  if RegQueryStringValue(HKLM, 'Software\Python\PythonCore\' + Ver + '\InstallPath', 'ExecutablePath', S) then
  begin
    Result := CheckPythonPath(S);
    if Result <> '' then Exit;
  end;
  if RegQueryStringValue(HKLM, 'Software\Python\PythonCore\' + Ver + '\InstallPath', '', S) then
  begin
    Result := PythonInDir(S);
    if Result <> '' then Exit;
  end;
end;

function FindInPathPython(): String;
var PathEnv, Dir, Candidate: String;
    P: Integer;
begin
  Result := '';
  PathEnv := GetEnv('PATH');
  while PathEnv <> '' do
  begin
    P := Pos(';', PathEnv);
    if P = 0 then
    begin
      Dir := PathEnv;
      PathEnv := '';
    end
    else
    begin
      Dir := Copy(PathEnv, 1, P - 1);
      Delete(PathEnv, 1, P);
    end;
    Dir := Trim(Dir);
    if (Length(Dir) >= 2) and (Copy(Dir, 1, 1) = '"') and (Copy(Dir, Length(Dir), 1) = '"') then
      Dir := Copy(Dir, 2, Length(Dir) - 2);
    if Dir <> '' then
    begin
      Candidate := CheckPythonPath(AddBackslash(Dir) + 'python.exe');
      if Candidate <> '' then
      begin
        Result := Candidate;
        Exit;
      end;
    end;
  end;
end;

function FindSystemPython(): String;
begin
  Result := PythonInDir(ExpandConstant('{localappdata}\Programs\Python\Python314'));
  if Result <> '' then Exit;
  Result := PythonInDir(ExpandConstant('{localappdata}\Programs\Python\Python313'));
  if Result <> '' then Exit;
  Result := PythonInDir(ExpandConstant('{localappdata}\Programs\Python\Python312'));
  if Result <> '' then Exit;
  Result := PythonInDir(ExpandConstant('{localappdata}\Programs\Python\Python311'));
  if Result <> '' then Exit;
  Result := PythonInDir(ExpandConstant('{localappdata}\Programs\Python\Python310'));
  if Result <> '' then Exit;
  Result := PythonInDir(ExpandConstant('{localappdata}\Programs\Python\Python39'));
  if Result <> '' then Exit;

  Result := PythonInDir('C:\Python314');
  if Result <> '' then Exit;
  Result := PythonInDir('C:\Python313');
  if Result <> '' then Exit;
  Result := PythonInDir('C:\Python312');
  if Result <> '' then Exit;
  Result := PythonInDir('C:\Python311');
  if Result <> '' then Exit;
  Result := PythonInDir('C:\Python310');
  if Result <> '' then Exit;

  Result := TryRegistryPython('3.14');
  if Result <> '' then Exit;
  Result := TryRegistryPython('3.13');
  if Result <> '' then Exit;
  Result := TryRegistryPython('3.12');
  if Result <> '' then Exit;
  Result := TryRegistryPython('3.11');
  if Result <> '' then Exit;
  Result := TryRegistryPython('3.10');
  if Result <> '' then Exit;
  Result := TryRegistryPython('3.9');
  if Result <> '' then Exit;

  Result := FindInPathPython();
end;

procedure ConfigureMcp();
var
  Python, Script, Params, Bundled: String;
  ResultCode: Integer;
  Ok: Boolean;
begin
  if not WizardIsComponentSelected('mcp') then Exit;
  if not WizardIsTaskSelected('mcp_stdio') then Exit;

  Script := ExpandConstant('{app}\scripts\install_mcp.ps1');
  if not FileExists(Script) then
  begin
    MsgBox('未找到 MCP 安装脚本：' + Script + #13#10 + '可稍后重新运行安装程序或手动配置 MCP。', mbError, MB_OK);
    Exit;
  end;

  Python := FindSystemPython();
  if Python = '' then
  begin
    Bundled := ExpandConstant('{app}\python\python.exe');
    if FileExists(Bundled) then
      Python := Bundled;
  end;

  if Python = '' then
  begin
    MsgBox('未检测到 Python 3.8+，因此尚未生成 .mcp.json。' + #13#10#13#10 +
           'MCP 服务需要 Python 才能运行。您可以：' + #13#10 +
           '  1) 从 https://www.python.org/downloads/ 安装 Python（勾选 Add python.exe to PATH）；' + #13#10 +
           '  2) 重新运行本安装程序并勾选“捆绑 Python 3.12 Embedded”组件；' + #13#10 +
           '  3) 安装好 Python 后，双击安装目录中的“安装MCP.bat”即可一键完成配置。' + #13#10#13#10 +
           'GEngine 编辑器与模板仍可正常使用。', mbInformation, MB_OK);
    Exit;
  end;

  Log('MCP: configuring stdio server with Python: ' + Python);
  Params := '-NoProfile -ExecutionPolicy Bypass -File "' + Script + '" -PythonExe "' + Python + '" -SmokeTest -Force';
  Ok := Exec('powershell.exe', Params, ExpandConstant('{app}'), SW_HIDE, ewWaitUntilTerminated, ResultCode);
  if (not Ok) or (ResultCode <> 0) then
  begin
    if not Ok then
      MsgBox('无法启动 PowerShell 来配置 MCP。' + #13#10 + '安装完成后可双击安装目录中的“安装MCP.bat”重试。', mbError, MB_OK)
    else
      MsgBox('MCP 配置脚本返回错误码 ' + IntToStr(ResultCode) + '。' + #13#10 + '安装完成后可双击安装目录中的“安装MCP.bat”重试。', mbError, MB_OK);
  end
  else
    Log('MCP: .mcp.json configured successfully');
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
  begin
    ConfigureMcp();
    if WizardIsComponentSelected('cli') then
      AddCliToUserPath();
  end;
end;
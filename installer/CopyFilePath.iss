#define AppVersion "2.0.0"
#define AppClsid "{E1D2A05C-09CC-4922-9C63-55B4277A8951}"
#define AppClsidEscaped "{{E1D2A05C-09CC-4922-9C63-55B4277A8951}"
#define HandlerKey "Software\Classes\AllFilesystemObjects\shellex\ContextMenuHandlers\CopyFilePath_E1D2A05C"
#define ClassKey "Software\Classes\CLSID\" + AppClsidEscaped
#define ClassKeyRaw "Software\Classes\CLSID\" + AppClsid
#define RunKey "Software\Microsoft\Windows\CurrentVersion\Run"
#define RunName "CopyFilePathHotkey_E1D2A05C"

[Setup]
AppId={{A3853F81-7642-4C81-A260-B604D9021473}
AppName=CopyFilePath
AppVersion={#AppVersion}
AppPublisher=CopyFilePath contributors
DefaultDirName={localappdata}\Programs\CopyFilePath
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
SetupArchitecture=x64
MinVersion=10.0
OutputDir=..\release
OutputBaseFilename=CopyFilePath-Setup-v{#AppVersion}-x64
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=no
RestartApplications=no
ChangesAssociations=yes
UninstallDisplayName=CopyFilePath
UsePreviousTasks=no

[Languages]
Name: "chinesesimplified"; MessagesFile: "compiler:Languages\ChineseSimplified.isl"

[Types]
Name: "full"; Description: "完整安装"
Name: "custom"; Description: "自定义安装"; Flags: iscustom

[Components]
Name: "menu"; Description: "资源管理器右键菜单"; Types: full custom
Name: "hotkey"; Description: "Ctrl+B / Ctrl+Shift+B 快捷键（登录后运行后台程序）"; Types: full custom

[Files]
Source: "..\dist\CopyFilePath.dll"; DestDir: "{app}\versions\{#AppVersion}"; DestName: "CopyFilePath.dll"; Flags: onlyifdoesntexist uninsrestartdelete
Source: "..\dist\CopyFilePathHotkey.exe"; DestDir: "{app}\versions\{#AppVersion}"; Flags: onlyifdoesntexist uninsrestartdelete
Source: "..\licenses\COPYING.MinGW-w64-runtime.txt"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "..\licenses\COPYING.GPL-3.0.txt"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "..\licenses\COPYING.GCC-Runtime-Exception.txt"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}\licenses"; DestName: "LICENSE-CopyFilePath.txt"; Flags: ignoreversion

[Registry]
Root: HKCU; Subkey: "{#ClassKey}"; ValueType: string; ValueName: ""; ValueData: "CopyFilePath"; Flags: uninsdeletekey
Root: HKCU; Subkey: "{#ClassKey}\InprocServer32"; ValueType: string; ValueName: ""; ValueData: "{app}\versions\{#AppVersion}\CopyFilePath.dll"
Root: HKCU; Subkey: "{#ClassKey}\InprocServer32"; ValueType: string; ValueName: "ThreadingModel"; ValueData: "Apartment"
Root: HKCU; Subkey: "{#HandlerKey}"; ValueType: string; ValueName: ""; ValueData: "{#AppClsidEscaped}"; Flags: uninsdeletekey; Components: menu
Root: HKCU; Subkey: "{#RunKey}"; ValueType: string; ValueName: "{#RunName}"; ValueData: """{app}\versions\{#AppVersion}\CopyFilePathHotkey.exe"""; Flags: uninsdeletevalue; Components: hotkey

[Run]
Filename: "{app}\versions\{#AppVersion}\CopyFilePathHotkey.exe"; Flags: nowait skipifsilent; Components: hotkey
Filename: "{app}\versions\{#AppVersion}\CopyFilePathHotkey.exe"; Flags: nowait; Components: hotkey; Check: WizardSilent

[Code]
const
  InstanceName = 'Local\CopyFilePathHotkey.E1D2A05C.Instance';
  SYNCHRONIZE_ACCESS = $00100000;
function OpenMutexW(Access: Cardinal; InheritHandle: Boolean; Name: String): THandle;
  external 'OpenMutexW@kernel32.dll stdcall';
function CloseHandle(Handle: THandle): Boolean;
  external 'CloseHandle@kernel32.dll stdcall';

function InstanceRunning: Boolean;
var M: THandle;
begin
  M := OpenMutexW(SYNCHRONIZE_ACCESS, False, InstanceName);
  Result := M <> 0;
  if Result then CloseHandle(M);
end;

function InitializeSetup: Boolean;
var Current, AllowedPrefix: String;
begin
  Result := False;
  AllowedPrefix := ExpandConstant('{localappdata}\Programs\CopyFilePath\versions\');
  if RegQueryStringValue(HKCU, '{#ClassKeyRaw}\InprocServer32', '', Current) then begin
    if CompareText(Copy(Current, 1, Length(AllowedPrefix)), AllowedPrefix) <> 0 then begin
      MsgBox('检测到旧版或其他位置的 CopyFilePath。为避免覆盖，请先使用旧版自带卸载程序卸载，再运行安装包。', mbError, MB_OK);
      exit;
    end;
  end else if RegKeyExists(HKCU, '{#ClassKeyRaw}') then begin
    MsgBox('检测到不完整的现有注册项，安装已停止。', mbError, MB_OK);
    exit;
  end;
  if RegKeyExists(HKCU, '{#HandlerKey}') then begin
    if not RegQueryStringValue(HKCU, '{#HandlerKey}', '', Current) then begin
      MsgBox('检测到不完整的同名右键注册项，安装已停止。', mbError, MB_OK);
      exit;
    end;
    if CompareText(Current, '{#AppClsid}') <> 0 then begin
      MsgBox('检测到不属于本程序的同名右键注册项，安装已停止。', mbError, MB_OK);
      exit;
    end;
  end;
  if RegValueExists(HKCU, '{#RunKey}', '{#RunName}') then begin
    if not RegQueryStringValue(HKCU, '{#RunKey}', '{#RunName}', Current) then begin
      MsgBox('检测到无效的同名启动项，安装已停止。', mbError, MB_OK);
      exit;
    end;
    if CompareText(Copy(Current, 1, Length(AllowedPrefix) + 1), '"' + AllowedPrefix) <> 0 then begin
      MsgBox('检测到不属于本安装位置的同名启动项，安装已停止。', mbError, MB_OK);
      exit;
    end;
  end;
  Result := True;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = wpSelectComponents) and not (WizardIsComponentSelected('menu') or WizardIsComponentSelected('hotkey')) then begin
    MsgBox('请至少选择一个功能。', mbError, MB_OK);
    Result := False;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var Existing, OldExe: String; Code, I: Integer;
begin
  Result := '';
  if not (WizardIsComponentSelected('menu') or WizardIsComponentSelected('hotkey')) then begin
    Result := '请至少选择一个功能。';
    exit;
  end;
  if RegQueryStringValue(HKCU, '{#RunKey}', '{#RunName}', Existing) then begin
    OldExe := RemoveQuotes(Existing);
    if FileExists(OldExe) then
      Exec(OldExe, '--stop', '', SW_HIDE, ewWaitUntilTerminated, Code);
  end;
  for I := 1 to 60 do begin
    if not InstanceRunning then exit;
    Sleep(100);
  end;
  Result := '无法停止已有的 CopyFilePath 快捷键进程。请退出它或注销后重新安装。';
end;

function InitializeUninstall: Boolean;
var Exe: String; Code, I: Integer;
begin
  Exe := ExpandConstant('{app}\versions\{#AppVersion}\CopyFilePathHotkey.exe');
  if FileExists(Exe) then Exec(Exe, '--stop', '', SW_HIDE, ewWaitUntilTerminated, Code);
  Result := False;
  for I := 1 to 60 do begin
    if not InstanceRunning then begin
      Result := True;
      exit;
    end;
    Sleep(100);
  end;
  MsgBox('无法停止快捷键进程，请退出它或注销后重试卸载。', mbError, MB_OK);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then begin
    if not WizardIsComponentSelected('menu') then RegDeleteKeyIncludingSubkeys(HKCU, '{#HandlerKey}');
    if not WizardIsComponentSelected('hotkey') then RegDeleteValue(HKCU, '{#RunKey}', '{#RunName}');
  end;
end;

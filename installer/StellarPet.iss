#define AppName "StellarPet"
#ifndef AppVersion
#define AppVersion "0.5.1"
#endif
#ifndef SourceDir
#define SourceDir "..\dist\StellarPet-0.5.1-windows-x64"
#endif
#ifndef OutputDir
#define OutputDir "..\dist\installer"
#endif

#if !FileExists(SourceDir + "\StellarPetBridge.exe") || !FileExists(SourceDir + "\deployment-report.json")
  #error "Run tools/package_release.ps1 first: verified bridge and deployment report are required."
#endif
#if !FileExists(SourceDir + "\platforms\qwindows.dll") || !FileExists(SourceDir + "\tls\qschannelbackend.dll")
  #error "Qt platform/TLS plugins are missing from the release package."
#endif
#if !FileExists(SourceDir + "\examples\agent_bridge\dsh-cordis-plugin.js") || !FileExists(SourceDir + "\使用说明.md")
  #error "Offline user guide or DSH plugin is missing from the release package."
#endif

[Setup]
AppId={{B37D912A-7354-4D67-AF75-5EFA7E80D605}
AppName={#AppName}
AppVersion={#AppVersion}
VersionInfoVersion={#AppVersion}
AppPublisher=Make
DefaultDirName={localappdata}\Programs\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
OutputDir={#OutputDir}
OutputBaseFilename=StellarPet-{#AppVersion}-windows-x64-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ShowLanguageDialog=no
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
SetupIconFile=..\resources\icons\app_icon.ico
UninstallDisplayIcon={app}\StellarPet.exe

[Languages]
Name: "chinesesimplified"; MessagesFile: ".\languages\ChineseSimplified.isl"

[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式"; GroupDescription: "附加快捷方式："; Flags: unchecked
Name: "startup"; Description: "开机自启动"; GroupDescription: "附加选项："; Flags: unchecked

[InstallDelete]
Type: files; Name: "{app}\QtDesktopPet.exe"
Type: files; Name: "{app}\QtDesktopPetBridge.exe"
Type: files; Name: "{app}\QtDesktopPetCharacterStudio.exe"
Type: files; Name: "{app}\QtDesktopPetCharacterTool.exe"
Type: files; Name: "{app}\portable.flag"
Type: files; Name: "{userdesktop}\QtDesktopPet.lnk"
Type: files; Name: "{userprograms}\QtDesktopPet\QtDesktopPet.lnk"
Type: files; Name: "{userprograms}\QtDesktopPet\使用说明.lnk"
Type: files; Name: "{userprograms}\QtDesktopPet\卸载 QtDesktopPet.lnk"
Type: files; Name: "{group}\QtDesktopPet.lnk"
Type: files; Name: "{group}\卸载 QtDesktopPet.lnk"
Type: dirifempty; Name: "{userprograms}\QtDesktopPet"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Excludes: "portable.flag"; Flags: ignoreversion recursesubdirs createallsubdirs

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "{#AppName}"; ValueData: """{app}\StellarPet.exe"""; Flags: uninsdeletevalue; Tasks: startup

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\StellarPet.exe"; WorkingDir: "{app}"
Name: "{group}\使用说明"; Filename: "{sys}\notepad.exe"; Parameters: """{app}\使用说明.md"""
Name: "{group}\卸载 {#AppName}"; Filename: "{uninstallexe}"
Name: "{userdesktop}\{#AppName}"; Filename: "{app}\StellarPet.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\StellarPet.exe"; Description: "启动 {#AppName}"; Flags: nowait postinstall skipifsilent

[Code]
var
  DeleteUserDataAfterUninstall: Boolean;
  CleanupAgentHooksAfterUninstall: Boolean;

procedure DeleteDirIfExists(Path: String);
begin
  if DirExists(Path) then
  begin
    DelTree(Path, True, True, True);
  end;
end;

procedure KillProcessIfRunning(const ExeName: String);
var
  ResultCode: Integer;
begin
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM ' + ExeName, '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
end;

procedure KillRunningPetProcesses();
begin
  KillProcessIfRunning('StellarPet.exe');
  KillProcessIfRunning('QtDesktopPet.exe');
  KillProcessIfRunning('StellarPetBridge.exe');
  KillProcessIfRunning('QtDesktopPetBridge.exe');
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  KillRunningPetProcesses();
  Result := '';
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  ExePath: String;
  ResultCode: Integer;
begin
  if CurStep = ssPostInstall then
  begin
    // 清理旧版 QtDesktopPet 残留的开机自启动注册表项，避免旧路径失效。
    RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'QtDesktopPet');
    ExePath := ExpandConstant('{app}\StellarPet.exe');
    if FileExists(ExePath) then
    begin
      Exec(ExePath, '--upgrade-legacy-hooks', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
    end;
  end;
end;

function InitializeUninstall(): Boolean;
var
  Form: TSetupForm;
  PromptLabel: TNewStaticText;
  DeleteDataCheck: TNewCheckBox;
  CleanupHooksCheck: TNewCheckBox;
  OkButton: TNewButton;
  CancelButton: TNewButton;
begin
  DeleteUserDataAfterUninstall := False;
  CleanupAgentHooksAfterUninstall := True;

  if UninstallSilent() then
  begin
    Result := True;
    Exit;
  end;

  Form := CreateCustomForm(500, 210, False, True);
  try
    Form.Caption := '卸载 {#AppName}';

    PromptLabel := TNewStaticText.Create(Form);
    PromptLabel.Parent := Form;
    PromptLabel.Left := 20;
    PromptLabel.Top := 16;
    PromptLabel.Width := 460;
    PromptLabel.Height := 40;
    PromptLabel.WordWrap := True;
    PromptLabel.Caption := '准备卸载 {#AppName}。请按需选择附加清理项（默认仅卸载程序并清理外部 Agent 联动）：';

    DeleteDataCheck := TNewCheckBox.Create(Form);
    DeleteDataCheck.Parent := Form;
    DeleteDataCheck.Left := 20;
    DeleteDataCheck.Top := 68;
    DeleteDataCheck.Width := 460;
    DeleteDataCheck.Height := 24;
    DeleteDataCheck.Checked := False;
    DeleteDataCheck.Caption := '同时删除本地用户数据（配置、角色、聊天记忆与日志，含旧版数据）';

    CleanupHooksCheck := TNewCheckBox.Create(Form);
    CleanupHooksCheck.Parent := Form;
    CleanupHooksCheck.Left := 20;
    CleanupHooksCheck.Top := 102;
    CleanupHooksCheck.Width := 460;
    CleanupHooksCheck.Height := 24;
    CleanupHooksCheck.Checked := True;
    CleanupHooksCheck.Caption := '清理已挂载的外部 Agent 联动 Hook（Codex / Antigravity / DSH）';

    OkButton := TNewButton.Create(Form);
    OkButton.Parent := Form;
    OkButton.Left := 304;
    OkButton.Top := 160;
    OkButton.Width := 84;
    OkButton.Height := 28;
    OkButton.Caption := '卸载';
    OkButton.Default := True;
    OkButton.ModalResult := mrOk;

    CancelButton := TNewButton.Create(Form);
    CancelButton.Parent := Form;
    CancelButton.Left := 396;
    CancelButton.Top := 160;
    CancelButton.Width := 84;
    CancelButton.Height := 28;
    CancelButton.Caption := '取消';
    CancelButton.Cancel := True;
    CancelButton.ModalResult := mrCancel;

    Form.ActiveControl := OkButton;
    if Form.ShowModal() = mrOk then
    begin
      DeleteUserDataAfterUninstall := DeleteDataCheck.Checked;
      CleanupAgentHooksAfterUninstall := CleanupHooksCheck.Checked;
      Result := True;
    end
    else
    begin
      Result := False;
    end;
  finally
    Form.Free;
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  ExePath: String;
  LegacyDesktopLink: String;
  ResultCode: Integer;
begin
  if CurUninstallStep = usUninstall then
  begin
    KillRunningPetProcesses();
    if CleanupAgentHooksAfterUninstall then
    begin
      ExePath := ExpandConstant('{app}\StellarPet.exe');
      if FileExists(ExePath) then
      begin
        Exec(ExePath, '--cleanup-agent-hooks', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
      end;
    end;
  end;

  if (CurUninstallStep = usPostUninstall) and DeleteUserDataAfterUninstall then
  begin
    DeleteDirIfExists(ExpandConstant('{userappdata}\StellarPet\StellarPet'));
    DeleteDirIfExists(ExpandConstant('{localappdata}\StellarPet\StellarPet'));
    DeleteDirIfExists(ExpandConstant('{userappdata}\QtDesktopPet\QtDesktopPet'));
    DeleteDirIfExists(ExpandConstant('{localappdata}\QtDesktopPet\QtDesktopPet'));
  end;

  if CurUninstallStep = usPostUninstall then
  begin
    RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', '{#AppName}');
    RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'QtDesktopPet');
    LegacyDesktopLink := ExpandConstant('{userdesktop}\QtDesktopPet.lnk');
    if FileExists(LegacyDesktopLink) then
    begin
      DeleteFile(LegacyDesktopLink);
    end;
  end;
end;

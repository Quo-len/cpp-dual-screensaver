; The Windows installer. Build it with tools/make-installer.ps1, which passes AppVersion.
; Everything about how Windows starts the saver is done by the program itself: /status, /activate and /quit.

#define Root "..\.."
#define Bin Root + "\dual-screensaver\x64\Release"
#define AppGuid "6E0B7C52-8D0B-4E55-9B7E-2C1F4B0D5A91"

[Setup]
AppId={{{#AppGuid}}
AppName=DualSaver
AppVersion={#AppVersion}
AppVerName=DualSaver {#AppVersion}
AppPublisher=Quo-len
AppPublisherURL=https://github.com/Quo-len/cpp-dual-screensaver
VersionInfoVersion={#AppVersion}
DefaultDirName={localappdata}\Programs\DualSaver
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
DisableWelcomePage=no
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
CloseApplications=yes
RestartApplications=no
SetupIconFile={#Root}\dual-screensaver\dual-screensaver.ico
UninstallDisplayIcon={app}\DualSaver.exe
WizardStyle=modern
Compression=lzma2
SolidCompression=yes

[Files]
Source: "{#Bin}\DualScreenSaver.exe"; DestDir: "{app}"; DestName: "DualSaver.exe"; Flags: ignoreversion
Source: "{#Bin}\DualScreenSaver.scr"; DestDir: "{app}"; DestName: "DualSaver.scr"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\DualSaver"; Filename: "{app}\DualSaver.exe"
Name: "{autodesktop}\DualSaver"; Filename: "{app}\DualSaver.exe"; Check: WantsDesktopIcon

[Registry]
Root: HKCU; Subkey: "Software\DualSaver"; ValueType: string; ValueName: "InstallFolder"; ValueData: "{app}"; Flags: uninsdeletevalue

[Run]
Filename: "{app}\DualSaver.exe"; Description: "Open DualSaver settings"; Flags: postinstall nowait skipifsilent

[Code]
const
  UninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{{#AppGuid}}_is1';
  { The values of activation::StartMode }
  ModeOff = 0;
  ModeScreensaver = 1;
  ModeTask = 2;
  LeastMinutes = 1;
  MostMinutes = 120;

var
  OptionsPage: TWizardPage;
  StartCheck, TaskCheck, DesktopCheck: TNewCheckBox;
  MinutesEdit: TNewEdit;

function RunProgram(const FileName, Params: String): Integer;
begin
  if not Exec(FileName, Params, '', SW_HIDE, ewWaitUntilTerminated, Result) then
    Result := -1;
end;

function InitializeSetup: Boolean;
var
  Installed: String;
  InstalledVersion, NewVersion: Int64;
begin
  Result := True;
  if RegQueryStringValue(HKCU, UninstallKey, 'DisplayVersion', Installed) and
     StrToVersion(Installed, InstalledVersion) and StrToVersion('{#AppVersion}', NewVersion) and
     (ComparePackedVersion(NewVersion, InstalledVersion) < 0) then
    Result := SuppressibleMsgBox('DualSaver ' + Installed + ' is installed, which is newer than this version ({#AppVersion}).' + #13#10#13#10 +
      'Install the older version anyway?', mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDYES) = IDYES;
end;

procedure UpdateOptions(Sender: TObject);
begin
  MinutesEdit.Enabled := StartCheck.Checked;
  TaskCheck.Enabled := StartCheck.Checked;
end;

function AddText(const Caption: String; Left, Top: Integer): TNewStaticText;
begin
  Result := TNewStaticText.Create(OptionsPage);
  Result.Parent := OptionsPage.Surface;
  Result.Left := Left;
  Result.Top := Top;
  Result.WordWrap := True;
  Result.AutoSize := True;
  Result.Width := OptionsPage.SurfaceWidth - Left;
  Result.Caption := Caption;
  Result.AdjustHeight;
end;

function AddCheck(const Caption: String; Top, Width: Integer): TNewCheckBox;
begin
  Result := TNewCheckBox.Create(OptionsPage);
  Result.Parent := OptionsPage.Surface;
  Result.Top := Top;
  Result.Width := Width;
  Result.Height := ScaleY(20);
  Result.Caption := Caption;
end;

{ Shows what is set up now, also by an older version or by hand, so that an update changes nothing by itself. }
procedure LoadOptions;
var
  Status, Mode: Integer;
  Wanted: String;
begin
  ExtractTemporaryFile('DualSaver.exe');
  Status := RunProgram(ExpandConstant('{tmp}\DualSaver.exe'), '/status');
  if Status < 0 then
    Status := 5;
  Mode := Status div 1000;
  if (Mode = ModeOff) and not RegValueExists(HKCU, UninstallKey, 'DisplayVersion') then
    Mode := ModeScreensaver;

  Wanted := Lowercase(ExpandConstant('{param:START|}'));
  if Wanted = 'task' then
    Mode := ModeTask
  else if Wanted = 'screensaver' then
    Mode := ModeScreensaver
  else if Wanted = 'off' then
    Mode := ModeOff;

  StartCheck.Checked := Mode <> ModeOff;
  TaskCheck.Checked := Mode = ModeTask;
  MinutesEdit.Text := ExpandConstant('{param:MINUTES|' + IntToStr(Status mod 1000) + '}');
  DesktopCheck.Checked := FileExists(ExpandConstant('{autodesktop}\DualSaver.lnk'));
  UpdateOptions(nil);
end;

procedure InitializeWizard;
var
  Explanation: TNewStaticText;
  Top: Integer;
begin
  OptionsPage := CreateCustomPage(wpWelcome, 'When to start', 'You can change this at any time in the DualSaver settings.');

  StartCheck := AddCheck('Start DualSaver after', 0, ScaleX(150));
  StartCheck.OnClick := @UpdateOptions;
  MinutesEdit := TNewEdit.Create(OptionsPage);
  MinutesEdit.Parent := OptionsPage.Surface;
  MinutesEdit.Left := ScaleX(154);
  MinutesEdit.Width := ScaleX(40);
  MinutesEdit.MaxLength := 3;
  AddText('minutes without mouse or keyboard', ScaleX(202), ScaleY(3));

  TaskCheck := AddCheck('Show transparent savers over my open windows (scheduled task)', ScaleY(36), OptionsPage.SurfaceWidth);
  Explanation := AddText('Windows runs screensavers on an empty black screen, so see-through savers like Blood or Snowfall cannot show ' +
    'your desktop. With this on, Setup creates a task in Windows Task Scheduler that opens DualSaver over your windows when the PC is ' +
    'idle.' + #13#10#13#10 + 'Nothing runs in the background. DualSaver is then not selected in the Windows screensaver window, and ' +
    'it can start a little later than the time above. Uninstalling removes the task.', ScaleX(20), ScaleY(60));

  Top := Explanation.Top + Explanation.Height + ScaleY(20);
  DesktopCheck := AddCheck('Create a desktop icon', Top, OptionsPage.SurfaceWidth);
  LoadOptions;
end;

function Minutes: Integer;
begin
  Result := StrToIntDef(Trim(MinutesEdit.Text), 0);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := (CurPageID <> OptionsPage.ID) or not StartCheck.Checked or ((Minutes >= LeastMinutes) and (Minutes <= MostMinutes));
  if not Result then
    SuppressibleMsgBox(Format('Enter a time from %d to %d minutes.', [LeastMinutes, MostMinutes]), mbError, MB_OK, IDOK);
end;

function WantsDesktopIcon: Boolean;
begin
  Result := DesktopCheck.Checked;
end;

{ A saver that is running now would keep its file from being replaced. }
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  if FileExists(ExpandConstant('{app}\DualSaver.exe')) then
    RunProgram(ExpandConstant('{app}\DualSaver.exe'), '/quit');
  Result := '';
end;

{ The last step, so that a cancelled or failed installation has changed nothing in Windows. }
procedure CurStepChanged(CurStep: TSetupStep);
var
  Mode: String;
begin
  if CurStep <> ssPostInstall then
    exit;
  if not DesktopCheck.Checked then
    DeleteFile(ExpandConstant('{autodesktop}\DualSaver.lnk'));
  if not StartCheck.Checked then
    Mode := 'off'
  else if TaskCheck.Checked then
    Mode := 'task'
  else
    Mode := 'screensaver';
  if RunProgram(ExpandConstant('{app}\DualSaver.exe'), '/activate ' + Mode + ' ' + IntToStr(Minutes)) <> 0 then
    SuppressibleMsgBox('DualSaver is installed, but Windows did not accept the start time. Open DualSaver and choose it under "When to start".',
      mbError, MB_OK, IDOK);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
  begin
    RunProgram(ExpandConstant('{app}\DualSaver.exe'), '/quit all');
    RunProgram(ExpandConstant('{app}\DualSaver.exe'), '/activate off');
  end
  else if CurUninstallStep = usPostUninstall then
  begin
    if SuppressibleMsgBox('Delete your DualSaver settings too?', mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDNO) = IDYES then
      RegDeleteKeyIncludingSubkeys(HKCU, 'Software\DualSaver');
  end;
end;

; Makes out\HidDrivr-Setup.exe with Inno Setup 6.3 or later, from what build.cmd built.
; install.ps1 and uninstall.ps1 do the work, so both ways of installing do the same.
#define Version "0.3.0"

[Setup]
AppId={{6E0C3B52-8E1F-4C0B-9B0A-2D7C51F4A9E3}
AppName=HidDrivr
AppVersion={#Version}
AppVerName=HidDrivr {#Version}
AppPublisher=carlomagnos
AppPublisherURL=https://github.com/carlomagnos/HidDrivr
AppSupportURL=https://github.com/carlomagnos/HidDrivr/issues
VersionInfoVersion={#Version}
DefaultDirName={autopf}\HidDrivr
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=10.0.22000
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
OutputDir=out
OutputBaseFilename=HidDrivr-Setup

[Files]
Source: "out\package\hiddrivr.dll"; Flags: dontcopy
Source: "out\package\hiddrivr.inf"; Flags: dontcopy
Source: "out\package\hiddrivr.cat"; Flags: dontcopy
Source: "out\device.exe"; Flags: dontcopy
Source: "install.ps1"; Flags: dontcopy
Source: "uninstall.ps1"; DestDir: "{app}"; Flags: ignoreversion
Source: "driver\hiddrivr.h"; DestDir: "{app}"; Flags: ignoreversion
Source: "LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Messages]
FinishedLabelNoIcons=The virtual controller is installed. It appears in games while a program is using it.

[Code]
var
  RestartNeeded: Boolean;

function RunScript(Script, Log: String): Integer;
begin
  if not Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
    '-NoProfile -ExecutionPolicy Bypass -File "' + Script + '" -Log "' + Log + '"',
    '', SW_HIDE, ewWaitUntilTerminated, Result) then
    Result := -1;
end;

function ReadLog(Name: String): String;
var
  Lines: TArrayOfString;
  I: Integer;
begin
  Result := '';
  if LoadStringsFromFile(Name, Lines) then
    for I := 0 to GetArrayLength(Lines) - 1 do
    begin
      Log(Lines[I]);
      Result := Result + Lines[I] + #13#10;
    end;
end;

function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo, MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo: String): String;
begin
  Result := 'This adds a virtual Xbox controller driver to this PC.' + NewLine + NewLine +
    'Windows only installs signed drivers. Setup makes a certificate on this PC, trusts it, ' +
    'signs this driver with it, and destroys its private key at once, so nothing else can be signed with it.' + NewLine + NewLine +
    'Uninstalling HidDrivr removes the driver and the certificate.' + NewLine + NewLine +
    'Use it at your own risk. Some games, apps and other software don''t allow virtual controllers, and may ban your account. ' +
    'Check their rules first. The authors aren''t responsible for any consequence of using it.';
end;

// Before anything is copied, so a failure leaves nothing behind.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  T, Text: String;
begin
  Result := '';
  T := ExpandConstant('{tmp}');
  ExtractTemporaryFile('hiddrivr.dll');
  ExtractTemporaryFile('hiddrivr.inf');
  ExtractTemporaryFile('hiddrivr.cat');
  ExtractTemporaryFile('device.exe');
  ExtractTemporaryFile('install.ps1');
  ExtractTemporaryFile('uninstall.ps1');
  if not (ForceDirectories(T + '\package')
    and RenameFile(T + '\hiddrivr.dll', T + '\package\hiddrivr.dll')
    and RenameFile(T + '\hiddrivr.inf', T + '\package\hiddrivr.inf')
    and RenameFile(T + '\hiddrivr.cat', T + '\package\hiddrivr.cat')) then
  begin
    Result := 'The driver files could not be prepared.';
    exit;
  end;
  if RunScript(T + '\install.ps1', T + '\install.log') <> 0 then
  begin
    Text := ReadLog(T + '\install.log');
    if Text = '' then Text := 'Windows PowerShell could not be started.';
    Result := Text;
  end
  else
    ReadLog(T + '\install.log');
end;

procedure CurUninstallStepChanged(Step: TUninstallStep);
var
  Name: String;
  Code: Integer;
begin
  if Step <> usUninstall then exit;
  Name := ExpandConstant('{tmp}\uninstall.log');
  Code := RunScript(ExpandConstant('{app}\uninstall.ps1'), Name);
  if Code = 3010 then
    RestartNeeded := True
  else if Code <> 0 then
  begin
    SuppressibleMsgBox('HidDrivr could not be removed completely.' + #13#10#13#10 + ReadLog(Name), mbCriticalError, MB_OK, IDOK);
    Abort;
  end;
end;

function UninstallNeedRestart(): Boolean;
begin
  Result := RestartNeeded;
end;

; Hodeia — Inno Setup script (Inno Setup 6.5.2+ / 7).
;
; Packages the deployed Release build (build\Release: Hodeia.exe, Qt runtime
; from windeployqt, llama.cpp/CUDA/Vulkan/OCR DLLs, themes, fonts, tessdata,
; i18n, bundled E5 model) into a single Hodeia-<version>-x64.exe.
;
; Normally built by scripts\Windows\package-app.ps1, which passes:
;   /DAppVersion=<x.y[suffix]>  full version, e.g. 0.99rc5 (CMakeLists.txt)
;   /DAppVersionNumeric=<x.y>   numeric part only (project(VERSION))
;   /DBuildDir=<path>           deployed build folder (default build\Release)
;   /DVCRedistBuild=<n>         build number of the bundled vc_redist.x64.exe
; Manual build from the repo root:
;   iscc package\windows\hodeia.iss

#ifndef AppVersion
  #define AppVersion "0.99rc5"
#endif
#ifndef AppVersionNumeric
  #define AppVersionNumeric "0.99"
#endif
#ifndef BuildDir
  #define BuildDir "..\..\build\Release"
#endif
#ifndef VCRedistBuild
  #define VCRedistBuild "0"
#endif

; Display name (Start menu, desktop shortcut, Apps list).  The install folder
; keeps the technical name so updates land in the same place.
#define AppName    "HodeIA"
#define AppDirName "Hodeia"
#define AppExe     "Hodeia.exe"

[Setup]
; AppId must NEVER change: it is how upgrades and the uninstaller find a
; previous install.
;
; Updates: bump project(VERSION) in CMakeLists.txt, rebuild, re-package and
; ship the new Setup.exe.  Run over an existing install, it:
;   - reuses the previous install dir and tasks (same AppId),
;   - closes a running Hodeia, MCP servers included, and keeps agents from
;     starting it again meanwhile (LockOutApp); nothing is removed otherwise,
;   - started by the app itself (UpdateInstaller: /SILENT /RELAUNCH=1
;     /HODEIAPID=<pid>), waits for that process to exit, then starts the
;     new version,
;   - asks before installing an OLDER version over a newer one,
;   - sets the previous version aside (BackUpApp), where the shortcuts find it if
;     the update is interrupted, and drops it once the new one is installed, so files that are no longer shipped (old Qt plugins, ggml
;     CPU variants...) do not linger.  If the install is canceled or fails, it
;     is put back (RestoreApp).
; User data (%APPDATA%\Hodeia: projects, models, config) is never touched.
AppId={{38F668CB-CEA6-49F6-B83A-DB655A80D71F}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppName}
; Windows file version resources accept digits only.
VersionInfoVersion={#AppVersionNumeric}
LicenseFile=..\..\LICENSE
SetupIconFile=..\..\Resources\hodeia.ico
UninstallDisplayIcon={app}\{#AppExe}

; Per-user install by default (no admin prompt, %LOCALAPPDATA%\Programs);
; the user may pick an all-users install (Program Files) in a dialog.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
DefaultDirName={autopf}\{#AppDirName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes

; x64-only binaries.
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0

OutputDir=..\..\build\dist
OutputBaseFilename=Hodeia-{#AppVersion}-x64

; ~1.5 GB payload, mostly CUDA DLLs and the E5 .gguf model (the summarizer is
; downloaded by the app and excluded below):
; non-solid LZMA2 keeps compile time and memory reasonable.  A single
; Setup.exe can hold up to ~4.2 GB of compressed data (Inno Setup >= 6.5.2),
; but GitHub release assets are capped at 2 GiB: package-app.ps1 checks it.
Compression=lzma2/normal
SolidCompression=no
LZMAUseSeparateProcess=yes
WizardStyle=modern
; Update behaviour (see the [Code] section for downgrade check + cleanup).
CloseApplications=force
; One installer at a time; also keeps the previous version from starting
; meanwhile (updateRunning(), src/main.cpp).
SetupMutex=HodeiaSetup,Global\HodeiaSetup
RestartApplications=no
; Always a log in %TEMP% (Setup Log <date> #NNN.txt): the app starts the
; installer silently, without /LOG.
SetupLogging=yes
UsePreviousAppDir=yes
UsePreviousTasks=yes

[Languages]
Name: "french";  MessagesFile: "compiler:Languages\French.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
french.DowngradeWarning={#AppName} %1 est déjà installé, ce qui est plus récent que la version %2 de cet installeur.%n%nInstaller quand même l'ancienne version ?
french.AppStillRunning={#AppName} ne s'est pas fermé. Fermez-le, puis relancez la mise à jour.
english.AppStillRunning={#AppName} did not close. Close it, then run the update again.
french.CloseApp={#AppName} est ouvert, ou utilisé par un agent. L'installation va le fermer.
english.CloseApp={#AppName} is open, or used by an agent. Setup will close it.
english.DowngradeWarning={#AppName} %1 is already installed, which is newer than this installer's version %2.%n%nInstall the older version anyway?

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
; The whole deploy folder, minus the CMake/Ninja build artefacts that live in
; the same directory.  A leading "\" anchors a pattern to the folder root.
Source: "{#BuildDir}\*"; DestDir: "{app}"; \
  Excludes: "\CMakeFiles,\src,\vcpkg_installed,\Hodeia_autogen,\HodeiaEngine_autogen,\Hodeia_app,\.qt,\.rcc,\.lupdate,\.ninja_deps,\.ninja_log,\build.ninja,\CMakeCache.txt,\cmake_install.cmake,\compile_commands.json,\vcpkg-manifest-install.log,\Hodeia.log,\Hodeia.*.log,\vc_redist.x64.exe,\Resources\Models\Summarizers,\{#AppExe},*.lib,*.exp,*.pdb,*.ilk"; \
  Flags: ignoreversion recursesubdirs createallsubdirs
; The executable last: until then an agent cannot start its MCP server, which
; would lock the DLLs being copied (see LockOutApp).
Source: "{#BuildDir}\{#AppExe}"; DestDir: "{app}"; Flags: ignoreversion

; MSVC runtime (staged by windeployqt); installed only when missing/older.
Source: "{#BuildDir}\vc_redist.x64.exe"; DestDir: "{tmp}"; \
  Flags: deleteafterinstall; Check: VCRedistNeedsInstall

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{autodesktop}\{#AppName}";  Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
; vc_redist requires admin: shellexec lets Windows show the UAC prompt even
; from a per-user (non-elevated) install.
Filename: "{tmp}\vc_redist.x64.exe"; Parameters: "/install /quiet /norestart"; \
  StatusMsg: "Microsoft Visual C++ Runtime..."; \
  Flags: shellexec waituntilterminated; Check: VCRedistNeedsInstall
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; \
  Flags: nowait postinstall skipifsilent
; Update started by the app: start the new version, as the user (not elevated).
Filename: "{app}\{#AppExe}"; Flags: nowait runasoriginaluser skipifnotsilent; \
  Check: IsSelfUpdate

[UninstallDelete]
Type: files; Name: "{app}\Hodeia.log"
Type: files; Name: "{app}\Hodeia.*.log"

[Code]
// True when the x64 VC++ 2015-2022+ runtime is absent or older than the one
// bundled with this build.
function VCRedistNeedsInstall: Boolean;
var
  Installed, Bld: Cardinal;
begin
  Result := True;
  if RegQueryDWordValue(HKLM64, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64',
                        'Installed', Installed) and (Installed = 1) and
     RegQueryDWordValue(HKLM64, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64',
                        'Bld', Bld) then
    Result := Bld < {#VCRedistBuild};
end;

// ---------------------------------------------------------------------------
// Updates over a previous install
// ---------------------------------------------------------------------------
const
  UninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{38F668CB-CEA6-49F6-B83A-DB655A80D71F}_is1';

// Uninstall entry of a previous install in the current install mode
// (HKLM for an all-users/admin install, HKCU for a per-user one).
function GetPreviousInstall(var UninstallString, Version: String): Boolean;
var
  Root: Integer;
begin
  if IsAdminInstallMode then Root := HKLM64 else Root := HKCU;
  Result := RegQueryStringValue(Root, UninstallKey, 'UninstallString', UninstallString);
  if Result and not RegQueryStringValue(Root, UninstallKey, 'DisplayVersion', Version) then
    Version := '';
end;

// Splits "0.99rc" into its numeric part "0.99" and suffix "rc".
procedure SplitVersion(V: String; var Num, Suffix: String);
var
  I: Integer;
begin
  I := 1;
  while (I <= Length(V)) and (((V[I] >= '0') and (V[I] <= '9')) or (V[I] = '.')) do
    I := I + 1;
  Num := Copy(V, 1, I - 1);
  Suffix := Copy(V, I, Length(V));
end;

// Dotted-version compare ("0.10" > "0.9"), with an optional pre-release
// suffix ranking below the final release ("0.99rc" < "0.99"): < 0, 0 or > 0.
function CompareVersions(A, B: String): Integer;
var
  PA, PB: Integer;
  SA, SB: String;
begin
  SplitVersion(A, A, SA);
  SplitVersion(B, B, SB);
  Result := 0;
  while (Result = 0) and ((A <> '') or (B <> '')) do
  begin
    PA := Pos('.', A); if PA = 0 then PA := Length(A) + 1;
    PB := Pos('.', B); if PB = 0 then PB := Length(B) + 1;
    Result := StrToIntDef(Copy(A, 1, PA - 1), 0) - StrToIntDef(Copy(B, 1, PB - 1), 0);
    Delete(A, 1, PA);
    Delete(B, 1, PB);
  end;
  if Result = 0 then
  begin
    if (SA = '') and (SB <> '') then Result := 1
    else if (SA <> '') and (SB = '') then Result := -1
    else Result := CompareText(SA, SB);
  end;
end;

// ---------------------------------------------------------------------------
// Update started by the app
// ---------------------------------------------------------------------------
function OpenProcess(Access: DWORD; Inherit: BOOL; Pid: DWORD): THandle;
  external 'OpenProcess@kernel32.dll stdcall';
function WaitForSingleObject(Handle: THandle; Milliseconds: DWORD): DWORD;
  external 'WaitForSingleObject@kernel32.dll stdcall';
function CloseHandle(Handle: THandle): BOOL;
  external 'CloseHandle@kernel32.dll stdcall';

function IsSelfUpdate: Boolean;
begin
  Result := ExpandConstant('{param:RELAUNCH|0}') = '1';
end;

// Waits up to two minutes for the app that started the update to exit (it
// may be stopping an import).  False when it is still running.
function WaitForApp: Boolean;
var
  Pid: Integer;
  Process: THandle;
begin
  Result := True;
  Pid := StrToIntDef(ExpandConstant('{param:HODEIAPID|0}'), 0);
  if Pid = 0 then
    Exit;
  Process := OpenProcess($00100000, False, Pid); // SYNCHRONIZE
  if Process = 0 then
    Exit; // already gone
  Result := WaitForSingleObject(Process, 120000) = 0;
  CloseHandle(Process);
end;

// ---------------------------------------------------------------------------
// Other Hodeia processes of the previous install (MCP servers of agents...)
// ---------------------------------------------------------------------------
function PreviousInstallDir: String;
var
  Root: Integer;
begin
  if IsAdminInstallMode then Root := HKLM64 else Root := HKCU;
  if not RegQueryStringValue(Root, UninstallKey, 'InstallLocation', Result) then
    Result := '';
  if Result <> '' then
    Result := AddBackslash(Result);
end;

// Number of running processes whose executable is Exe or Renamed (a running
// executable can be renamed, its process may then report either path).
// Terminates them when Kill is set.
function AppProcesses(Exe, Renamed: String; Kill: Boolean): Integer;
var
  Wmi, List, Proc: Variant;
  I: Integer;
  Path: String;
begin
  Result := 0;
  try
    Wmi := CreateOleObject('WbemScripting.SWbemLocator');
    Wmi := Wmi.ConnectServer('.', 'root\cimv2');
    List := Wmi.ExecQuery('SELECT * FROM Win32_Process WHERE Name LIKE "Hodeia.exe%"');
    for I := 0 to List.Count - 1 do
    begin
      Proc := List.ItemIndex(I);
      if not VarIsNull(Proc.ExecutablePath) then
      begin
        Path := Proc.ExecutablePath;
        if (CompareText(Path, Exe) = 0) or (CompareText(Path, Renamed) = 0) then
        begin
          Result := Result + 1;
          Log(Format('Running: process %d, %s', [Integer(Proc.ProcessId), Path]));
          if Kill then
            Proc.Terminate();
        end;
      end;
    end;
  except
    Log('Cannot list the processes: ' + GetExceptionMessage);
  end;
end;

// Windows refuses to open a running executable for writing.
function IsFree(FileName: String): Boolean;
var
  Stream: TFileStream;
begin
  Result := False;
  try
    Stream := TFileStream.Create(FileName, fmOpenReadWrite or fmShareExclusive);
    Stream.Free;
    Result := True;
  except
  end;
end;

// Renames the installed executable, so that nothing can start it again (an
// agent restarts its MCP server as soon as it stops), then closes the
// processes still running from it.  On False nothing has changed: the
// previous version is still usable.  On True BackUpApp must follow.
function LockOutApp: Boolean;
var
  Exe, Renamed: String;
  I: Integer;
begin
  Result := True;
  if PreviousInstallDir = '' then
    Exit;
  Exe := PreviousInstallDir + '{#AppExe}';
  Renamed := Exe + '.old';
  if not FileExists(Exe) then
    Exit;

  Result := False;
  // A manual install: say it before closing anything.
  if not WizardSilent and (AppProcesses(Exe, Renamed, False) > 0) then
    if MsgBox(CustomMessage('CloseApp'), mbInformation, MB_OKCANCEL) <> IDOK then
      Exit;

  DeleteFile(Renamed);
  if not RenameFile(Exe, Renamed) then
  begin
    Log('Cannot rename ' + Exe);
    Exit;
  end;
  // Up to ten seconds for the processes to be gone.
  for I := 1 to 40 do
  begin
    AppProcesses(Exe, Renamed, True);
    Result := IsFree(Renamed);
    if Result then
      Break;
    Sleep(250);
  end;
  if not Result and not RenameFile(Renamed, Exe) then
    Log('Cannot restore ' + Exe);
end;

// ---------------------------------------------------------------------------
// The previous version, set aside until the new one is installed
// ---------------------------------------------------------------------------
const
  BackupName = 'Hodeia.previous';
  DiscardedName = 'Hodeia.discarded';

var
  BackupOf: String; // install folder that was set aside, '' if none
  PreviousTasks: String;
  HadShortcut: array[0..1] of Boolean;
  AppClosed: Boolean; // the app that started the update has closed
  Installed: Boolean;

// Names in Dir (with its trailing backslash): files and folders.
function ListDir(Dir: String): TArrayOfString;
var
  Rec: TFindRec;
  N: Integer;
begin
  SetArrayLength(Result, 0);
  if FindFirst(Dir + '*', Rec) then
  try
    repeat
      if (Rec.Name <> '.') and (Rec.Name <> '..') then
      begin
        N := GetArrayLength(Result);
        SetArrayLength(Result, N + 1);
        Result[N] := Rec.Name;
      end;
    until not FindNext(Rec);
  finally
    FindClose(Rec);
  end;
end;

// The shortcuts and the uninstall entry: canceling an install removes those
// it has already replaced.
function Shortcut(I: Integer): String;
begin
  if I = 0 then
    Result := ExpandConstant('{autoprograms}\{#AppName}.lnk')
  else
    Result := ExpandConstant('{autodesktop}\{#AppName}.lnk');
end;

// Makes the shortcuts start Exe.
procedure PointShortcuts(Exe: String);
var
  I: Integer;
begin
  for I := 0 to 1 do
    if HadShortcut[I] or FileExists(Shortcut(I)) then
    try
      CreateShellLink(Shortcut(I), '', Exe, '', ExtractFileDir(Exe), Exe, 0, SW_SHOWNORMAL);
    except
      Log('Cannot update ' + Shortcut(I) + ': ' + GetExceptionMessage);
    end;
end;

// Closes the previous version if it was started from where it was set aside.
// False when it is still running.
function StopPrevious(Dir: String): Boolean;
var
  Exe: String;
  I: Integer;
begin
  Exe := Dir + BackupName + '\{#AppExe}';
  Result := not FileExists(Exe);
  I := 0;
  while not Result and (I < 40) do
  begin
    Result := IsFree(Exe);
    if not Result then
    begin
      AppProcesses(Exe, Exe, True);
      Sleep(250);
    end;
    I := I + 1;
  end;
end;

function RunReg(Params: String): Boolean;
var
  Code: Integer;
begin
  Result := Exec(ExpandConstant('{sys}\reg.exe'), Params + ' /reg:64', '',
                 SW_HIDE, ewWaitUntilTerminated, Code) and (Code = 0);
  if not Result then
    Log('reg.exe failed: ' + Params);
end;

function UninstallRegKey: String;
begin
  if IsAdminInstallMode then Result := 'HKLM\' else Result := 'HKCU\';
  Result := '"' + Result + UninstallKey + '"';
end;

function RegBackup: String;
begin
  Result := ExpandConstant('{tmp}\uninstall.reg');
end;

// Puts back what is in the backup folder of Dir, over what a failed install
// left.  Also the recovery of an update cut by a crash.
procedure RestoreApp(Dir: String);
var
  Backup: String;
  Names: TArrayOfString;
  I: Integer;
begin
  Backup := Dir + BackupName + '\';
  Names := ListDir(Backup);
  for I := 0 to GetArrayLength(Names) - 1 do
  begin
    if DirExists(Dir + Names[I]) then
      DelTree(Dir + Names[I], True, True, True)
    else
      DeleteFile(Dir + Names[I]);
    if not RenameFile(Backup + Names[I], Dir + Names[I]) then
      Log('Cannot put back ' + Dir + Names[I]);
  end;
  if FileExists(Dir + '{#AppExe}.old') and not FileExists(Dir + '{#AppExe}') then
    RenameFile(Dir + '{#AppExe}.old', Dir + '{#AppExe}');
  RemoveDir(Dir + BackupName); // only if empty
  PointShortcuts(Dir + '{#AppExe}');
  Log('Previous version put back in ' + Dir);
end;

// Moves the installed files to the backup folder, in the install folder
// itself: same volume, same rights.  On False nothing has changed.
function BackUpApp(Dir: String): Boolean;
var
  Backup: String;
  Names: TArrayOfString;
  I: Integer;
begin
  Result := False;
  Backup := Dir + BackupName + '\';
  Names := ListDir(Dir);
  for I := 0 to 1 do
    HadShortcut[I] := FileExists(Shortcut(I));
  if RunReg('export ' + UninstallRegKey + ' "' + RegBackup + '" /y') and
     ForceDirectories(Backup) then
  begin
    Result := True;
    for I := 0 to GetArrayLength(Names) - 1 do
      // The logs stay (never shipped, nothing to put back).  Up to 0.99rc5
      // the app leaked its Hodeia.log handle into the installer it started,
      // which then could not move it.
      if (Names[I] <> BackupName) and (Names[I] <> DiscardedName) and
         not WildcardMatch(Lowercase(Names[I]), 'hodeia*.log') then
        if not RenameFile(Dir + Names[I], Backup + Names[I]) then
        begin
          Log('Cannot set aside ' + Dir + Names[I]);
          Result := False;
          Break;
        end;
  end;
  if Result then
  begin
    BackupOf := Dir;
    RenameFile(Backup + '{#AppExe}.old', Backup + '{#AppExe}');
    PointShortcuts(Backup + '{#AppExe}');
    Log('Previous version set aside in ' + Backup);
  end
  else
    RestoreApp(Dir);
end;

// Files a previous version installed, by their path in the install folder.
// Anything else the new version does not have may be the user's: it is kept.
function IsShipped(Rel: String): Boolean;
var
  Ext: String;
begin
  Rel := Lowercase(Rel);
  Ext := ExtractFileExt(Rel);
  Result := (Pos('qml\', Rel) = 1) or (Pos('unins', Rel) = 1) or
            ((Pos('is-', ExtractFileName(Rel)) = 1) and (Ext = '.tmp')) or
            (ExtractFileName(Rel) = 'qmldir') or
            (Pos('resources\models\summarizers\qwen3.5-0.8b-ud-q4_k_xl\', Rel) = 1) or
            (Ext = '.dll') or (Ext = '.exe') or (Ext = '.qml') or (Ext = '.qm') or
            (Ext = '.ttf') or (Ext = '.otf');
end;

// Gives back to Dir the files of Old that are not the previous version's.
// False when one could not be moved.
function KeepForeignFiles(Old, Dir, Rel: String): Boolean;
var
  Names: TArrayOfString;
  I: Integer;
  Path: String;
begin
  Result := True;
  Names := ListDir(Old + Rel);
  for I := 0 to GetArrayLength(Names) - 1 do
  begin
    Path := Rel + Names[I];
    if DirExists(Old + Path) then
    begin
      if not KeepForeignFiles(Old, Dir, Path + '\') then
        Result := False;
    end
    else if not FileExists(Dir + Path) and not IsShipped(Path) then
    begin
      ForceDirectories(ExtractFileDir(Dir + Path));
      if RenameFile(Old + Path, Dir + Path) then
        Log('Kept: ' + Dir + Path)
      else
      begin
        Log('Cannot keep ' + Dir + Path);
        Result := False;
      end;
    end;
  end;
end;

// The new version is installed: drop the previous one.
procedure DropBackup;
var
  Dir, Old: String;
begin
  Dir := BackupOf;
  BackupOf := ''; // from here, nothing to put back
  // Renamed first: after a crash during the removal, RestoreApp must not
  // bring the previous version back over the new one.
  StopPrevious(Dir);
  Old := Dir + DiscardedName;
  DelTree(Old, True, True, True);
  if not RenameFile(Dir + BackupName, Old) then
    Old := Dir + BackupName;
  if KeepForeignFiles(Old + '\', Dir, '') then
    DelTree(Old, True, True, True);
  // The desktop shortcut, when this install does not write it.
  if HadShortcut[1] and not WizardIsTaskSelected('desktopicon') then
  begin
    // Its own uninstaller would have removed it.
    if Pos('desktopicon', PreviousTasks) > 0 then
      DeleteFile(Shortcut(1))
    else
      PointShortcuts(Dir + '{#AppExe}');
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep <> ssPostInstall then
    Exit;
  Installed := True;
  if BackupOf <> '' then
    DropBackup;
end;

// Canceled or failed: called once the new files have been removed.
procedure DeinitializeSetup;
var
  Exe: String;
  Code: Integer;
begin
  if Installed then
    Exit;
  if BackupOf <> '' then
  begin
    StopPrevious(BackupOf);
    RestoreApp(BackupOf);
    BackupOf := '';
    RunReg('import "' + RegBackup + '"');
  end;
  // The app closed for an update that failed: open it again.
  if not AppClosed then
    Exit;
  Exe := PreviousInstallDir + '{#AppExe}';
  if FileExists(Exe) then
    if not ExecAsOriginalUser(Exe, '', '', SW_SHOWNORMAL, ewNoWait, Code) then
      Log('Cannot start ' + Exe);
end;

// Tells the app that started the update that the installer is running, with
// the rights it needs: it can close.
function OpenEvent(Access: DWORD; Inherit: BOOL; Name: String): THandle;
  external 'OpenEventW@kernel32.dll stdcall';
function SetEvent(Event: THandle): BOOL;
  external 'SetEvent@kernel32.dll stdcall';

procedure SignalApp;
var
  Event: THandle;
begin
  Event := OpenEvent($0002, False, 'Local\HodeiaUpdate-' + ExpandConstant('{param:HODEIAPID|0}'));
  if Event = 0 then
    Exit;
  SetEvent(Event);
  CloseHandle(Event);
end;

// No silent downgrade: ask first (answer defaults to No in /SILENT mode).
function InitializeSetup: Boolean;
var
  Uninst, Prev: String;
begin
  Result := True;
  if GetPreviousInstall(Uninst, Prev) and (Prev <> '') and
     (CompareVersions(Prev, '{#AppVersion}') > 0) then
    Result := SuppressibleMsgBox(
      FmtMessage(CustomMessage('DowngradeWarning'), [Prev, '{#AppVersion}']),
      mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDNO) = IDYES;
  if Result then
    SignalApp;
end;

// Set the previous version aside before copying the new files.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Dir: String;
  Root: Integer;
begin
  Result := '';
  // Nothing is moved while the app that started the update still runs.
  if not WaitForApp then
  begin
    Result := CustomMessage('AppStillRunning');
    Exit;
  end;
  AppClosed := IsSelfUpdate;
  Dir := PreviousInstallDir;
  // An update cut by a crash: back to the previous version first.
  if (Dir <> '') and DirExists(Dir + BackupName) then
  begin
    if not StopPrevious(Dir) then
    begin
      Result := CustomMessage('AppStillRunning');
      Exit;
    end;
    RestoreApp(Dir);
  end;
  // Nor while an agent uses it, or could start it again.
  if not LockOutApp then
  begin
    Result := CustomMessage('AppStillRunning');
    Exit;
  end;
  if (Dir = '') or not DirExists(Dir) then
    Exit;
  if IsAdminInstallMode then Root := HKLM64 else Root := HKCU;
  if not RegQueryStringValue(Root, UninstallKey, 'Inno Setup: Selected Tasks', PreviousTasks) then
    PreviousTasks := '';
  if not BackUpApp(Dir) then
    Result := CustomMessage('AppStillRunning');
end;

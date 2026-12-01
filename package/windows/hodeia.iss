; Hodeia — Inno Setup script (Inno Setup 6.5.2+ / 7).
;
; Packages the deployed Release build (build\Release: Hodeia.exe, Qt runtime
; from windeployqt, llama.cpp/CUDA/Vulkan/OCR DLLs, themes, fonts, tessdata,
; i18n, bundled E5 model) into a single Hodeia-<version>-x64.exe.
;
; Normally built by scripts\Windows\package-app.ps1, which passes:
;   /DAppVersion=<x.y[suffix]>  full version, e.g. 0.99rc1 (CMakeLists.txt)
;   /DAppVersionNumeric=<x.y>   numeric part only (project(VERSION))
;   /DBuildDir=<path>           deployed build folder (default build\Release)
;   /DVCRedistBuild=<n>         build number of the bundled vc_redist.x64.exe
; Manual build from the repo root:
;   iscc package\windows\hodeia.iss

#ifndef AppVersion
  #define AppVersion "0.99rc1"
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
;   - silently uninstalls the previous version first, so files that are no
;     longer shipped (old Qt plugins, ggml CPU variants...) do not linger.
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

OutputDir=..\..\dist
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
RestartApplications=no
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
  Excludes: "\CMakeFiles,\src,\vcpkg_installed,\Hodeia_autogen,\HodeiaEngine_autogen,\Hodeia_app,\.qt,\.rcc,\.lupdate,\.ninja_deps,\.ninja_log,\build.ninja,\CMakeCache.txt,\cmake_install.cmake,\compile_commands.json,\vcpkg-manifest-install.log,\Hodeia.log,\vc_redist.x64.exe,\Resources\Models\Summarizers,\{#AppExe},*.lib,*.exp,*.pdb,*.ilk"; \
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
// previous version is still usable.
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
  if Result then
    DeleteFile(Renamed)
  else if not RenameFile(Renamed, Exe) then
    Log('Cannot restore ' + Exe);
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
end;

// Remove the previous version with its own uninstaller before copying the
// new files.  It works from its uninstall log, so it only deletes files it
// installed itself (never user data or foreign files in the folder).
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Uninst, Prev: String;
  ResultCode: Integer;
begin
  Result := '';
  // Nothing is removed while the app that started the update still runs.
  if not WaitForApp then
  begin
    Result := CustomMessage('AppStillRunning');
    Exit;
  end;
  // Nor while an agent uses it, or could start it again.
  if not LockOutApp then
  begin
    Result := CustomMessage('AppStillRunning');
    Exit;
  end;
  if GetPreviousInstall(Uninst, Prev) then
    if not Exec(RemoveQuotes(Uninst), '/VERYSILENT /NORESTART /SUPPRESSMSGBOXES',
                '', SW_HIDE, ewWaitUntilTerminated, ResultCode) or (ResultCode <> 0) then
      // (Keep the [ResultCode] array on this line: a [Code] line that starts
      // with "[" is parsed by Inno Setup as a new section tag.)
      Log(Format('Previous version uninstall failed (code %d); installing over it.', [ResultCode]));
end;

; ==============================================================================
;  LiteStep TNG installer (Inno Setup 6)
;
;  Not run by hand: tools\package.ps1 stages the files and calls ISCC with
;      /DAppVersion=  /DAppNumericVersion=  /DStageDir=  /DOutputDir=  /DRepoUrl=
;  This script only packs the staged folder; what ships is decided in package.ps1.
;
;  LiteStep is installed per user, with no administrator rights. By default it
;  runs ON TOP of Explorer, which stays the Windows shell. On Windows 11 the
;  optional task "shell" makes it this user's shell instead (HKCU Winlogon
;  "Shell", the same value tools\set-shell.ps1 writes): LiteStep then starts
;  Windows' ShellAppRuntime.exe, which Store apps and Settings need. Uninstalling
;  puts Explorer back, but only if the value still names this copy.
;  The folder must be writable by the user, because LiteStep keeps the theme
;  selection, personal.rc and the favourites next to its executable.
; ==============================================================================

#ifndef AppVersion
  #define AppVersion "0.0.0-dev"
#endif
#ifndef AppNumericVersion
  #define AppNumericVersion "0.0.0"
#endif
#ifndef StageDir
  #define StageDir "..\dist\stage"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif
#ifndef RepoUrl
  #define RepoUrl ""
#endif

; /DTestBuild (tools\tests\manual\update-installer.ps1): another identity and name, so a test
; install never takes the registration or the Start menu entry of a real one.
#ifdef TestBuild
  #define AppGuid "0B6E2D41-7C3A-4F58-9E12-5A4D3C2B1F09"
  #define AppTitle "LiteStep TNG installer test"
#else
  #define AppGuid "6F0B3C2E-8D41-4E7A-9C55-2B7A1E4D9F30"
  #define AppTitle "LiteStep TNG"
#endif

[Setup]
AppId={{{#AppGuid}}
AppName={#AppTitle}
AppVersion={#AppVersion}
AppVerName={#AppTitle} {#AppVersion}
VersionInfoVersion={#AppNumericVersion}
AppPublisher=LiteStep TNG contributors
#if RepoUrl != ""
AppPublisherURL={#RepoUrl}
AppSupportURL={#RepoUrl}/issues
AppUpdatesURL={#RepoUrl}/releases
#endif
DefaultDirName={localappdata}\Programs\LiteStepTNG
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.19041
OutputDir={#OutputDir}
OutputBaseFilename=LiteStepTNG-{#AppVersion}-x64-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\litestep.exe
UninstallDisplayName={#AppTitle}
; LiteStep is closed by this script (see [Code]); the Restart Manager would only
; see a window-less shell process it cannot close politely.
CloseApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"

[CustomMessages]
english.AutoStart=Start LiteStep when I sign in to Windows
spanish.AutoStart=Iniciar LiteStep al iniciar sesión en Windows
english.RunNow=Start LiteStep now
spanish.RunNow=Iniciar LiteStep ahora
english.ShortcutComment=LiteStep running on top of Explorer
spanish.ShortcutComment=LiteStep sobre el Explorador de Windows
english.UseAsShell=Use LiteStep as the Windows shell instead of Explorer (from the next sign-in)
spanish.UseAsShell=Usar LiteStep como shell de Windows en lugar del Explorador (desde el próximo inicio de sesión)
english.ShellNote=LiteStep will be your shell from the next sign-in. To go back to Explorer, uninstall LiteStep TNG, or quit LiteStep from its menu. If the desktop ever comes up empty: Ctrl+Alt+Del, Task Manager, Run new task, explorer.exe, then uninstall.
spanish.ShellNote=LiteStep será tu shell desde el próximo inicio de sesión. Para volver al Explorador, desinstala LiteStep TNG o cierra LiteStep desde su menú. Si alguna vez el escritorio aparece vacío: Ctrl+Alt+Supr, Administrador de tareas, Ejecutar nueva tarea, explorer.exe, y luego desinstala.
; FontNote is written by tools\package.ps1 from the themes' theme.json (requires.fonts).
#ifdef FontNoteFile
#include FontNoteFile
#else
english.FontNote=
spanish.FontNote=
#endif

[Tasks]
Name: "autostart"; Description: "{cm:AutoStart}"
; Windows 11 only: without ShellAppRuntime.exe, Store apps and Settings would not show.
Name: "shell"; Description: "{cm:UseAsShell}"; Flags: unchecked; Check: HasShellAppRuntime

[Files]
; Everything staged, except the theme selection, which is the user's once installed.
Source: "{#StageDir}\*"; DestDir: "{app}"; Excludes: "theme-select.rc"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#StageDir}\theme-select.rc"; DestDir: "{app}"; Flags: onlyifdoesntexist uninsneveruninstall

[UninstallDelete]
; Old program files an update moved aside while they were in use (see [Code]).
Type: filesandordirs; Name: "{app}\.update-old"

[Icons]
Name: "{autoprograms}\{#AppTitle}"; Filename: "{app}\litestep.exe"; WorkingDir: "{app}"; Comment: "{cm:ShortcutComment}"

[Registry]
; Explorer is the shell; LiteStep is just a program started at sign-in.
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "LiteStep"; ValueData: """{app}\litestep.exe"" -autostart"; Tasks: autostart; Flags: uninsdeletevalue
; LiteStep as this user's shell. Not uninsdeletevalue: the uninstaller removes it only if
; it still names this copy (see RemoveOwnShell), never a shell the user chose since.
Root: HKCU; Subkey: "Software\Microsoft\Windows NT\CurrentVersion\Winlogon"; ValueType: string; ValueName: "Shell"; ValueData: """{app}\litestep.exe"""; Tasks: shell

[Run]
Filename: "{app}\litestep.exe"; WorkingDir: "{app}"; Description: "{cm:RunNow}"; Flags: nowait postinstall skipifsilent

[Code]
// LiteStep hides Explorer's taskbar and desktop icons while it runs and puts them
// back when it unloads. Killing it skips that and leaves the user without a
// taskbar, so it is asked to quit first ("!Quit") and only killed if it has not
// gone after a few seconds.
//
// Only the copy installed HERE is touched: another LiteStep running from a
// different folder is none of this installer's business. The check is on the
// path of the running process, which PowerShell can see and Inno cannot.
//
// Installing over a running LiteStep. When LiteStep is the session's shell, Windows
// starts it again as soon as it exits (Winlogon's AutoRestartShell): stopping it
// before copying would let the OLD litestep.exe come back a second later, load every
// module again and lock the files the setup is about to replace. So nothing is
// stopped first. Windows lets a running program's files be renamed (not overwritten
// or deleted), so PrepareToInstall moves the .exe and .dll files into
// "{app}\.update-old\<time>" (MoveAside): whatever runs keeps running from there, and
// the new files are written under free names. Once they are in place, every LiteStep
// of this folder, moved or not, is asked to quit (StopLiteStep); a shell restarted by
// Windows after that is the new one. If the install fails, the moved files go back
// (RestoreAside) and the running LiteStep is never touched.
//
// An update started by LiteStep itself (nUpdate runs this setup with /LSUPDATE=1,
// silently): LiteStep is asked to quit with "!Quit keepshell", which, when it is
// the session's shell, leaves the session as it is instead of starting Explorer,
// and LiteStep is started again: by Windows, when it is this user's shell (the setup
// waits for that), else by the setup.

const
  WinlogonKey = 'Software\Microsoft\Windows NT\CurrentVersion\Winlogon';
  AsideName = '.update-old';

var
  ShellTaskPreset: Boolean;  // the shell task was ticked for an existing shell once
  AsideDir: String;          // where MoveAside put this install's old files ('' = nothing moved)
  InstallDone: Boolean;      // the files were installed (ssPostInstall reached)

function IsLsUpdate(): Boolean;
begin
  Result := ExpandConstant('{param:LSUPDATE|0}') = '1';
end;

// True when this user's Winlogon "Shell" names the litestep.exe of this install,
// quoted or not, in any case.
function ShellIsThisCopy(): Boolean;
var
  Value: String;
begin
  Result := False;
  if RegQueryStringValue(HKCU, WinlogonKey, 'Shell', Value) then
  begin
    StringChangeEx(Value, '"', '', True);
    Result := CompareText(Trim(Value), ExpandConstant('{app}\litestep.exe')) = 0;
  end;
end;

function IsProgramFile(const Name: String): Boolean;
var
  Ext: String;
begin
  Ext := Lowercase(ExtractFileExt(Name));
  // The uninstaller is rewritten by Setup itself; leave it where Setup expects it.
  Result := ((Ext = '.exe') or (Ext = '.dll')) and (Pos('unins', Lowercase(Name)) <> 1);
end;

// Moves the .exe and .dll files of the install folder (not its subfolders) aside.
procedure MoveAside();
var
  FindRec: TFindRec;
  App, Dest: String;
  Moved: Boolean;
begin
  App := ExpandConstant('{app}');
  if not DirExists(App) then
    Exit;
  // Leftovers of an earlier install; files a process still uses stay until next time.
  DelTree(App + '\' + AsideName, True, True, True);
  Dest := App + '\' + AsideName + '\' + GetDateTimeString('yyyymmddhhnnss', #0, #0);
  Moved := False;
  if FindFirst(App + '\*', FindRec) then
  try
    repeat
      if (FindRec.Attributes and FILE_ATTRIBUTE_DIRECTORY = 0) and IsProgramFile(FindRec.Name) then
      begin
        if not Moved then
          Moved := ForceDirectories(Dest);
        if Moved and RenameFile(App + '\' + FindRec.Name, Dest + '\' + FindRec.Name) then
          Log('Moved aside: ' + FindRec.Name)
        else
          Log('Could not move aside: ' + FindRec.Name);
      end;
    until not FindNext(FindRec);
  finally
    FindClose(FindRec);
  end;
  if Moved then
    AsideDir := Dest;
end;

// The install failed (Setup has rolled back what it copied): put back every moved file
// whose name is free again.
procedure RestoreAside();
var
  FindRec: TFindRec;
  App: String;
begin
  if AsideDir = '' then
    Exit;
  App := ExpandConstant('{app}');
  if FindFirst(AsideDir + '\*', FindRec) then
  try
    repeat
      if (FindRec.Attributes and FILE_ATTRIBUTE_DIRECTORY = 0) and not FileExists(App + '\' + FindRec.Name) then
        if not RenameFile(AsideDir + '\' + FindRec.Name, App + '\' + FindRec.Name) then
          Log('Could not restore: ' + FindRec.Name);
    until not FindNext(FindRec);
  finally
    FindClose(FindRec);
  end;
  DelTree(ExpandConstant('{app}\') + AsideName, True, True, True);
end;

// Asks every LiteStep running from this folder (its files moved aside or not) to quit with
// QuitBang, kills what is left after a few seconds, and with StartAgain makes sure the new
// one runs: it waits up to RespawnSeconds for one that Windows started, else starts it.
procedure StopLiteStep(QuitBang: String; StartAgain: Boolean; RespawnSeconds: Integer);
var
  ResultCode: Integer;
  App, Script, Start: String;
begin
  App := ExpandConstant('{app}');
  if not FileExists(App + '\litestep.exe') then
    Exit;
  StringChangeEx(App, '''', '''''', True);
  Start := '$false';
  if StartAgain then
    Start := '$true';
  Script :=
    '$app = ''' + App + '\''; $exe = $app + ''litestep.exe''; ' +
    '$old = @(Get-Process litestep -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($app, [StringComparison]::OrdinalIgnoreCase) }); ' +
    'if ($old) { ' +
      '$bang = Start-Process $exe -ArgumentList ''' + QuitBang + ''' -PassThru; [void]$bang.WaitForExit(5000); ' +
      '$old | Wait-Process -Timeout 8 -ErrorAction SilentlyContinue; ' +
      '$old | Where-Object { -not $_.HasExited } | Stop-Process -Force -ErrorAction SilentlyContinue; ' +
      '$old | Wait-Process -Timeout 5 -ErrorAction SilentlyContinue ' +
    '}; ' +
    'if (' + Start + ') { ' +
      '$ids = @($old | ForEach-Object { $_.Id }); $wait = 0; if ($old) { $wait = ' + IntToStr(RespawnSeconds) + ' }; ' +
      '$sw = [Diagnostics.Stopwatch]::StartNew(); $new = $null; ' +
      'while ($true) { ' +
        '$new = Get-Process litestep -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe -and $ids -notcontains $_.Id }; ' +
        'if ($new -or $sw.Elapsed.TotalSeconds -ge $wait) { break }; Start-Sleep -Milliseconds 250 ' +
      '}; ' +
      'if (-not $new) { Start-Process $exe -WorkingDirectory $app } ' +
    '}';
  Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
    '-NoProfile -NonInteractive -ExecutionPolicy Bypass -Command "' + Script + '"',
    '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  // Nothing runs from the moved files any more.
  DelTree(ExpandConstant('{app}\') + AsideName, True, True, True);
end;

function HasShellAppRuntime(): Boolean;
begin
  Result := FileExists(ExpandConstant('{sys}\ShellAppRuntime.exe'));
end;

// Explorer comes back from the next sign-in: without the value, the machine-wide
// default (explorer.exe) applies.
procedure RemoveOwnShell();
begin
  if ShellIsThisCopy() then
    RegDeleteValue(HKCU, WinlogonKey, 'Shell');
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  MoveAside();
  Result := '';
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
  begin
    StopLiteStep('!Quit', False, 0);
    RemoveOwnShell();
  end;
end;

// The new files are in place: the LiteStep that ran the old ones quits. An update from
// LiteStep (/LSUPDATE=1) starts it again; when it is this user's shell, Windows does that
// itself about a second after it exits, so the setup waits for it a while before starting
// one of its own (two would restart LiteStep twice).
// Updating with the shell task cleared turns LiteStep back into a program on top of
// Explorer; a shell value that names another program is left alone. An update from
// LiteStep never changes that choice.
procedure CurStepChanged(CurStep: TSetupStep);
var
  Wait: Integer;
begin
  if CurStep = ssPostInstall then
  begin
    InstallDone := True;
    if IsLsUpdate() then
    begin
      // /LSRESPAWNWAIT=<s> sets the wait (the manual test imitates Windows' restart with it).
      Wait := StrToIntDef(ExpandConstant('{param:LSRESPAWNWAIT|-1}'), -1);
      if Wait < 0 then
      begin
        Wait := 0;
        if ShellIsThisCopy() then
          Wait := 10;
      end;
      StopLiteStep('!Quit keepshell', True, Wait);
    end
    else
    begin
      StopLiteStep('!Quit', False, 0);
      if not WizardIsTaskSelected('shell') then
        RemoveOwnShell();
    end;
  end;
end;

// The end of every setup: if the files were moved aside and the install did not finish,
// they go back, and the LiteStep that runs (it was never stopped) keeps running.
procedure DeinitializeSetup();
begin
  if not InstallDone then
    RestoreAside();
end;

procedure InitializeWizard();
begin
  if CustomMessage('FontNote') <> '' then
    WizardForm.TasksList.Hint := CustomMessage('FontNote');
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  // A copy that is already the shell (set by an earlier install or by set-shell.ps1)
  // shows the task ticked, so "Next" does not quietly hand the session back to Explorer.
  // Not in a silent install: there /TASKS and /MERGETASKS decide, and this event still runs.
  if (CurPageID = wpSelectTasks) and not ShellTaskPreset and not WizardSilent() then
  begin
    ShellTaskPreset := True;
    if HasShellAppRuntime() and ShellIsThisCopy() then
      WizardSelectTasks('shell');
  end;
  if CurPageID = wpFinished then
  begin
    if WizardIsTaskSelected('shell') then
      WizardForm.FinishedLabel.Caption := WizardForm.FinishedLabel.Caption + #13#10 + #13#10 + CustomMessage('ShellNote');
    if CustomMessage('FontNote') <> '' then
      WizardForm.FinishedLabel.Caption := WizardForm.FinishedLabel.Caption + #13#10 + #13#10 + CustomMessage('FontNote');
  end;
end;

; duruduru 설치 프로그램. Inno Setup 6.3 이상 필요. 만드는 방법: .\build.ps1 -Installer
#ifndef Exe
  #define Exe "..\build\Release\duruduru.exe"
#endif
; 버전은 실행 파일(src/app/app.rc)에서 읽음
#define Ver GetStringFileInfo(Exe, "ProductVersion")
#if Ver == ""
  #error 실행 파일에서 버전을 읽지 못했습니다.
#endif

[Setup]
; AppId를 바꾸면 기존 설치를 업데이트하지 못하므로 유지
AppId={{67148F6F-F579-4AB6-8D7A-A6A1AB17FBBA}
AppName=duruduru
AppVersion={#Ver}
AppVerName=duruduru {#Ver}
VersionInfoVersion={#Ver}
DefaultDirName={autopf}\duruduru
DisableProgramGroupPage=yes
; 현재 사용자 전용. 관리자 권한을 요청하지 않음
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Windows 10 22H2 이상
MinVersion=10.0.19045
; 실행 중인 앱은 아래 코드에서 종료. 저장하지 않은 변경을 확인할 기회를 주기 위함
CloseApplications=no
OutputDir=..\build\installer
OutputBaseFilename=duruduru-{#Ver}-setup
SetupIconFile=..\src\app\duruduru.ico
UninstallDisplayIcon={app}\duruduru.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "ko"; MessagesFile: "compiler:Languages\Korean.isl"

[Files]
Source: "{#Exe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\src\app\duruduru.ico"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\duruduru"; Filename: "{app}\duruduru.exe"; IconFilename: "{app}\duruduru.ico"; AppUserModelID: "PeanutButter1001.Duruduru"

[Run]
Filename: "{app}\duruduru.exe"; Description: "duruduru 실행"; Flags: nowait postinstall skipifsilent

[Code]
const
  WM_CLOSE = $0010;
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';

function Running: Boolean;
begin
  Result := CheckForMutexes('Local\duruduru.single');
end;

{ 앱에 종료를 요청하고 최대 10초 대기. 저장하지 않은 변경이 있으면 앱이 저장 여부를 물음 }
function CloseApp: Boolean;
var
  Wnd: HWND;
  I: Integer;
begin
  if Running then begin
    Wnd := FindWindowByClassName('duruduru.control');
    if Wnd <> 0 then
      PostMessage(Wnd, WM_CLOSE, 0, 0);
    I := 0;
    while Running and (I < 100) do begin
      Sleep(100);
      I := I + 1;
    end;
  end;
  Result := not Running;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if not CloseApp then
    Result := 'duruduru가 아직 실행 중입니다. 저장할지 묻는 창이 열려 있으면 답한 뒤, [뒤로]를 누르고 다시 설치하세요.';
end;

procedure RemoveAutoStart;
var
  Cmd: String;
begin
  { 이 설치본이 등록한 자동 실행만 제거 }
  if RegQueryStringValue(HKEY_CURRENT_USER, RunKey, 'duruduru', Cmd) then
    if Pos(Lowercase(ExpandConstant('{app}\duruduru.exe')), Lowercase(Cmd)) > 0 then
      RegDeleteValue(HKEY_CURRENT_USER, RunKey, 'duruduru');
end;

procedure AskRemoveData;
var
  Dir: String;
begin
  Dir := ExpandConstant('{localappdata}\duruduru');
  if not DirExists(Dir) then
    exit;
  if SuppressibleMsgBox('저장한 레이아웃과 설정도 삭제할까요?' + #13#10#13#10 + '[아니요]를 누르면 그대로 남아 있어 다시 설치했을 때 이어서 쓸 수 있습니다.',
    mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDNO) <> IDYES then
    exit;
  { 앱이 만든 파일만 삭제. 폴더는 비어 있을 때만 제거됨 }
  DeleteFile(Dir + '\data.json');
  DeleteFile(Dir + '\data.json.tmp');
  DelTree(Dir + '\data-*.bak', False, True, False);
  RemoveDir(Dir);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  case CurUninstallStep of
    usAppMutexCheck:
      while not CloseApp do
        if SuppressibleMsgBox('duruduru가 아직 실행 중입니다. 저장할지 묻는 창이 열려 있으면 답한 뒤 다시 시도하세요.',
          mbError, MB_RETRYCANCEL, IDCANCEL) <> IDRETRY then
          Abort;
    usUninstall:
      RemoveAutoStart;
    usPostUninstall:
      AskRemoveData;
  end;
end;

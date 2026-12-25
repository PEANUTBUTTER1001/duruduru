#include "app.h"

#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cmath>

namespace dd {
using std::wstring;
App* g_app = nullptr;

#ifdef DD_TEST_HOOKS
#define DD_ID L"duruduru-test"
#else
#define DD_ID L"duruduru"
#endif
constexpr UINT kTrayMsg = WM_APP + 1, kKeyMsg = WM_APP + 2;
static const UINT kShowMsg = RegisterWindowMessageW(DD_ID L".show");

static wstring env(const wchar_t* n) {
    wchar_t b[1024]{};
    return GetEnvironmentVariableW(n, b, 1024) ? b : L"";
}

// ---- 단축키 이름 ----
std::vector<wstring> keyParts(Hotkey k) {
    std::vector<wstring> v;
    if (!k) return v;
    if (k.mods & MOD_WIN) v.push_back(L"Win");
    if (k.mods & MOD_CONTROL) v.push_back(L"Ctrl");
    if (k.mods & MOD_ALT) v.push_back(L"Alt");
    if (k.mods & MOD_SHIFT) v.push_back(L"Shift");
    if ((k.vk >= 'A' && k.vk <= 'Z') || (k.vk >= '0' && k.vk <= '9')) v.push_back(wstring(1, (wchar_t)k.vk));
    else if (k.vk >= VK_F1 && k.vk <= VK_F24) v.push_back(L"F" + std::to_wstring(k.vk - VK_F1 + 1));
    else {
        static const std::map<unsigned, const wchar_t*> n{{VK_LEFT, L"←"}, {VK_RIGHT, L"→"}, {VK_UP, L"↑"}, {VK_DOWN, L"↓"}, {VK_SPACE, L"Space"}, {VK_RETURN, L"Enter"}, {VK_TAB, L"Tab"},
            {VK_BACK, L"Backspace"}, {VK_DELETE, L"Delete"}, {VK_INSERT, L"Insert"}, {VK_HOME, L"Home"}, {VK_END, L"End"}, {VK_PRIOR, L"Page Up"}, {VK_NEXT, L"Page Down"}};
        auto i = n.find(k.vk);
        wchar_t b[64]{};
        if (i == n.end()) GetKeyNameTextW((LONG)MapVirtualKeyW(k.vk, MAPVK_VK_TO_VSC) << 16, b, 64);
        v.push_back(i != n.end() ? i->second : *b ? b : L"키 " + std::to_wstring(k.vk));
    }
    return v;
}
wstring keyText(Hotkey k) {
    wstring s;
    for (auto& p : keyParts(k)) s += (s.empty() ? L"" : L"+") + p;
    return s;
}

// ---- 시작과 저장 ----
static LRESULT CALLBACK ctlProc(HWND h, UINT m, WPARAM w, LPARAM l) { return g_app ? g_app->control(h, m, w, l) : DefWindowProcW(h, m, w, l); }

// 이미 실행 중이면 false. 관리자 권한으로 실행한 duruduru도 일반 권한에서 찾을 수 있게 만듦
static bool claimSingle() {
    SECURITY_ATTRIBUTES a{sizeof a};
    ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;IU)S:(ML;;NW;;;ME)", SDDL_REVISION_1, &a.lpSecurityDescriptor, nullptr);
    HANDLE m = CreateMutexW(a.lpSecurityDescriptor ? &a : nullptr, FALSE, L"Local\\" DD_ID L".single");
    const DWORD e = GetLastError();
    LocalFree(a.lpSecurityDescriptor);
    if (e != ERROR_ALREADY_EXISTS && e != ERROR_ACCESS_DENIED) return true;
    if (m) CloseHandle(m);
    return false;
}
static bool writeFile(const wstring& f, const std::string& s) {
    HANDLE h = CreateFileW(f.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD n = 0;
    bool ok = h != INVALID_HANDLE_VALUE && WriteFile(h, s.data(), (DWORD)s.size(), &n, nullptr) && n == s.size() && FlushFileBuffers(h);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    return ok;
}
bool App::start(bool toTray, bool takeover) {
    bool mine = claimSingle();
    for (int i = 0; !mine && takeover && i < 200; ++i) Sleep(50), mine = claimSingle();
    if (!mine) {
        for (int i = 0; i < 40; ++i, Sleep(50))
            if (HWND h = FindWindowW(DD_ID L".control", nullptr)) {
                DWORD pid = 0;
                GetWindowThreadProcessId(h, &pid);
                AllowSetForegroundWindow(pid);
                if (!toTray) PostMessageW(h, kShowMsg, 0, 0);
                break;
            }
        return false;
    }
    g_app = this;
    T = Theme::load();
#ifdef DD_TEST_HOOKS
    dir_ = env(L"DD_TEST_DIR");
    if (dir_.empty()) return false;
    DWORD only = (DWORD)_wtoi(env(L"DD_TEST_PID").c_str());
    os.only = [only](HWND h) { DWORD p = 0; GetWindowThreadProcessId(h, &p); return p == only; };
    if (HWND x = (HWND)(UINT_PTR)_wtoi(env(L"DD_TEST_LOCKED").c_str()); x && !takeover) os.locked = [x](HWND h) { return h == x; };
#else
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p))) dir_ = wstring(p) + L"\\duruduru";
    CoTaskMemFree(p);
#endif
    WNDCLASSW c{};
    c.lpfnWndProc = ctlProc, c.hInstance = GetModuleHandleW(nullptr), c.lpszClassName = DD_ID L".control";
    RegisterClassW(&c);
    ctl = CreateWindowExW(WS_EX_TOOLWINDOW, c.lpszClassName, L"duruduru", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, c.hInstance, nullptr);
    if (!ctl) return false;
    taskbarMsg_ = RegisterWindowMessageW(L"TaskbarCreated");
    // 관리자 권한으로 실행해도 다시 열기, 작업 표시줄, 설치 프로그램의 종료 요청을 받음
    for (UINT m : {kShowMsg, taskbarMsg_, kTrayMsg, (UINT)WM_CLOSE}) ChangeWindowMessageFilterEx(ctl, m, MSGFLT_ALLOW, nullptr);
    engine.refresh();
    loadFile();
    engine.histMax = set.hist, engine.nicks = set.nicks;
    int at = 0;
    if (takeover) {
        const wstring f = dir_ + L"\\session.json";
        HANDLE h = CreateFileW(f.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            std::string s(std::min<DWORD>(GetFileSize(h, nullptr), 16 << 20), 0);
            DWORD n = 0;
            if (ReadFile(h, s.data(), (DWORD)s.size(), &n, nullptr) && n == s.size()) restoreSession(s, book, engine, at);
            CloseHandle(h);
        }
    }
    clearView();
    if (at) sel = at;
    tray(NIM_ADD);
    updateKeys(true);
    if (!toTray) showEditor();
    return true;
}
void App::loadFile() {
    wstring f = dir_ + L"\\data.json";
    HANDLE h = CreateFileW(f.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        firstRun_ = e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND;
        if (!firstRun_) {  // 읽지 못한 파일을 빈 내용으로 덮어쓰지 않음
            readOnly_ = true;
            toast(L"저장한 레이아웃을 열지 못했습니다", L"다른 프로그램이 파일을 쓰고 있는지 확인한 뒤 duruduru를 다시 실행하세요. 그때까지 새로 저장하지 않습니다.");
        }
        return;
    }
    std::string s;
    char buf[65536];
    DWORD n = 0;
    bool ok;
    while ((ok = ReadFile(h, buf, sizeof buf, &n, nullptr)) && n) s.append(buf, n);
    CloseHandle(h);
    if (!ok) { readOnly_ = true; toast(L"저장한 레이아웃을 열지 못했습니다", L"파일을 읽는 중 문제가 생겼습니다. duruduru를 다시 실행하세요."); return; }
    switch (deserialize(s, set, book)) {
        case LoadResult::Ok: break;
        case LoadResult::Newer:
            readOnly_ = true;
            toast(L"더 새로운 버전에서 저장한 레이아웃입니다", L"기존 파일을 지키기 위해 이 버전에서는 저장하지 않습니다. duruduru를 최신 버전으로 업데이트하세요.");
            break;
        case LoadResult::Broken: {
            SYSTEMTIME t;
            GetLocalTime(&t);
            wchar_t b[64];
            swprintf_s(b, L"\\data-%04d%02d%02d-%02d%02d%02d.bak", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
            readOnly_ = !MoveFileExW(f.c_str(), (dir_ + b).c_str(), 0);
            toast(L"저장한 레이아웃을 읽지 못했습니다", readOnly_ ? L"파일 내용이 손상되었습니다. 기존 파일을 지키기 위해 새로 저장하지 않습니다. duruduru를 다시 실행하세요."
                                                                     : L"파일 내용이 손상되어 새로 시작합니다. 기존 파일은 따로 보관했습니다.");
        }
    }
}
bool App::persist() {
    if (readOnly_) { toast(L"저장하지 않았습니다", L"기존 파일을 지키기 위해 저장을 멈춘 상태입니다. duruduru를 다시 실행하세요."); return false; }
    SHCreateDirectoryExW(nullptr, dir_.c_str(), nullptr);
    wstring f = dir_ + L"\\data.json", t = f + L".tmp";
    std::string s = serialize(set, book);
    bool ok = writeFile(t, s) && MoveFileExW(t.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) toast(L"저장하지 못했습니다", L"디스크 공간과 폴더 권한을 확인한 뒤 다시 저장하세요.");
    return ok;
}
#ifdef DD_TEST_HOOKS
#define DD_RUN L"Software\\duruduru-test\\"  // 사용자의 자동 실행 설정을 건드리지 않게 분리
#else
#define DD_RUN L"Software\\Microsoft\\Windows\\CurrentVersion\\"
#endif
static const wchar_t *kRun = DD_RUN L"Run", *kRunState = DD_RUN L"Explorer\\StartupApproved\\Run";
Boot App::autoStart() const {
    DWORD n = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, kRun, DD_ID, RRF_RT_REG_SZ, nullptr, nullptr, &n) != ERROR_SUCCESS) return Boot::Off;
    // Windows가 공개하지 않은 형식이므로 알려진 모양(12바이트, 꺼짐은 첫 바이트가 홀수)일 때만 꺼짐으로 봄
    BYTE b[12]{};
    n = sizeof b;
    return RegGetValueW(HKEY_CURRENT_USER, kRunState, DD_ID, RRF_RT_REG_BINARY, nullptr, b, &n) == ERROR_SUCCESS && n == sizeof b && (b[0] & 1) ? Boot::Blocked : Boot::On;
}
void App::setAutoStart(bool on) {
    LSTATUS e;
    if (on) {
        wchar_t p[1024];
        GetModuleFileNameW(nullptr, p, 1024);
        wstring v = L"\"" + wstring(p) + L"\" --tray";
        e = RegSetKeyValueW(HKEY_CURRENT_USER, kRun, DD_ID, REG_SZ, v.c_str(), (DWORD)(v.size() + 1) * 2);
    } else e = RegDeleteKeyValueW(HKEY_CURRENT_USER, kRun, DD_ID);
    bool ok = e == ERROR_SUCCESS;
    if (ok && on && autoStart() == Boot::Blocked) {  // Windows에서 끈 것은 앱이 바꾸지 않고 설정 화면만 엶
#ifdef DD_TEST_HOOKS
        ok = writeFile(dir_ + L"\\opened.txt", "1");
#else
        ok = (INT_PTR)ShellExecuteW(nullptr, L"open", L"ms-settings:startupapps", nullptr, nullptr, SW_SHOWNORMAL) > 32;
#endif
    }
    if (!ok) toast(L"자동 실행을 바꾸지 못했습니다", L"Windows 설정에서 시작 프로그램을 확인하세요.");
}

// 같은 계정에서 관리자 권한으로 바꿀 수 있는 경우만. 표준 사용자는 다른 계정으로 실행되어 레이아웃이 이어지지 않음
bool App::canElevate() const {
#ifdef DD_TEST_HOOKS
    return !env(L"DD_TEST_VERB").empty();
#else
    HANDLE t = nullptr;
    TOKEN_ELEVATION_TYPE e = TokenElevationTypeDefault;
    DWORD n = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t)) return false;
    GetTokenInformation(t, TokenElevationType, &e, sizeof e, &n);
    CloseHandle(t);
    return e == TokenElevationTypeLimited;
#endif
}
void App::elevate() {
    if (elevating_ || exiting_) return;
    elevating_ = true;  // 권한 확인 창이 떠 있는 동안 다시 누르는 경우 무시
    stopCapture();
    if (editor) editor->closeEdit(true);
    SHCreateDirectoryExW(nullptr, dir_.c_str(), nullptr);
    const wstring f = dir_ + L"\\session.json";
    bool ok = writeFile(f, sessionText(book, engine, sel)), cancel = false;
    if (ok) {
        wchar_t p[1024];
        GetModuleFileNameW(nullptr, p, 1024);
        SHELLEXECUTEINFOW x{sizeof x};
        x.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        x.hwnd = editor ? editor->hwnd() : nullptr;
        x.lpVerb = L"runas", x.lpFile = p, x.lpParameters = L"--takeover", x.nShow = SW_SHOWNORMAL;
#ifdef DD_TEST_HOOKS
        const wstring verb = env(L"DD_TEST_VERB");
        x.lpVerb = verb.c_str();
#endif
        ok = ShellExecuteExW(&x);
        cancel = !ok && GetLastError() == ERROR_CANCELLED;
    }
    elevating_ = false;
    if (ok) { exiting_ = true, tray(NIM_DELETE), PostQuitMessage(0); return; }  // 새로 실행된 duruduru가 이어받음
    DeleteFileW(f.c_str());
    if (!cancel) toast(L"관리자 권한으로 실행하지 못했습니다", L"duruduru를 종료한 뒤 실행 파일을 마우스 오른쪽 버튼으로 눌러 관리자 권한으로 실행하세요.");
}

// ---- 창 표시 ----
void App::redraw() {
    if (editor) editor->redraw();
    if (quick) quick->redraw();
}
void App::showEditor() {
    if (quick && quick->visible()) quick->close(false);
    if (!editor) {
        editor = std::make_unique<Editor>();
        if (!editor->open()) { editor.reset(); return; }
    }
    refresh();
    editor->show();
    SetTimer(ctl, 1, 1000, nullptr);  // 표시 중에만 창 목록 갱신
    if (firstRun_) firstRun_ = false, persist(), openHelp();  // 설정 파일을 남겨 다음 실행부터는 자동으로 열지 않음
}
void App::hideEditor() {
    if (!editor) return;
    stopCapture();
    dlg = {}, draw = false, snack.reset();
    editor->closeEdit(true);
    ShowWindow(editor->hwnd(), SW_HIDE);
    editor->freeGraphics();
    KillTimer(ctl, 1);
    if (!quick || !quick->visible()) Factories::get().trim();
}
void App::closeEditor() {
    if (set.closeExits) return quit();
    hideEditor();
    if (!set.trayTold) {
        set.trayTold = true;
        if (!readOnly_) persist();
        toast(L"duruduru가 계속 실행 중입니다", L"단축키를 그대로 쓸 수 있습니다. 완전히 끝내려면 작업 표시줄 오른쪽 아이콘을 마우스 오른쪽 버튼으로 누르세요.");
    }
}
void App::quit() {
    if (quick && quick->visible()) quick->close(false);
    auto end = [this] { exiting_ = true, stopCapture(), tray(NIM_DELETE), PostQuitMessage(0); };
    if (!book.dirty()) return end();
    showEditor();
    guard(end);
}
bool App::canEndSession(LPARAM why) {
    if (editor) editor->closeEdit(true), ShutdownBlockReasonDestroy(editor->hwnd());
    if (exiting_ || why & ENDSESSION_CRITICAL || !book.dirty()) return true;  // 강제 종료는 막을 수 없음
    quit();  // 숨긴 상태에서는 Windows가 종료를 미루지 않으므로 편집 창에 저장 확인을 표시
    if (!editor) return true;
    ShutdownBlockReasonCreate(editor->hwnd(), L"저장하지 않은 레이아웃이 있습니다.");
    return false;
}
void App::refresh() {
    auto w = engine.wins;
    auto m = engine.mons;
    engine.refresh();
    if (m != engine.mons) {
        auto v = viewable();
        if (view != L"all" && std::find(v.begin(), v.end(), view) == v.end()) view = L"all";
        for (auto& n : engine.mons)
            if (std::none_of(m.begin(), m.end(), [&](auto& o) { return o.id == n.id; }) && std::any_of(draft().areas.begin(), draft().areas.end(), [&](auto& a) { return a.mon == n.id; }))
                say(n.name + L" 모니터가 연결되었습니다. 적용을 누르면 원래 배치로 놓입니다.");
    }
    const bool limits = engine.updateLimits();
    if (limits || w != engine.wins || m != engine.mons) redraw();
}

// ---- 조회 ----
std::vector<wstring> App::viewable() {
    std::vector<wstring> v;
    for (auto& m : engine.mons) v.push_back(m.id);
    for (auto& m : engine.missing(draft())) v.push_back(m);
    return v;
}
wstring App::renameMon(const wstring& id, const wstring& nick) {
    wstring e = engine.nickError(draft(), id, nick);
    if (!e.empty()) return e;
    const wstring old = engine.monInfo(draft(), id).name;
    engine.setNick(draft(), id, nick);
    if (engine.nicks != set.nicks) set.nicks = engine.nicks, persist();
    if (const wstring now = engine.monInfo(draft(), id).name; now != old) say(L"모니터를 ‘" + now + L"’ 이름으로 표시합니다.");
    redraw();
    return L"";
}
void App::askMonName(const wstring& id) {
    const Monitor m = engine.monInfo(draft(), id);
    dlg = {};
    dlg.type = Dialog::Name, dlg.title = L"모니터 이름 바꾸기", dlg.max = kNickMax;
    if (m.name != m.real) dlg.value = m.name;
    dlg.hint = m.real;
    dlg.check = [this, id](const wstring& s) { return engine.nickError(draft(), id, s); };
    dlg.ok = [this, id](const wstring& s) { renameMon(id, s); };
    if (editor) editor->focus(L"d:name");
    redraw();
}
void App::askIcon() {
    dlg = {};
    dlg.type = Dialog::Icon, dlg.title = L"레이아웃 아이콘";
    if (editor) editor->focus(L"d:thumb");
    redraw();
}
void App::setIcon(const wstring& emoji) {
    dlg = {};
    if (emoji != draft().icon) {
        book.setIcon(emoji);
        if (book.current()) persist();
    }
    redraw();
}
const Window* App::sample(const wstring& exe) const {
    for (auto& w : engine.wins)
        if (w.exe == exe) return &w;
    return nullptr;
}
wstring App::programName(const wstring& exe) const {
    if (isUnknown(exe)) return L"Windows 앱";
    if (auto w = sample(exe)) return w->program;
    auto n = exe.rfind(L'.');
    return n == wstring::npos ? exe : exe.substr(0, n);
}
wstring App::guide() {
    if (draw) return L"모니터 위에서 드래그해 창을 놓을 자리를 만드세요";
    if (draft().areas.empty() || learned) return L"";
    for (auto& a : draft().areas)
        if (!engine.winsOf(a).empty()) return L"적용을 누르면 창이 이 자리로 이동합니다";
    return L"왼쪽 목록에서 창을 끌어다 이 자리에 놓으세요";
}

// ---- 명령 ----
void App::say(const wstring& t, bool result, std::optional<Snap> back) {
    if (!editor || !editor->visible()) return;
    if (!result && !back && !learned && !guide().empty()) return;  // 처음 사용하는 동안에는 안내를 우선 표시
    snack = Snack{t, result && !notes.empty(), result && !engine.history.empty(), back};
    SetTimer(ctl, 2, 7000, nullptr);
    redraw();
}
void App::clearView() { view = L"all", cond = 0, fieldMsg.clear(), draw = false, sel = draft().areas.empty() ? 0 : draft().areas[0].id; }
void App::loadPreset(int id) {
    if (asking()) dlg = {};  // 이전 레이아웃에 대한 물음이 새 레이아웃에 적용되지 않게 취소
    book.load(id), notes.clear(), clearView(), updateKeys(false), redraw();
}
bool App::asking() const {
    return dlg.type != Dialog::None && dlg.type != Dialog::Settings && dlg.type != Dialog::Notes && dlg.type != Dialog::Help;
}
bool App::answerFirst() {
    if (dlg.type == Dialog::None || !editor || !editor->visible()) return false;
    if (asking()) return showEditor(), true;
    stopCapture(), editor->closeEdit(true), dlg = {}, redraw();
    return false;
}
void App::save() {
    if (editor) editor->closeEdit(true);
    Layout old = book.current() ? *book.current() : Layout{};
    bool had = book.current();
    book.save(engine);
    if (persist()) say(L"‘" + draft().name + L"’ 레이아웃을 저장했습니다.");
    else if (had) *book.current() = old;  // 저장하지 못했으면 저장 안 된 상태로 표시
    else std::erase_if(book.presets, [&](auto& p) { return p.id == draft().id; });
    updateKeys(false), redraw();
}
void App::guard(Fn next) {
    if (!book.dirty()) return next();
    dlg = {};
    dlg.type = Dialog::Confirm, dlg.title = L"변경한 내용을 저장할까요?", dlg.body = L"‘" + draft().name + L"’ 레이아웃에 저장하지 않은 변경이 있습니다.";
    dlg.btns = {{L"취소", Btn::Normal, [] {}},
                {L"저장 안 함", Btn::Normal, [this, next] { book.revert(), next(); }},
                {L"저장", Btn::Primary, [this, next] { save(); if (!book.dirty()) next(); }}};
    redraw();
}
void App::newLayout() {
    guard([this] { book.openBlank(), notes.clear(), clearView(), updateKeys(false), redraw(); });
}
void App::finishApply(const Layout& l, const std::vector<MatchItem>& sure, const std::vector<MatchItem>& vague, bool gui) {
    Outcome o = engine.apply(l, sure, vague, gui);
    if (o.placed) learned = true;
    notes = o.notes, notesMsg = o.msg;
    if (gui && editor) editor->frontAfterApply();
    if (editor && editor->visible()) { say(o.msg, true); if (snack && !o.changed) snack->undo = false; }
    bool big = false;  // 단축키로 적용할 때마다 반복하지 않도록 창마다 한 번만 알림
    for (auto& n : notes) big |= n.big && toldBig_.insert(n.big).second;
    if (!gui && (o.skipped || !o.placed || big)) {
        wstring body = L"영역에 창을 먼저 넣으세요.";
        if (!notes.empty()) {
            body.clear();
            for (wchar_t c : notes[0].areas) body += (body.empty() ? L"영역 " : L", ") + wstring(1, c);
            body += (body.empty() ? L"" : L": ") + notes[0].text;
            if (notes.size() > 1) body += L" 외 " + std::to_wstring(notes.size() - 1) + L"건";
        }
        toast(o.placed && !o.skipped ? L"영역보다 큰 창이 있습니다" : o.placed ? L"창 " + std::to_wstring(o.placed) + L"개 " + (o.minimized ? L"적용" : L"배치") + L", " + std::to_wstring(o.skipped) + L"건 건너뜀" : L"배치한 창이 없습니다", body, notes.empty() ? L"" : L"자세히 보기", [this] { showNotes(); });
    }
    redraw();
}
void App::applyGui() {
    if (editor) editor->closeEdit(true);
    if (draft().empty()) return say(L"먼저 영역을 만드세요.");
    engine.refresh();
    auto m = engine.match(draft());
    if (m.vague.empty()) return finishApply(draft(), m.sure, {}, true);
    dlg = {}, dlg.type = Dialog::Match, dlg.title = L"배치할 창을 선택하세요", dlg.match = m;
    redraw();
}
void App::applyHot(int id) {
    if (editor) editor->closeEdit(true);
    engine.refresh();
    auto l = book.layoutOf(id);
    if (!l || l->empty()) return toast(L"배치할 영역이 없습니다", L"duruduru에서 영역을 먼저 만드세요.");
    auto m = engine.match(*l);
    if (!engine.hereWins().empty() && !engine.askAreas(*l, m).empty()) return openQuick(id);
    finishApply(*l, m.sure, m.vague, false);
}
void App::applyPreset(int id) {
    if (editor) editor->closeEdit(true);
    if (id != draft().id && !book.dirty()) loadPreset(id);
    applyHot(id);
}
void App::restore(bool gui) {
    Outcome o = engine.restore();
    notes = o.notes, notesMsg = o.msg;
    if (gui && editor && o.changed) editor->frontAfterApply();
    if (editor && editor->visible()) { say(o.msg, true); if (snack) snack->undo = false; }
    if (!gui && !o.placed && notes.empty()) toast(o.msg, L"적용한 배치가 있을 때 복원할 수 있습니다.");
    else if (!gui && !notes.empty()) toast(L"일부 창을 되돌리지 못했습니다", notes[0].text, L"자세히 보기", [this] { showNotes(); });
    redraw();
}
void App::assign(int a, WinKey w, int slot) {
    wstring t = engine.assign(draft(), a, w, slot);
    if (t.empty()) return;
    sel = a, say(t);
    updateKeys(false), redraw();
}
void App::assignActive(int id) {
    HWND h = GetForegroundWindow();
    engine.refresh();
    const Window* w = nullptr;
    for (auto& x : engine.wins)
        if (handle(x.key) == h && x.here) w = &x;
    Area* a = area(id);
    if (!a) return;
    if (!w) return toast(L"넣을 창이 없습니다", L"사용 중인 창을 먼저 선택하세요.");
    wstring name = engine.label(*w);
    assign(id, w->key);
    toast(L"영역 " + wstring(1, a->letter) + L"에 넣었습니다", L"‘" + name + L"’ 창은 다음 적용 때 배치됩니다.");
}
int App::addArea(const wstring& mon, Rect r) {
    Area a;
    a.letter = freeLetter(draft());
    if (!a.letter) return say(L"영역은 26개까지 만들 수 있습니다."), 0;
    a.id = newId(), a.mon = mon, a.r = r;
    fitArea(a.r, workOf(mon));
    draft().areas.insert(draft().areas.begin(), a);
    sel = a.id, fieldMsg.clear();
    say(L"영역 " + wstring(1, a.letter) + objParticle(a.letter) + L" 만들었습니다.");
    return a.id;
}
static Snap snapOf(App& a) { return {a.draft().id, a.sel, a.draft().areas, a.draft().mins, a.engine.links}; }
void App::addWindow(const wstring& mon, Rect r, WinKey k) {
    const Window* w = engine.win(k);
    if (!w) return;
    const wstring name = engine.label(*w);
    Snap s = snapOf(*this);
    const int id = addArea(mon, r);
    if (!id) return;
    engine.assign(draft(), id, k);
    const wchar_t c = area(id)->letter;
    cond = 0;
    say(L"영역 " + wstring(1, c) + objParticle(c) + L" 만들고 ‘" + name + L"’ 창을 넣었습니다.", false, s);
    updateKeys(false), redraw();
}
void App::deleteArea(int id) {
    Area* a = area(id);
    if (!a) return;
    Snap s = snapOf(*this);
    wchar_t c = a->letter;
    for (auto& x : a->slots) engine.links.erase(x.id);
    std::erase_if(draft().areas, [id](auto& x) { return x.id == id; });
    sel = draft().areas.empty() ? 0 : draft().areas[0].id, cond = 0, fieldMsg.clear();
    say(L"영역 " + wstring(1, c) + objParticle(c) + L" 삭제했습니다. 창은 그대로 있습니다.", false, s);
    updateKeys(false), redraw();
}
wstring App::placeName(int id) {
    const Area* a = area(id);
    return id == kMinTray ? L"최소화 칸" : a ? L"영역 " + wstring(1, a->letter) : L"";
}
void App::removeSlot(int id, int slot) {
    if (!draft().slotsOf(id)) return;
    const Window* w = engine.linked(slot);
    const wstring name = w ? L"‘" + engine.label(*w) + L"’ 창을" : L"자리를";
    Snap s = snapOf(*this);
    engine.remove(draft(), id, slot);
    cond = 0;
    say(name + L" " + placeName(id) + L"에서 뺐습니다.", false, s);
    redraw();
}
bool App::hasWindows() {
    return (view == L"all" && !draft().mins.empty()) || std::any_of(draft().areas.begin(), draft().areas.end(), [&](auto& a) { return (view == L"all" || view == a.mon) && !a.slots.empty(); });
}
void App::resetWindows() {
    if (!hasWindows()) return;
    Snap s = snapOf(*this);
    for (auto& a : draft().areas) {
        if (view != L"all" && view != a.mon) continue;
        for (auto& x : a.slots) engine.links.erase(x.id);
        a.slots.clear();
    }
    const bool mins = view == L"all" && !draft().mins.empty();
    if (mins) {
        for (auto& x : draft().mins) engine.links.erase(x.id);
        draft().mins.clear();
    }
    cond = 0, fieldMsg.clear();
    say(wstring(mins ? L"영역과 최소화 칸" : L"영역") + L"에 넣은 프로그램을 모두 비웠습니다. 영역과 창은 그대로 있습니다.", false, s);
    redraw();
}
void App::useTemplate(const wstring& mon, int i) {
    const Monitor* m = engine.mon(mon);
    if (!m) return;
    std::optional<Snap> s;
    if (std::any_of(draft().areas.begin(), draft().areas.end(), [&](auto& a) { return a.mon == mon; })) s = snapOf(*this);
    auto& t = templatesFor(*m)[i];
    applyTemplate(draft(), *m, t);
    for (auto& a : draft().areas)
        if (a.mon == mon) { sel = a.id; break; }
    cond = 0, fieldMsg.clear(), draw = false;
    say(m->name + L"에 ‘" + t.name + L"’ 배치를 넣었습니다.", false, s);
    updateKeys(false), redraw();
}
void App::fitToWindows(const std::vector<int>& ids) {
    Snap s = snapOf(*this);
    wstring done, cut, over;
    auto add = [](wstring& t, wchar_t c) { if (t.find(c) == wstring::npos) t += (t.empty() ? L"" : L", ") + wstring(1, c); };
    const Area* last = nullptr;
    for (int id : ids) {
        Area* a = area(id);
        if (!a || !engine.canGrow(draft(), *a)) continue;
        auto g = engine.grow(draft(), id);
        for (wchar_t c : g.cut) add(cut, c);
        for (wchar_t c : g.over) add(over, c);
        add(done, a->letter), last = a, sel = id;
    }
    if (!last) return;
    fieldMsg.clear();
    wstring t = L"영역 " + done + (done.size() > 1 ? L" 크기를 창에 맞췄습니다." : L" 크기를 " + std::to_wstring(last->r.w) + L" × " + std::to_wstring(last->r.h) + L" 픽셀로 맞췄습니다.");
    if (!cut.empty()) t += L" 옆 영역 " + cut + L" 크기는 줄였습니다.";
    if (!over.empty()) t += L" 영역 " + over + L" 위치와 겹칩니다.";
    say(t, false, s);
    redraw();
}
void App::undoEdit(const Snap& s0) {
    Snap s = s0;
    snack.reset();
    if (s.layout != draft().id) return;
    draft().areas = s.areas, draft().mins = s.mins, engine.links = s.links, sel = s.sel, cond = 0;
    engine.refresh(), updateKeys(false), redraw();
}
void App::setRatioOf(int id, bool width, double f) {
    Area* a = area(id);
    if (!a) return;
    const Rect w = workOf(a->mon), lo = engine.least(draft(), *a);
    const int full = width ? w.w : w.h, min = width ? lo.w : lo.h;
    fieldMsg.clear();
    if (min > (width ? kMinW : kMinH) && ratioPx(w, width, f) < min) f = (double)min / full, fieldMsg = L"이 영역의 창은 " + std::to_wstring(min) + L" 픽셀보다 작아지지 않아 그 크기로 맞췄습니다.";
    setRatio(a->r, w, width, f);
    say(L"영역 " + wstring(1, a->letter) + L" 크기를 " + std::to_wstring(a->r.w) + L" × " + std::to_wstring(a->r.h) + L" 픽셀로 맞췄습니다.");
    redraw();
}
void App::showNotes() { showEditor(), dlg = {}, dlg.type = Dialog::Notes, dlg.title = L"배치 결과", redraw(); }
void App::openHelp(int tab) { showEditor(), dlg = {}, dlg.type = Dialog::Help, dlg.title = L"도움말", dlg.tab = tab, redraw(); }
void App::openSettings(int tab) { showEditor(), dlg = {}, dlg.type = Dialog::Settings, dlg.title = L"설정", dlg.tab = tab, redraw(); }
void App::toggleQuick() {
    if (quick && quick->visible()) quick->close(true);
    else openQuick();
}
void App::openQuick(int id) {
    if (editor) editor->closeEdit(true);
    HWND f = GetForegroundWindow();
    DWORD pid = 0;
    GetWindowThreadProcessId(f, &pid);
    engine.refresh();
    WinKey k{(uint64_t)(uintptr_t)f, pid};
    if (!engine.win(k)) {
        k = {};
        if (pid == GetCurrentProcessId() && !(editor && f == editor->hwnd()))  // 트레이에서 열었으면 직전에 쓰던 창으로 복귀
            for (auto w : engine.hereWins())
                if (w->state != WinState::Min) { k = w->key; f = handle(k); break; }
    }
    if (!quick) quick = std::make_unique<QuickWnd>();
    quick->open(id ? id : draft().id, k, f);
}

// ---- 단축키 ----
std::vector<KeyDef> App::keys() {
    std::vector<KeyDef> v{
        {L"c:0", L"현재 레이아웃 적용", set.keys[kApply], [this] { applyHot(draft().id); }},
        {L"c:1", L"직전 배치 복원", set.keys[kRestore], [this] { restore(false); }},
        {L"c:2", L"duruduru 창 열기", set.keys[kOpen], [this] { showEditor(); }},
        {L"c:3", L"빠른 배치 열기", set.keys[kQuick], [this] { toggleQuick(); }}};
    for (auto& p : book.presets) v.push_back({L"p:" + std::to_wstring(p.id), L"‘" + p.name + L"’ 바로 적용", p.hotkey, [this, id = p.id] { applyPreset(id); }});
    for (auto& a : draft().areas) v.push_back({L"a:" + std::to_wstring(a.id), L"사용 중인 창을 영역 " + wstring(1, a.letter) + L"에 넣기", a.hotkey, [this, id = a.id] { assignActive(id); }});
    for (auto& k : v) k.failed = failed_.contains(k.id);
    return v;
}
void App::setKey(const wstring& id, Hotkey k) {
    int n = _wtoi(id.c_str() + 2);
    if (id[0] == L'c') set.keys[n] = k;
    else if (id[0] == L'p') { if (auto p = book.preset(n)) p->hotkey = k; if (draft().id == n) draft().hotkey = k; }
    else if (auto a = area(n)) a->hotkey = k;
    if (id[0] != L'a') persist();  // 영역 단축키는 레이아웃을 저장할 때 함께 저장
}
void App::updateKeys(bool warn) {
    if (!capId.empty()) return;
    std::vector<std::pair<wstring, Hotkey>> sig;
    auto ks = keys();
    for (auto& k : ks) sig.push_back({k.id, k.key});
    if (sig == keySig_ && !warn) return;
    for (auto& [n, _] : keyIds_) UnregisterHotKey(ctl, n);
    keyIds_.clear();
    auto old = failed_;
    failed_.clear();
    keySig_ = sig;
    int n = 1;
    const KeyDef* bad = nullptr;
    for (auto& k : ks) {
        if (!k.key) continue;
        unsigned vk = k.key.vk;
#ifdef DD_TEST_HOOKS
        if (vk >= 'A' && vk <= 'Z') vk += 0x80;  // 실행 중인 duruduru가 쓰는 키와 겹치지 않게 없는 키로 등록
#endif
        if (RegisterHotKey(ctl, n, k.key.mods | MOD_NOREPEAT, vk)) keyIds_[n++] = k.id;
        else { failed_.insert(k.id); if (!bad && (warn || !old.contains(k.id))) bad = &k; }
    }
    if (bad) toast(L"단축키를 사용할 수 없습니다", keyText(bad->key) + L" 키는 다른 프로그램이 쓰고 있습니다. ‘" + bad->label + L"’에 다른 키를 지정하세요.", L"단축키 변경", [this] { openSettings(0); });
}
static LRESULT CALLBACK keyHook(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION && g_app && !g_app->capId.empty()) {
        auto k = (KBDLLHOOKSTRUCT*)l;
        DWORD vk = k->vkCode;
        bool mod = vk == VK_LWIN || vk == VK_RWIN || (vk >= VK_LSHIFT && vk <= VK_RMENU) || vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU;
        if (!mod && (w == WM_KEYDOWN || w == WM_SYSKEYDOWN)) {
            auto dn = [](int v) { return GetAsyncKeyState(v) < 0; };
            unsigned m = (dn(VK_CONTROL) ? MOD_CONTROL : 0) | (dn(VK_MENU) ? MOD_ALT : 0) | (dn(VK_SHIFT) ? MOD_SHIFT : 0) | (dn(VK_LWIN) || dn(VK_RWIN) ? MOD_WIN : 0);
            PostMessageW(g_app->ctl, kKeyMsg, m, vk);
            return 1;
        }
    }
    return CallNextHookEx(nullptr, code, w, l);
}
void App::startCapture(const wstring& id) {
    stopCapture();
    for (auto& [n, _] : keyIds_) UnregisterHotKey(ctl, n);  // 입력하는 동안 기존 단축키 중지
    keyIds_.clear(), keySig_.clear();
    capId = id, capErr.clear();
    hook_ = SetWindowsHookExW(WH_KEYBOARD_LL, keyHook, GetModuleHandleW(nullptr), 0);
#ifdef DD_TEST_HOOKS
    if (hook_ && !env(L"DD_TEST_NOHOOK").empty()) UnhookWindowsHookEx(hook_), hook_ = nullptr;
#endif
    if (!hook_) {  // 키를 받을 수 없으므로 기다리지 않고 기존 단축키로 되돌림
        stopCapture();
        toast(L"단축키 입력을 시작하지 못했습니다", L"다시 눌러 보세요.");
        return;
    }
    redraw();
}
void App::stopCapture() {
    if (capId.empty()) return;
    if (hook_) UnhookWindowsHookEx(hook_), hook_ = nullptr;
    capId.clear(), capErr.clear();
    if (!exiting_) updateKeys(false);
    redraw();
}
void App::captured(Hotkey k) {
    if (capId.empty()) return;
    if (k.vk == VK_ESCAPE && !k.mods) return stopCapture();
    wstring dup;
    for (auto& d : keys())
        if (d.key == k && d.id != capId) dup = d.label;
    capErr.clear();
    if (!(k.mods & (MOD_CONTROL | MOD_ALT))) capErr = L"Ctrl 또는 Alt를 함께 누르세요.";
    else if (!dup.empty()) capErr = keyText(k) + L" 키는 ‘" + dup + L"’에서 쓰고 있습니다.";
    else if (!RegisterHotKey(ctl, 9999, k.mods | MOD_NOREPEAT, k.vk)) capErr = keyText(k) + L" 키는 다른 프로그램이 쓰고 있습니다. 다른 키를 누르세요.";
    else {
        UnregisterHotKey(ctl, 9999);
        wstring id = capId;
        setKey(id, k), stopCapture();
    }
    redraw();
}

// ---- 트레이 ----
void App::tray(DWORD op) {
    NOTIFYICONDATAW n{sizeof n};
    n.hWnd = ctl, n.uID = 1, n.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP, n.uCallbackMessage = kTrayMsg;
    n.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    wcscpy_s(n.szTip, L"duruduru");
    if (!Shell_NotifyIconW(op, &n) && op == NIM_ADD) SetTimer(ctl, 3, 2000, nullptr);  // 로그인 직후에는 작업 표시줄이 아직 없을 수 있음
    else if (op == NIM_ADD) {
        KillTimer(ctl, 3);
        n.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &n);
    }
}
std::vector<MenuItem> App::layoutMenu(bool tray) {
    std::vector<MenuItem> v;
    for (auto& p : book.presets) {
        MenuItem m;
        m.text = p.name, m.check = p.id == draft().id;
        m.thumb = [this, id = p.id](Surface& u, R r) { if (auto l = book.layoutOf(id)) drawLayout(u, *l, r); };
        m.run = tray ? Fn([this, id = p.id] { if (!answerFirst()) applyPreset(id); }) : Fn([this, id = p.id] { if (id != draft().id) guard([this, id] { loadPreset(id); }); });
        v.push_back(m);
    }
    return v;
}
void App::trayMenu(POINT p) {
    engine.refresh();
    std::vector<MenuItem> v{{L"열기", "open", [this] { showEditor(); }}, {L"빠른 배치", "pop", [this] { if (!answerFirst()) openQuick(); }}, menuLine(), menuHead(L"레이아웃 적용")};
    auto ls = layoutMenu(true);
    if (ls.empty()) { MenuItem m; m.text = L"저장한 레이아웃 없음", m.off = true; v.push_back(m); }
    v.insert(v.end(), ls.begin(), ls.end());
    v.push_back(menuLine());
    MenuItem r{L"직전 배치 복원", "undo", [this] { restore(false); }};
    r.off = engine.history.empty();
    v.push_back(r);
    v.push_back({L"도움말", "help", [this] { openHelp(); }});
    v.push_back({L"종료", "exit", [this] { quit(); }});
    MenuWnd::open(ctl, {p.x, p.y, p.x, p.y}, std::move(v), 0);
}

// ---- 알림. 입력 중인 창의 포커스를 가져오지 않는 작은 창 ----
class Toast : public Surface {
public:
    wstring head, body, btn;
    Fn run;
    static std::vector<Toast*> all;
    static void place() {
        RECT k{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &k, 0);
        int y = k.bottom;
        for (auto i = all.rbegin(); i != all.rend(); ++i) {
            auto t = *i;
            SetWindowPos(t->h_, nullptr, k.right - 380, y - 100, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            t->dpi_ = (float)GetDpiForWindow(t->h_);
            float s = t->scale(), h = 13 + 22 + t->measure(t->body, fBody, 300).height + (t->btn.empty() ? 0 : 34) + 14;
            int W = std::lround(368 * s), H = std::lround(h * s), g = std::lround(12 * s);
            y -= H + g;
            SetWindowPos(t->h_, HWND_TOPMOST, k.right - W - g, y, W, H, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
    }
    void remove() {
        if (!std::erase(all, this)) return;
        ShowWindow(h_, SW_HIDE);
        PostMessageW(h_, WM_APP + 95, 0, 0);
        place();
    }

protected:
    void build() override {
        R c = client();
        fill(c, T.panel), frame(c, T.line2);
        logo(14, 14, 20);
        text(head, {45, 13, c.w - 90, 22}, fBold, T.ink);
        iconBtn(L"x", {c.w - 38, 9, 28, 28}, "x", L"알림 닫기", [this] { remove(); });
        float h = measure(body, fBody, 300).height;
        text(body, {45, 35, 300, h + 2}, fBody, T.ink2, kWrap | kTop);
        if (!btn.empty()) button(L"go", {45, 35 + h + 8, width(btn, fSmallB) + 22, 26}, btn, Btn::Mini, [this] { Fn f = run; remove(); if (f) f(); });
    }
    LRESULT onMessage(UINT m, WPARAM w, LPARAM l) override {
        if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (m == WM_TIMER && w == 7) { if (mouse().x < 0) remove(); else SetTimer(h_, 7, 2000, nullptr); return 0; }
        if (m == WM_APP + 95) { delete this; return 0; }
        return base(m, w, l);
    }
};
std::vector<Toast*> Toast::all;
void App::toast(const wstring& head, const wstring& body, const wstring& btn, Fn run) {
    while (Toast::all.size() >= 3) Toast::all.front()->remove();
    auto t = new Toast;
    t->head = head, t->body = body, t->btn = btn, t->run = std::move(run);
    if (!t->create(DD_ID L".toast", head.c_str(), WS_POPUP, WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, nullptr, true)) { delete t; return; }
    Toast::all.push_back(t);
    SetTimer(t->hwnd(), 7, 9000, nullptr);
    Toast::place();
}

// ---- 제어 창 ----
LRESULT App::control(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == kShowMsg) { showEditor(); return 0; }
    if (taskbarMsg_ && m == taskbarMsg_) { tray(NIM_ADD); return 0; }
    switch (m) {
        case WM_HOTKEY: {
            auto i = keyIds_.find((int)w);
            if (i == keyIds_.end()) return 0;
            bool open = i->second == L"c:2", q = i->second == L"c:3";
            if (!open && answerFirst()) return 0;
            if (quick && quick->visible() && !q) quick->close(true);
            MenuWnd::close();
            for (auto& k : keys())
                if (k.id == i->second) { Fn f = k.run; f(); break; }
            return 0;
        }
        case kKeyMsg: captured({(unsigned)w, (unsigned)l}); return 0;
        case kTrayMsg:
            if (LOWORD(l) == NIN_SELECT || LOWORD(l) == NIN_KEYSELECT) showEditor();
            else if (LOWORD(l) == WM_CONTEXTMENU) SetForegroundWindow(h), trayMenu({(short)LOWORD(w), (short)HIWORD(w)});
            return 0;
        case WM_TIMER:
            if (w == 1 && !(editor && editor->dragging())) refresh();
            if (w == 2) KillTimer(h, 2), snack.reset(), redraw();
            if (w == 3) tray(NIM_ADD);
            return 0;
        case WM_DISPLAYCHANGE: refresh(), Toast::place(), redraw(); return 0;
        case WM_SETTINGCHANGE:
            if (w == SPI_SETWORKAREA) refresh(), Toast::place();
            if (l && !wcscmp((const wchar_t*)l, L"ImmersiveColorSet")) { T = Theme::load(), redraw(); for (auto t : Toast::all) t->redraw(); }
            return 0;
        case WM_CLOSE: quit(); return 0;
        case WM_QUERYENDSESSION: return canEndSession(l);
        case WM_ENDSESSION: if (w) tray(NIM_DELETE); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

}  // namespace dd

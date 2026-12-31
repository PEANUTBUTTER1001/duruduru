#include "platform.h"

#include <ole2.h>

#include <dwmapi.h>
#include <exdisp.h>
#include <propkey.h>
#include <propvarutil.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <wrl/client.h>

namespace dd {
using Microsoft::WRL::ComPtr;
using std::wstring;

static Rect fromRECT(const RECT& r) { return {r.left, r.top, r.right - r.left, r.bottom - r.top}; }
HWND handle(WinKey k) { return (HWND)(uintptr_t)k.hwnd; }
bool alive(WinKey k) {
    DWORD pid = 0;
    return IsWindow(handle(k)) && GetWindowThreadProcessId(handle(k), &pid) && pid == k.pid;
}
Rect visibleRect(HWND h) {
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)) || r.right <= r.left) GetWindowRect(h, &r);
    return fromRECT(r);
}

// 사용자가 테두리를 끌어 크기를 바꿀 수 없는 창. 이런 창은 최소 크기를 알리지 않고, 밖에서 크기를 바꾸면 화면이 잘리기도 함
static bool fixedSize(HWND h) {
    const LONG_PTR s = GetWindowLongPtrW(h, GWL_STYLE);
    return (s & WS_CAPTION) == WS_CAPTION && !(s & WS_THICKFRAME);
}
// 지금 잴 수 없는 최소화·최대화 창의 투명 테두리 두께. 일반 창의 표준 값
static int hiddenBorder(HWND h) {
    const UINT dpi = GetDpiForWindow(h);
    return fixedSize(h) || GetWindowLongPtrW(h, GWL_STYLE) & WS_THICKFRAME ? GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi) - 1 : 0;
}

// ---- 모니터 ----
std::vector<Monitor> listMonitors() {
    std::map<wstring, std::pair<wstring, wstring>> names;  // GDI 이름 → (장치 경로, 표시 이름)
    UINT32 np = 0, nm = 0;
    for (int tries = 0; tries < 3; ++tries) {
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm) != ERROR_SUCCESS) break;
        std::vector<DISPLAYCONFIG_PATH_INFO> ps(np);
        std::vector<DISPLAYCONFIG_MODE_INFO> ms(nm);
        LONG e = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, ps.data(), &nm, ms.data(), nullptr);
        if (e == ERROR_INSUFFICIENT_BUFFER) continue;
        if (e != ERROR_SUCCESS) break;
        for (UINT32 i = 0; i < np; ++i) {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME src{};
            src.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof src, ps[i].sourceInfo.adapterId, ps[i].sourceInfo.id};
            DISPLAYCONFIG_TARGET_DEVICE_NAME tgt{};
            tgt.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof tgt, ps[i].targetInfo.adapterId, ps[i].targetInfo.id};
            if (DisplayConfigGetDeviceInfo(&src.header) || DisplayConfigGetDeviceInfo(&tgt.header)) continue;
            names.try_emplace(src.viewGdiDeviceName, tgt.monitorDevicePath, tgt.monitorFriendlyDeviceName);
        }
        break;
    }
    struct Ctx { std::vector<Monitor> v; decltype(names)& n; } ctx{{}, names};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR h, HDC, LPRECT, LPARAM p) -> BOOL {
        auto& c = *(Ctx*)p;
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof mi;
        if (!GetMonitorInfoW(h, &mi)) return TRUE;
        Monitor m;
        m.full = fromRECT(mi.rcMonitor), m.work = fromRECT(mi.rcWork), m.primary = mi.dwFlags & MONITORINFOF_PRIMARY;
        UINT dx = 96, dy = 96;
        if (SUCCEEDED(GetDpiForMonitor(h, MDT_EFFECTIVE_DPI, &dx, &dy))) m.dpi = dx;
        auto i = c.n.find(mi.szDevice);
        if (i != c.n.end()) m.id = i->second.first, m.name = i->second.second;
        if (m.id.empty()) m.id = mi.szDevice;
        if (m.name.empty()) m.name = L"모니터 " + std::to_wstring(c.v.size() + 1);
        c.v.push_back(m);
        return TRUE;
    }, (LPARAM)&ctx);
    // 같은 이름의 모니터는 번호로 구분
    std::map<wstring, int> total, seen;
    for (auto& m : ctx.v) ++total[m.name];
    for (auto& m : ctx.v)
        if (total[m.name] > 1) { wstring n = m.name; m.name += L" (" + std::to_wstring(++seen[n]) + L")"; }
    return ctx.v;
}

// ---- 창 식별 ----
wstring appUserModelId(HWND h) {
    ComPtr<IPropertyStore> ps;
    if (FAILED(SHGetPropertyStoreForWindow(h, IID_PPV_ARGS(&ps)))) return L"";
    PROPVARIANT v;
    PropVariantInit(&v);
    wstring r;
    if (SUCCEEDED(ps->GetValue(PKEY_AppUserModel_ID, &v)) && v.vt == VT_LPWSTR && v.pwszVal) r = v.pwszVal;
    PropVariantClear(&v);
    return r;
}
static wstring readDescription(const wstring& path) {
    DWORD z = 0, n = GetFileVersionInfoSizeW(path.c_str(), &z);
    if (!n) return L"";
    std::vector<BYTE> buf(n);
    if (!GetFileVersionInfoW(path.c_str(), 0, n, buf.data())) return L"";
    struct LC { WORD l, c; }* lc = nullptr;
    UINT len = 0;
    if (!VerQueryValueW(buf.data(), L"\\VarFileInfo\\Translation", (void**)&lc, &len) || len < sizeof(LC)) return L"";
    wchar_t key[64];
    swprintf_s(key, L"\\StringFileInfo\\%04x%04x\\FileDescription", lc->l, lc->c);
    wchar_t* s = nullptr;
    if (!VerQueryValueW(buf.data(), key, (void**)&s, &len) || !s || !len) return L"";
    return s;
}
static wstring description(const wstring& path) {
    static std::map<wstring, wstring> cache;
    auto i = cache.find(path);
    return i != cache.end() ? i->second : cache[path] = readDescription(path);
}
WinPlatform::AppInfo WinPlatform::process(DWORD pid) {
    if (auto i = procs_.find(pid); i != procs_.end()) return i->second;
    AppInfo a;
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t buf[1024];
        DWORD n = 1024;
        if (QueryFullProcessImageNameW(p, 0, buf, &n)) a.path = buf;
        CloseHandle(p);
    }
    if (!a.path.empty()) {
        a.exe = PathFindFileNameW(a.path.c_str());
        a.program = _wcsicmp(a.exe.c_str(), L"explorer.exe") ? description(a.path) : L"파일 탐색기";
        if (a.program.empty()) a.program = a.exe.substr(0, a.exe.rfind(L'.'));
    }
    return procs_[pid] = a;
}
bool WinPlatform::describe(HWND h, Window& w) {
    if (!IsWindowVisible(h)) return false;
    LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE), ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if ((ex & WS_EX_TOOLWINDOW) && !(ex & WS_EX_APPWINDOW)) return false;
    if (GetWindow(h, GW_OWNER) && !(ex & WS_EX_APPWINDOW)) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (!pid || pid == GetCurrentProcessId()) return false;
    wchar_t cls[128]{}, text[512]{};
    GetClassNameW(h, cls, 128);
    if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW")) return false;
    GetWindowTextW(h, text, 512);  // 다른 프로세스의 창은 기다리지 않고 저장된 제목을 읽음
    if (!*text) return false;
    int cloak = 0;
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloak, sizeof cloak);
    if (cloak) {
        BOOL cur = TRUE;
        if (cloak != DWM_CLOAKED_SHELL || !desks_ || FAILED(desks_->IsWindowOnCurrentVirtualDesktop(h, &cur)) || cur) return false;
        w.here = false;
    }
    w.key = {(uint64_t)(uintptr_t)h, pid};
    w.title = text;
    w.topmost = ex & WS_EX_TOPMOST;
    AppInfo a = process(pid);
    if (_wcsicmp(a.exe.c_str(), kUnknownApp.c_str()) == 0) {
        struct Ctx { DWORD host, real; } c{pid, 0};
        EnumChildWindows(h, [](HWND k, LPARAM p) -> BOOL {
            auto& c = *(Ctx*)p;
            wchar_t n[64]{};
            DWORD q = 0;
            GetClassNameW(k, n, 64), GetWindowThreadProcessId(k, &q);
            if (q != c.host && !wcscmp(n, L"Windows.UI.Core.CoreWindow")) { c.real = q; return FALSE; }
            return TRUE;
        }, (LPARAM)&c);
        AppInfo r = c.real ? process(c.real) : AppInfo{};
        if (!r.exe.empty()) store_[w.key] = {r, appUserModelId(h)};
        if (auto i = store_.find(w.key); i != store_.end()) a = i->second.first, w.appId = i->second.second;
        else a.program = L"Windows 앱";
    }
    if (a.exe.empty()) a.exe = L"(알 수 없음)", a.program = L"알 수 없는 프로그램";
    w.exe = a.exe, w.exePath = a.path, w.program = a.program;

    Rect vis = visibleRect(h);
    w.rect = w.shown = vis;
    WINDOWPLACEMENT wp{sizeof wp};
    GetWindowPlacement(h, &wp);
    MONITORINFO mi{sizeof mi};
    HMONITOR m = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
    GetMonitorInfoW(m, &mi);
    Rect full = fromRECT(mi.rcMonitor);
    auto normal = [&] {  // rcNormalPosition은 작업 영역 기준 좌표
        Rect r = fromRECT(wp.rcNormalPosition);
        const int t = hiddenBorder(h);
        r.x += mi.rcWork.left - mi.rcMonitor.left + t, r.y += mi.rcWork.top - mi.rcMonitor.top;
        r.w -= 2 * t, r.h -= t;
        return r;
    };
    if (IsIconic(h)) w.state = WinState::Min, w.rect = w.shown = normal();
    else if (IsZoomed(h)) {
        w.state = WinState::Max, w.rect = normal();
    } else if (vis.x <= full.x && vis.y <= full.y && vis.r() >= full.r() && vis.b() >= full.b() && (style & (WS_CAPTION | WS_THICKFRAME)) != (WS_CAPTION | WS_THICKFRAME))
        w.state = WinState::Full;
    return true;
}

// 탐색기 창의 현재 폴더 경로. 확인할 수 없으면 비워 둠
static void explorerPaths(std::vector<Window>& wins) {
    if (std::none_of(wins.begin(), wins.end(), [](auto& w) { return !_wcsicmp(w.exe.c_str(), L"explorer.exe"); })) return;
    ComPtr<IShellWindows> sw;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&sw)))) return;
    long n = 0;
    sw->get_Count(&n);
    struct Tab { wstring name, path; };
    std::map<uint64_t, std::vector<Tab>> tabs;
    for (long i = 0; i < n; ++i) {
        VARIANT v;
        VariantInit(&v);
        v.vt = VT_I4, v.lVal = i;
        ComPtr<IDispatch> d;
        ComPtr<IWebBrowserApp> b;
        if (sw->Item(v, &d) != S_OK || !d || FAILED(d.As(&b))) continue;
        SHANDLE_PTR h = 0;
        BSTR url = nullptr, name = nullptr;
        b->get_HWND(&h), b->get_LocationURL(&url), b->get_LocationName(&name);
        wchar_t path[2048];
        DWORD len = 2048;
        if (url && SUCCEEDED(PathCreateFromUrlW(url, path, &len, 0))) tabs[(uint64_t)h].push_back({name ? name : L"", path});
        SysFreeString(url), SysFreeString(name);
    }
    for (auto& w : wins) {
        auto i = tabs.find(w.key.hwnd);
        if (i == tabs.end()) continue;
        auto& t = i->second;
        if (t.size() == 1) w.path = t[0].path;
        else {  // 탭이 여러 개면 창 제목과 같은 탭이 하나일 때만 표시
            const Tab* hit = nullptr;
            int same = 0;
            for (auto& x : t)
                if (!x.name.empty() && w.title.rfind(x.name, 0) == 0) hit = &x, ++same;
            if (same == 1) w.path = hit->path;
        }
    }
}

WinPlatform::WinPlatform() { CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&desks_)); }
WinPlatform::~WinPlatform() {
    if (desks_) desks_->Release();
}
void WinPlatform::scan(std::vector<Window>& wins, std::vector<Monitor>& mons) {
    mons = listMonitors();
    wins.clear();
    procs_.clear();
    std::vector<HWND> hs;
    EnumWindows([](HWND h, LPARAM p) -> BOOL { ((std::vector<HWND>*)p)->push_back(h); return TRUE; }, (LPARAM)&hs);
    for (HWND h : hs) {
        Window w;
        if ((!only || only(h)) && describe(h, w)) wins.push_back(w);
    }
    explorerPaths(wins);
    std::erase_if(store_, [](auto& p) { return !alive(p.first); });
}

// ---- 배치와 복원 ----
static Fail lastFail(HWND h) {
    DWORD e = GetLastError();
    return !IsWindow(h) ? Fail::Gone : e == ERROR_ACCESS_DENIED ? Fail::Elevated : Fail::Other;
}
static bool moveRaw(HWND h, const RECT& r) {
    return SetWindowPos(h, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}
bool WinPlatform::snapshot(const Window& w, Before& out) {
    if (!alive(w.key)) return false;
    HWND h = handle(w.key);
    RECT r{};
    WINDOWPLACEMENT wp{sizeof wp};
    if (!GetWindowRect(h, &r) || !GetWindowPlacement(h, &wp)) return false;
    static_assert(sizeof(WINDOWPLACEMENT) == 44 && sizeof(RECT) == 16);
    out.key = w.key, out.rect = w.state == WinState::Normal ? visibleRect(h) : w.rect, out.state = w.state;
    memcpy(out.raw.data(), &r, 16);
    memcpy(out.raw.data() + 4, &wp, 44);
    return true;
}
PlaceResult WinPlatform::place(const Window& w, const Rect& target) {
    Rect want = target;
    if (!alive(w.key)) return {Fail::Gone, {}};
    HWND h = handle(w.key);
    if (IsHungAppWindow(h)) return {Fail::Hung, {}};
    HWND fg = GetForegroundWindow();
    const bool changed = IsIconic(h) || IsZoomed(h);
    Before old;
    if (changed && !snapshot(w, old)) return {Fail::Gone, {}};
    auto undo = [&](Fail e) {  // 옮기지 못한 창은 원래 상태로 유지
        if (changed && IsWindow(h)) restore(old);
        return PlaceResult{e, {}};
    };
    if (changed) {
        WINDOWPLACEMENT wp{sizeof wp};
        GetWindowPlacement(h, &wp);
        wp.flags = 0, wp.showCmd = SW_SHOWNOACTIVATE;  // 최소화 전 최대화였던 창도 일반 창으로
        SetLastError(0);
        if (!SetWindowPlacement(h, &wp)) return {lastFail(h), {}};
        if (IsIconic(h) || IsZoomed(h)) ShowWindow(h, SW_SHOWNOACTIVATE);
        if (IsIconic(h) || IsZoomed(h)) return undo(Fail::Other);
    }
    const bool fixed = fixedSize(h);  // 크기는 그대로 두고 위치만 변경
    // 투명 테두리는 창과 배율에 따라 달라 이동할 때마다 다시 측정
    Rect got;
    for (int i = 0; i < 3; ++i) {
        RECT o{};
        GetWindowRect(h, &o);
        Rect v = visibleRect(h);
        if (fixed) want.w = v.w, want.h = v.h;
        RECT t{want.x - (v.x - o.left), want.y - (v.y - o.top), want.r() + (o.right - v.r()), want.b() + (o.bottom - v.b())};
        SetLastError(0);
        if (!moveRaw(h, t)) return undo(lastFail(h));
        got = visibleRect(h);
        if (got == want) break;
    }
    if (HWND now = GetForegroundWindow(); now != fg && now == h && IsWindow(fg)) SetForegroundWindow(fg);
    return {IsWindow(h) ? Fail::None : Fail::Gone, got};
}
Fail WinPlatform::minimize(const Window& w) {
    if (!alive(w.key)) return Fail::Gone;
    HWND h = handle(w.key);
    if (IsHungAppWindow(h)) return Fail::Hung;
    if (IsIconic(h)) return Fail::None;
    if (limits(w).denied) return Fail::Elevated;
    SetLastError(0);
    // 쓰고 있던 창이면 다음 창이 이어서 활성화되게 하고, 아니면 지금 쓰는 창을 그대로 유지
    ShowWindow(h, GetForegroundWindow() == h ? SW_MINIMIZE : SW_SHOWMINNOACTIVE);
    return !IsWindow(h) ? Fail::Gone : IsIconic(h) ? Fail::None : lastFail(h);
}
SizeLimit WinPlatform::limits(const Window& w) {
    HWND h = handle(w.key);
    SizeLimit none;
    none.failed = true;
    if (!alive(w.key) || IsHungAppWindow(h)) return none;
    if (locked && locked(h)) { none.failed = false, none.denied = true; return none; }
    MINMAXINFO mm{};
    DWORD_PTR res = 0;
    SetLastError(0);
    // 화면을 그리는 중에도 호출되므로 다른 메시지를 처리하지 않고 짧게만 대기
    if (!SendMessageTimeoutW(h, WM_GETMINMAXINFO, 0, (LPARAM)&mm, SMTO_ABORTIFHUNG | SMTO_BLOCK, 100, &res)) {
        none.denied = GetLastError() == ERROR_ACCESS_DENIED, none.failed = !none.denied;
        return none;
    }
    RECT o{};
    GetWindowRect(h, &o);
    Rect v = visibleRect(h);  // 투명 테두리를 뺀, 눈에 보이는 크기로 환산
    int bw = (int)(o.right - o.left) - v.w, bh = (int)(o.bottom - o.top) - v.h;
    const UINT dpi = GetDpiForWindow(h);
    if (IsIconic(h) || IsZoomed(h)) {  // 지금 테두리를 잴 수 없으면 일반 창의 표준 테두리로 계산
        const int t = hiddenBorder(h);
        bw = 2 * t, bh = t;
        WINDOWPLACEMENT wp{sizeof wp};
        GetWindowPlacement(h, &wp);
        const Rect n = fromRECT(wp.rcNormalPosition);
        v.w = n.w - bw, v.h = n.h - bh;
    }
    if (fixedSize(h)) return {v.w, v.h, v.w, v.h, dpi};
    auto cut = [](LONG n, int border) { return std::max(0, (int)n - border); };
    return {cut(mm.ptMinTrackSize.x, bw), cut(mm.ptMinTrackSize.y, bh), cut(mm.ptMaxTrackSize.x, bw), cut(mm.ptMaxTrackSize.y, bh), dpi};
}
void WinPlatform::raise(const std::vector<WinKey>& front) {
    if (front.empty()) return;
    auto each = [&](HWND after) {
        for (auto i = front.rbegin(); i != front.rend(); ++i)
            if (alive(*i) && !IsHungAppWindow(handle(*i))) SetWindowPos(handle(*i), after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    };
    each(HWND_TOP);
    // 다른 창이 여전히 앞에 있으면 '항상 위'를 잠깐 거쳐 일반 창 중 맨 앞으로 이동
    std::vector<HWND> want, now;
    for (auto& k : front)
        if (alive(k) && !(GetWindowLongPtrW(handle(k), GWL_EXSTYLE) & WS_EX_TOPMOST)) want.push_back(handle(k));
    EnumWindows([](HWND h, LPARAM p) -> BOOL {
        int c = 0;
        DwmGetWindowAttribute(h, DWMWA_CLOAKED, &c, sizeof c);
        if (IsWindowVisible(h) && !IsIconic(h) && !c && !(GetWindowLongPtrW(h, GWL_EXSTYLE) & (WS_EX_TOPMOST | WS_EX_TOOLWINDOW))) ((std::vector<HWND>*)p)->push_back(h);
        return TRUE;
    }, (LPARAM)&now);
    if (now.size() >= want.size() && std::equal(want.begin(), want.end(), now.begin())) return;
    for (auto i = want.rbegin(); i != want.rend(); ++i) {
        if (IsHungAppWindow(*i)) continue;
        constexpr UINT f = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
        // 카카오톡 광고처럼 본창을 따라 '항상 위'가 된 딸린 창도 함께 풀리도록 해제할 때는 SWP_NOOWNERZORDER 제외
        SetWindowPos(*i, HWND_TOPMOST, 0, 0, 0, 0, f), SetWindowPos(*i, HWND_NOTOPMOST, 0, 0, 0, 0, f & ~SWP_NOOWNERZORDER);
    }
}
Fail WinPlatform::restore(const Before& b) {
    if (!alive(b.key)) return Fail::Gone;
    HWND h = handle(b.key), fg = GetForegroundWindow();
    if (IsHungAppWindow(h)) return Fail::Hung;
    RECT r;
    WINDOWPLACEMENT wp;
    memcpy(&r, b.raw.data(), 16);
    memcpy(&wp, b.raw.data() + 4, 44);
    SetLastError(0);
    if (b.state == WinState::Normal || b.state == WinState::Full) {
        if (IsIconic(h) || IsZoomed(h)) ShowWindow(h, SW_SHOWNOACTIVATE);
        for (int i = 0; i < 2; ++i) {  // 배율이 다른 모니터로 옮기면 크기가 바뀔 수 있어 한 번 더 확인
            RECT n{};
            if (fixedSize(h) && GetWindowRect(h, &n)) r.right = r.left + n.right - n.left, r.bottom = r.top + n.bottom - n.top;
            if (!moveRaw(h, r)) return lastFail(h);
            GetWindowRect(h, &n);
            if (EqualRect(&n, &r)) break;
        }
        return Fail::None;
    }
    if (b.state == WinState::Min) wp.showCmd = SW_SHOWMINNOACTIVE;
    else {  // 최대화는 창이 있는 모니터에 적용되므로 먼저 원래 위치로 이동
        wp.showCmd = SW_SHOWNOACTIVATE;
        SetWindowPlacement(h, &wp);
        wp.showCmd = SW_SHOWMAXIMIZED;
    }
    if (!SetWindowPlacement(h, &wp)) return lastFail(h);
    if (GetForegroundWindow() != fg && IsWindow(fg)) SetForegroundWindow(fg);
    return Fail::None;
}

}  // namespace dd

// 별도 프로세스에 시험용 창을 만들고 실제로 옮겨 확인. 사용자의 창은 다루지 않음
#include <dwmapi.h>
#include <objbase.h>

#include "../src/win/platform.h"
#include "check.h"
using namespace dd;

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_GETMINMAXINFO && GetWindowLongPtrW(h, GWLP_USERDATA) == 1) {
        ((MINMAXINFO*)l)->ptMinTrackSize = {700, 500};
        return 0;
    }
    if (m == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(h, m, w, l);
}
static int child(int seconds, bool fixed) {
    WNDCLASSW c{};
    c.lpfnWndProc = proc, c.hInstance = GetModuleHandleW(nullptr), c.lpszClassName = L"dd-test", c.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassW(&c);
    struct { const wchar_t* t; DWORD st; int x, y, w, h; } d[] = {
        {L"dd 같은 제목", WS_OVERLAPPEDWINDOW, 60, 60, 500, 400}, {L"dd 같은 제목", WS_OVERLAPPEDWINDOW, 120, 120, 500, 400},
        {L"dd 최소 크기", WS_OVERLAPPEDWINDOW, 180, 180, 800, 600}, {L"dd 테두리 없음", WS_POPUP, 240, 240, 500, 400}, {L"dd 다른 창", WS_OVERLAPPEDWINDOW, 90, 90, 500, 400}};
    int i = 0;
    for (auto& x : d) {
        HWND h = CreateWindowExW(i == 3 ? WS_EX_APPWINDOW : 0, L"dd-test", x.t, x.st, x.x, x.y, x.w, x.h, nullptr, nullptr, c.hInstance, nullptr);
        SetWindowLongPtrW(h, GWLP_USERDATA, i++ == 2);
        ShowWindow(h, SW_SHOWNOACTIVATE), UpdateWindow(h);
    }
    if (fixed) {
        HWND h = CreateWindowExW(0, L"dd-test", L"dd 고정 크기", WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, 300, 300, 464, 289, nullptr, nullptr, c.hInstance, nullptr);
        ShowWindow(h, SW_SHOWNOACTIVATE), UpdateWindow(h);
    }
    SetTimer(nullptr, 0, seconds * 1000, [](HWND, UINT, UINT_PTR, DWORD) { PostQuitMessage(0); });
    HANDLE e = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\dd-test-ready");
    if (e) SetEvent(e);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0)) TranslateMessage(&m), DispatchMessageW(&m);
    return 0;
}
static bool ordered(HWND a, HWND b) {  // a가 b보다 앞에 있음
    for (HWND h = GetWindow(a, GW_HWNDNEXT); h; h = GetWindow(h, GW_HWNDNEXT)) if (h == b) return true;
    return false;
}
// 시험 중 사용자가 다른 창을 쓸 수 있으므로, 시험용 창이 포커스를 가져갔는지를 확인
static DWORD g_child = 0;
static bool stole() {
    DWORD p = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &p);
    return p == g_child;
}
int wmain(int n, wchar_t** v) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (n > 1) return child(n > 2 ? _wtoi(v[2]) : 40, n == 2);  // 화면 시험은 고정 크기 창 없이 사용
    setvbuf(stdout, nullptr, _IONBF, 0);
    SetConsoleOutputCP(CP_UTF8);
    (void)CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, L"Local\\dd-test-ready");
    std::wstring cmd = L"win_tests child";
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(self, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &si, &pi)) return 2;
    HANDLE job = CreateJobObjectW(nullptr, nullptr);  // 시험이 중단되어도 시험용 창이 남지 않음
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li);
    AssignProcessToJobObject(job, pi.hProcess), ResumeThread(pi.hThread);
    CHECK(WaitForSingleObject(ready, 8000) == WAIT_OBJECT_0);
    g_child = pi.dwProcessId;
    CHECK(!stole());
    {
        WinPlatform os;
        os.only = [&](HWND h) { DWORD p = 0; GetWindowThreadProcessId(h, &p); return p == pi.dwProcessId; };
        Engine e(os);
        e.refresh();
        std::printf("windows %zu\n", e.wins.size());
        CHECK(e.wins.size() == 6 && !e.mons.empty());
        if (e.wins.size() != 6) return report("win");
        for (auto& m : e.mons) std::printf("monitor full %d,%d %dx%d work %dx%d dpi %u%s\n", m.full.x, m.full.y, m.full.w, m.full.h, m.work.w, m.work.h, m.dpi, m.primary ? " primary" : "");
        auto find = [&](const wchar_t* t, int k = 0) { std::vector<WinKey> r; for (auto& w : e.wins) if (w.title == t) r.push_back(w.key); std::sort(r.begin(), r.end()); return r.at(k); };
        WinKey a = find(L"dd 같은 제목", 0), b = find(L"dd 같은 제목", 1), mn = find(L"dd 최소 크기"), pop = find(L"dd 테두리 없음"), other = find(L"dd 다른 창");
        CHECK(e.label(*e.win(a)) != e.label(*e.win(b)));
        const auto mons = e.mons;
        for (auto& m : mons) {  // T09, T10 모니터마다 맞닿은 두 영역
            Layout l;
            applyTemplate(l, m, templatesFor(m)[0]);
            e.resetRun();
            e.assign(l, l.areas[0].id, a), e.assign(l, l.areas[1].id, b);
            Rect o = visibleRect(handle(other)), before = visibleRect(handle(a));
            auto r = e.apply(l, {}, {}, true);
            CHECK(r.placed == 2 && r.notes.empty());
            CHECK(visibleRect(handle(a)) == *e.target(l, l.areas[0]) && visibleRect(handle(b)) == *e.target(l, l.areas[1]));
            CHECK(visibleRect(handle(other)) == o);
            CHECK(ordered(handle(a), handle(b)) && ordered(handle(b), handle(other)));  // T15
            CHECK(!stole());
            CHECK(e.restore().placed == 2 && visibleRect(handle(a)) == before);
        }
        const Monitor m = *e.primary();
        Layout l;
        applyTemplate(l, m, templatesFor(m)[0]);
        e.resetRun();
        // T11 최대화·최소화 창 배치와 복원
        ShowWindow(handle(a), SW_SHOWMAXIMIZED), ShowWindow(handle(b), SW_SHOWMINNOACTIVE);
        Sleep(150);
        e.refresh();
        CHECK(e.win(a)->state == WinState::Max && e.win(b)->state == WinState::Min);
        e.assign(l, l.areas[0].id, a), e.assign(l, l.areas[1].id, b);
        CHECK(e.apply(l, {}, {}, true).placed == 2);
        CHECK(!IsZoomed(handle(a)) && !IsIconic(handle(b)) && visibleRect(handle(a)) == *e.target(l, l.areas[0]) && visibleRect(handle(b)) == *e.target(l, l.areas[1]));
        CHECK(!stole());
        CHECK(e.restore().placed == 2 && IsZoomed(handle(a)) && IsIconic(handle(b)));
        std::printf("복원 후 포커스 유지: %s\n", !stole() ? "예" : "아니요");
        CHECK(!stole());
        ShowWindow(handle(a), SW_SHOWNOACTIVATE), ShowWindow(handle(b), SW_SHOWNOACTIVATE);
        // 최소화 칸의 창. 다시 열면 최소화하기 전 위치
        e.refresh(), e.resetRun();
        {
            Layout t = l;
            ShowWindow(handle(b), SW_SHOWMAXIMIZED), Sleep(150), e.refresh();
            const Rect ra = visibleRect(handle(a));
            e.assign(t, kMinTray, a), e.assign(t, kMinTray, b);
            auto r = e.apply(t, {}, {}, true);
            CHECK(r.minimized == 2 && r.notes.empty() && IsIconic(handle(a)) && IsIconic(handle(b)) && !stole());
            CHECK(e.win(a)->state == WinState::Min && !e.apply(t, {}, {}, true).changed);
            CHECK(e.restore().placed == 2 && visibleRect(handle(a)) == ra && IsZoomed(handle(b)) && !stole());
            e.apply(t, {}, {}, true), ShowWindow(handle(a), SW_SHOWNOACTIVATE);
            CHECK(visibleRect(handle(a)) == ra && !IsIconic(handle(a)));
            e.restore(), ShowWindow(handle(b), SW_SHOWNOACTIVATE), Sleep(150);
        }
        // 최소 크기 제한과 테두리 없는 창
        e.refresh(), e.resetRun();
        l.areas[0].slots.clear(), l.areas[1].slots.clear();
        l.areas[0].r = {0, 0, 400, 300};
        e.assign(l, l.areas[0].id, mn), e.assign(l, l.areas[1].id, pop);
        auto r = e.apply(l, {}, {}, true);
        CHECK(r.placed == 2 && r.skipped == 0 && r.notes.size() == 1 && visibleRect(handle(pop)) == *e.target(l, l.areas[1]));
        // 미리 물은 최소 크기가 실제로 배치된 크기와 같고, 오른쪽 아래 끝에서도 화면을 벗어나지 않음
        const Rect real = visibleRect(handle(mn));
        const SizeLimit lim = os.limits(*e.win(mn));
        CHECK(real.w > 400 && lim.w == real.w && lim.h == real.h);
        l.areas[0].r = {m.work.w - 300, m.work.h - 200, 300, 200};
        e.apply(l, {}, {}, true);
        const Rect edge = visibleRect(handle(mn));
        ShowWindow(handle(mn), SW_SHOWMINNOACTIVE), Sleep(150);
        CHECK(IsIconic(handle(mn)) && os.limits(*e.win(mn)) == lim);  // 최소화해도 같은 크기로 확인
        ShowWindow(handle(mn), SW_SHOWNOACTIVATE), Sleep(150);
        CHECK(edge.r() == m.work.r() && edge.b() == m.work.b() && edge.w == real.w && edge.h == real.h);
        e.grow(l, l.areas[0].id);
        CHECK(*e.target(l, l.areas[0]) == edge);
        l.areas[0].r = {0, 0, 400, 300};
        {  // 크기 고정 창: 영역보다 크거나 작아도 크기는 그대로, 위치만 이동
            const WinKey fx = find(L"dd 고정 크기");
            HWND h = handle(fx);
            const Rect was = visibleRect(h);
            const SizeLimit k = os.limits(*e.win(fx));
            CHECK(k.w == was.w && k.h == was.h && k.maxW == was.w && k.maxH == was.h);
            for (auto& d : mons) {
                Layout q;
                applyTemplate(q, d, templatesFor(d)[0]);
                Area& t = q.areas[0];
                e.assign(q, t.id, fx);
                CHECK(e.least(q, t).w == was.w && e.least(q, t).h == was.h && e.sizeOn(*e.win(fx), m) == (Rect{0, 0, was.w, was.h}));
                for (Rect at : {Rect{40, 60, 200, 150}, Rect{0, 0, 900, 900}, Rect{d.work.w - 200, d.work.h - 150, 200, 150}}) {
                    t.r = at;
                    CHECK(e.apply(q, {}, {}, true).placed == 1);
                    const Rect g = visibleRect(h);
                    if (d.dpi == m.dpi) CHECK(g.w == was.w && g.h == was.h);
                    CHECK(g.x == d.work.x + std::min(at.x, d.work.w - g.w) && g.y == d.work.y + std::min(at.y, d.work.h - g.h));
                }
                for (int i = 0; i < 3; ++i) CHECK(e.restore().placed == 1);
                CHECK(visibleRect(h) == was);
            }
            ShowWindow(h, SW_SHOWMINNOACTIVE), Sleep(150), e.refresh();
            CHECK(IsIconic(h) && os.limits(*e.win(fx)) == k && e.win(fx)->rect == was);
            ShowWindow(h, SW_SHOWNOACTIVATE), Sleep(150), e.refresh();
        }
        // T12 전체 화면
        SetWindowPos(handle(pop), nullptr, m.full.x, m.full.y, m.full.w, m.full.h, SWP_NOZORDER | SWP_NOACTIVATE);
        e.refresh();
        CHECK(e.win(pop)->state == WinState::Full && e.apply(l, {}, {}, true).skipped == 1);
        // T08 창 종료 후 새 창으로 오인하지 않음
        PostMessageW(handle(other), WM_CLOSE, 0, 0), Sleep(200);
        e.refresh();
        CHECK(!e.win(other));
    }
    TerminateProcess(pi.hProcess, 0), CloseHandle(pi.hProcess), CloseHandle(pi.hThread);
    CoUninitialize();
    return report("win");
}

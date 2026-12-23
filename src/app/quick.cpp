// 빠른 배치 창
#include <windows.h>

#include <imm.h>

#include <cmath>

#include "app.h"

namespace dd {
using std::to_wstring;
using std::wstring;

void QuickWnd::open(int id, WinKey active, HWND prev) {
    App& A = *g_app;
#ifdef DD_TEST_HOOKS
    const wchar_t* cls = L"duruduru-test.quick";
#else
    const wchar_t* cls = L"duruduru.quick";
#endif
    if (!h_) {
        if (!create(cls, L"빠른 배치", WS_POPUP, WS_EX_TOOLWINDOW, nullptr, true)) return;
        ImmAssociateContext(h_, nullptr);  // 한글 입력 상태에서도 영역 글자 키를 인식
    }
    if (!visible()) prev_ = prev;
    auto ls = A.book.quickLayouts();
    q_ = {};
    if (ls.empty()) q_.empty = true;
    else {
        Layout* src = ls[0];
        for (auto l : ls) if (l->id == id) src = l;
        q_ = A.engine.quickOpen(*src, active);
    }
    HMONITOR m = MonitorFromWindow(prev_, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(m, &mi);
    const RECT& k = mi.rcWork;
    if (!visible()) SetWindowPos(h_, nullptr, k.left + 20, k.top + 20, 100, 100, SWP_NOZORDER | SWP_NOACTIVATE);
    dpi_ = (float)GetDpiForWindow(h_);
    float s = scale();
    int W = std::min<int>(k.right - k.left - 24, std::lround((q_.empty ? 420 : 1000) * s)), H = std::min<int>(k.bottom - k.top - 24, std::lround((q_.empty ? 230 : 610) * s));
    focus(L"list"), follow_ = true;
#ifdef DD_TEST_HOOKS
    SetWindowPos(h_, HWND_BOTTOM, k.left + (k.right - k.left - W) / 2, k.top + (k.bottom - k.top - H) / 2, W, H, SWP_NOACTIVATE | SWP_SHOWWINDOW);
#else
    SetWindowPos(h_, HWND_TOPMOST, k.left + (k.right - k.left - W) / 2, k.top + (k.bottom - k.top - H) / 2, W, H, SWP_SHOWWINDOW);
    SetForegroundWindow(h_), SetFocus(h_);
#endif
    SetTimer(h_, 5, 1000, nullptr);
    redraw();
}
void QuickWnd::close(bool back) {
    if (!visible()) return;
    KillTimer(h_, 5);
    ghost_.clear(), drop_ = 0;
#ifndef DD_TEST_HOOKS
    if (back && IsWindow(prev_) && IsWindowVisible(prev_) && !IsIconic(prev_) && GetForegroundWindow() == h_) SetForegroundWindow(prev_);
#else
    (void)back;
#endif
    ShowWindow(h_, SW_HIDE);
    freeGraphics();
    if (!g_app->editor || !g_app->editor->visible()) Factories::get().trim();
}
void QuickWnd::commit() {
    App& A = *g_app;
    A.engine.refresh();
    if (q_.empty || !A.engine.quickCount(q_)) return;
    Quick q = q_;
    int id = q.layout.id;
    close(true);
    A.engine.quickCommit(q);
    if (auto l = A.book.layoutOf(id); l && !l->same(q.layout)) {
        if (id == A.draft().id) A.draft().copyFrom(q.layout);
        else A.book.temp[id] = q.layout;
    }
    if (id != A.draft().id && !A.book.dirty()) A.loadPreset(id);
    if (auto l = A.book.layoutOf(id)) { Layout c = *l; A.finishApply(c, {}, {}, false); }
}
LRESULT QuickWnd::onMessage(UINT m, WPARAM w, LPARAM l) {
    if (m == WM_CLOSE) { close(true); return 0; }
    if (m == WM_TIMER && w == 5) { if (!dragging()) g_app->refresh(); return 0; }
    return base(m, w, l);
}
bool QuickWnd::onKey(UINT vk) {
    App& A = *g_app;
    if (vk == VK_ESCAPE) { close(true); return true; }
    if (q_.empty || GetKeyState(VK_CONTROL) < 0 || GetKeyState(VK_MENU) < 0) return false;
    auto ws = A.engine.hereWins();
    if ((vk == VK_UP || vk == VK_DOWN) && !ws.empty()) {
        int n = (int)ws.size(), i = -1;
        for (int k = 0; k < n; ++k) if (ws[k]->key == q_.sel) i = k;
        q_.sel = ws[i < 0 ? 0 : (i + (vk == VK_DOWN ? 1 : -1) + n) % n]->key;
        focus(L"list"), showFocus(false), follow_ = true;
        return true;
    }
    if (vk == VK_RETURN && focused() == L"list") { commit(); return true; }
    if ((vk == VK_OEM_MINUS || vk == VK_SUBTRACT) && q_.sel && !q_.layout.mins.empty()) { A.engine.quickPut(q_, kMinTray, q_.sel); focus(L"list"), showFocus(false), follow_ = true; return true; }
    if (vk >= 'A' && vk <= 'Z' && q_.sel)
        for (auto& a : q_.layout.areas)
            if (a.letter == (wchar_t)vk) { A.engine.quickPut(q_, a.id, q_.sel); focus(L"list"), showFocus(false), follow_ = true; return true; }
    return false;
}
void QuickWnd::build() {
    App& A = *g_app;
    R c = client();
    fill(c, T.panel);
    text(L"빠른 배치", {20, 14, 90, 30}, fTitle, T.ink);
    iconBtn(L"x", {c.w - 40, 15, 28, 28}, "x", L"닫기", [this] { close(true); });
    if (q_.empty) {
        line({0, 58}, {c.w, 58}, T.line);
        text(L"아직 만든 레이아웃이 없습니다.\n창을 놓을 자리를 먼저 만드세요.", {20, 70, c.w - 40, c.h - 70 - 66}, fBody, T.ink3, kCenter | kWrap);
        button(L"make", {c.w - 16 - 142, c.h - 48, 142, 32}, L"레이아웃 만들기", Btn::Primary, [this] { close(false), g_app->showEditor(); });
        frame(c, T.line2);
        return;
    }
    if (!A.engine.win(q_.sel)) { auto n = A.engine.hereWins(); q_.sel = n.empty() ? WinKey{} : n[0]->key; }
    // 레이아웃 선택
    float x = 120, end = c.w - 54;
    auto ls = A.book.quickLayouts();
    pushClip({x - 4, 0, end - x + 4, 58});
    size_t shown = 0;
    for (auto l : ls) {
        float w = std::min(220.f, 8 + 42 + 10 + width(l->name, fBold) + 14);
        if (x + w > end - (shown + 1 < ls.size() ? 40 : 0)) break;
        R b{x, 9, w, 40};
        bool on = l->id == q_.layout.id;
        fill(b, on ? T.panel2 : hot(b) ? T.hover : T.panel, 8), frame(b, on ? T.on : T.line, on ? 2.f : 1.f, 8);
        drawLayout(*this, *l, {b.x + 8, b.y + 6, 42, 27});
        text(l->name, {b.x + 60, b.y, b.w - 70, b.h}, on ? fBold : fBody, T.ink);
        hit(L"l" + to_wstring(l->id), b, [this, id = l->id] { open(id, q_.sel, prev_); });
        x += w + 6, ++shown;
    }
    popClip();
    if (shown < ls.size()) {  // 자리가 부족하면 나머지는 메뉴로 표시
        R b{end - 34, 15, 30, 28};
        iconBtn(L"more", b, "dots", L"다른 레이아웃", [this, b] {
            std::vector<MenuItem> v;
            for (auto l : g_app->book.quickLayouts()) {
                MenuItem m;
                m.text = l->name, m.check = l->id == q_.layout.id, m.run = [this, id = l->id] { open(id, q_.sel, prev_); };
                m.thumb = [id = l->id](Surface& u, R r) { if (auto l = g_app->book.layoutOf(id)) drawLayout(u, *l, r); };
                v.push_back(m);
            }
            menu(b, v);
        });
    }
    line({0, 58}, {c.w, 58}, T.line);
    // 창 목록
    const float bot = c.h - 57, lw = std::min(340.f, c.w * .4f);
    auto ws = A.engine.hereWins();
    HitOpt lo;
    lo.noRing = true;
    hit(L"list", {0, 59, lw, bot - 59}, nullptr, lo);
    if (follow_) {
        follow_ = false;
        for (size_t i = 0; i < ws.size(); ++i) if (ws[i]->key == q_.sel) ensure(L"ql", i * 54.f, 54);
    }
    R box{0, 59, lw, bot - 59};
    float y0 = box.y + 8 - scroll(L"ql", box), y = y0;
    for (auto w : ws) {
        R r{8, y, lw - 16, 53};
        y += 54;
        bool on = w->key == q_.sel;
        if (on) fill(r, T.brand, 7);
        else if (hot(r)) fill(r, T.hover, 7);
        drawWinIcon(*this, *w, {r.x + 10, r.y + 16, 20, 20});
        auto [a, s] = A.engine.quickLink(q_, w->key);
        float e = r.r() - 8;
        HitOpt o;
        o.focus = false, o.tip = A.engine.label(*w) + L"\n" + (w->path.empty() ? A.engine.where(*w) : w->path);
        o.down = [this, k = w->key](Pt p0) {
            q_.sel = k, focus(L"list");
            startDrag(
                [this, k, p0](Pt p, bool) {
                    if (ghost_.empty() && std::hypot(p.x - p0.x, p.y - p0.y) < 5) return;
                    if (auto w = g_app->engine.win(k)) ghost_ = g_app->engine.label(*w);
                    drop_ = 0;
                    for (auto& [id, r] : drops_) if (r.has(p)) drop_ = id;
                },
                [this, k](Pt, bool cancel) {
                    int to = drop_;
                    bool moved = !ghost_.empty();
                    ghost_.clear(), drop_ = 0;
                    auto [cur, s] = g_app->engine.quickLink(q_, k);
                    if (moved && !cancel && to && to != (cur ? cur->id : s ? kMinTray : 0)) g_app->engine.quickPut(q_, to, k);
                });
        };
        hit(L"w" + to_wstring(w->key.hwnd), r, nullptr, o);
        if (s) {
            e -= 28;
            iconBtn(L"o" + to_wstring(w->key.hwnd), {e, r.y + 12, 28, 28}, "x", L"빼기", [this, k = w->key] { g_app->engine.quickTake(q_, k), q_.sel = k; }, true, on ? T.white : Color{0, 0});
            e -= 26;
            a ? tag(a->letter, {e, r.y + 15, 22, 22}) : drawMinTag(*this, {e, r.y + 15, 22, 22});
            e -= 9;
        } else e -= 4;
        e -= 46, drawLocator(*this, *w, {e, r.y + 12, 46, 28}, on);
        text(A.engine.label(*w), {r.x + 40, r.y + 7, e - r.x - 50, 20}, fBold, on ? T.white : T.ink);
        text(w->path.empty() ? A.engine.where(*w) : w->path, {r.x + 40, r.y + 27, e - r.x - 50, 18}, fSmall, on ? T.onBrand2 : T.ink3);
    }
    if (ws.empty()) text(L"열려 있는 창이 없습니다.", {10, y + 20, lw - 20, 30}, fBody, T.ink3, kCenter);
    endScroll(y - y0 + 16);
    // 배치 그림
    auto& l = q_.layout;
    R m{lw, 59, c.w - lw, bot - 59};
    fill(m, T.brand);
    const bool mins = !l.mins.empty();
    float cb = l.areas.size() > 1 || mins ? 42.f : 0;
    MapView v;
    for (auto& a : l.areas)
        if (std::find(v.ids.begin(), v.ids.end(), a.mon) == v.ids.end()) v.ids.push_back(a.mon);
    if (v.ids.empty()) for (auto& i : A.engine.mons) v.ids.push_back(i.id);  // 최소화할 창만 있는 레이아웃
    Rect b = v.load(l);
    float mh = m.h - cb;
    v.s = std::max(.01f, std::min((m.w - 60) / b.w, (mh - 76) / b.h));
    v.ox = b.x - (m.x + (m.w - b.w * v.s) / 2) / v.s, v.oy = b.y - (m.y + (mh - b.h * v.s) / 2 + 10) / v.s;
    pushClip(m);
    for (auto& i : v.ids) drawMonitor(*this, v, v.mons[i], A.engine.on(i), false);
    drops_.clear();
    for (auto a = l.areas.rbegin(); a != l.areas.rend(); ++a) {
        std::vector<const Window*> in;
        for (auto& s : a->slots)
            if (auto i = q_.links.find(s.id); i != q_.links.end()) if (auto w = A.engine.win(i->second)) in.push_back(w);
        Rect w = v.work(a->mon);
        R r = v.at({w.x + a->r.x, w.y + a->r.y, a->r.w, a->r.h});
        TileOpt t;
        t.need = in.empty() && std::find(q_.need.begin(), q_.need.end(), a->id) != q_.need.end();
        t.empty = t.need ? L"창을 고르세요" : L"비어 있음", t.gone = !A.engine.on(a->mon), t.drop = drop_ == a->id, t.hover = hot(r);
        if (A.engine.tooSmall(l, *a, in)) t.min = A.engine.needed(l, *a, in);
        drawTile(*this, *a, in, r, t);
        drops_.push_back({a->id, r});
        HitOpt o;
        o.focus = false;
        hit(L"m" + to_wstring(a->id), r, [this, id = a->id] { if (q_.sel) g_app->engine.quickPut(q_, id, q_.sel), follow_ = true; }, o);
    }
    if (cb) {
        const wchar_t* put = mins ? L"넣을 곳" : L"넣을 영역";
        float n = (float)l.areas.size() + mins, tw = width(put, fSmall) + 6 + n * 28, tx = m.x + std::max(8.f, (m.w - tw) / 2), ty = m.b() - 36;
        text(put, {tx, ty, 60, 22}, fSmall, T.onBrand2), tx += width(put, fSmall) + 6;
        for (auto& a : l.areas) {
            R t{tx, ty, 22, 22};
            fill({t.x - 1, t.y - 1, 24, 24}, T.white.alpha(hot(t) ? .9f : .35f), 6), tag(a.letter, t);
            hit(L"c" + to_wstring(a.id), t, [this, id = a.id] { if (q_.sel) g_app->engine.quickPut(q_, id, q_.sel), follow_ = true; });
            tx += 28;
        }
        if (mins) {  // 적용할 때 최소화
            R t{tx, ty, 22, 22};
            const bool ask = std::find(q_.need.begin(), q_.need.end(), kMinTray) != q_.need.end() && std::none_of(l.mins.begin(), l.mins.end(), [&](auto& s) { return q_.links.contains(s.id); });
            fill({t.x - 1, t.y - 1, 24, 24}, T.white.alpha(hot(t) || ask || drop_ == kMinTray ? .9f : .35f), 6), drawMinTag(*this, t);
            drops_.push_back({kMinTray, {t.x - 6, t.y - 6, 34, 34}});
            hit(L"cmin", t, [this] { if (q_.sel) g_app->engine.quickPut(q_, kMinTray, q_.sel), follow_ = true; }, {L"적용할 때 최소화 (-)"});
        }
    }
    popClip();
    // 아래쪽 안내와 버튼
    line({0, bot}, {c.w, bot}, T.line);
    float fx = 20, fy = bot + 17;
    auto help = [&](std::vector<wstring> ks, const wchar_t* t) {
        for (auto& k : ks) fx += kbd(k, fx, fy) + 6;
        float w = width(t, fSmall);
        text(t, {fx, fy, w, 21}, fSmall, T.ink2), fx += w + 16;
    };
    help({L"↑", L"↓"}, L"창 고르기");
    std::vector<wstring> ks;
    for (size_t i = 0; i < std::min<size_t>(3, l.areas.size()); ++i) ks.push_back(wstring(1, l.areas[i].letter));
    if (!ks.empty()) help(ks, L"영역에 넣기");
    if (mins) help({L"-"}, L"최소화");
    help({L"Enter"}, L"배치");
    int n = A.engine.quickCount(q_);
    wstring lab = n ? L"창 " + to_wstring(n) + L"개 배치" : L"배치";
    float bw = width(lab, fBold) + 38;
    button(L"ok", {c.w - 16 - bw, bot + 13, bw, 32}, lab, Btn::Primary, [this] { commit(); }, n > 0);
    button(L"cancel", {c.w - 24 - bw - 56, bot + 13, 56, 32}, L"취소", Btn::Normal, [this] { close(true); });
    if (!ghost_.empty()) {
        float w = std::min(260.f, width(ghost_, fBold) + 26);
        R g{std::min(mouse().x + 12, c.w - w - 4), std::min(mouse().y + 10, c.h - 38), w, 33};
        fill(g, T.ink, 7), text(ghost_, {g.x + 13, g.y, g.w - 24, g.h}, fBold, T.panel);
    }
    frame(c, T.line2);
}
}  // namespace dd

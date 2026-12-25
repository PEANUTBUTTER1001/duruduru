// 편집 창
#include <windows.h>

#include <dwmapi.h>
#include <windowsx.h>

#include <cmath>
#include <cwctype>

#include "app.h"
#include "../core/json.h"
#include "version.h"

namespace dd {
using std::to_wstring;
using std::wstring;

static std::optional<double> number(const wstring& s0) {
    wstring s = s0;
    std::erase_if(s, [](wchar_t c) { return std::iswspace(c) || c == L','; });
    if (s.empty()) return {};
    wchar_t* e = nullptr;
    double v = std::wcstod(s.c_str(), &e);
    if (*e || !std::isfinite(v) || std::fabs(v) > 1e7) return {};
    return v;
}
static wstring size(int w, int h) { return to_wstring(w) + L" × " + to_wstring(h); }
static wstring ch(wchar_t c) { return wstring(1, c); }
static wstring keyHint() { return L"반응이 없으면 다른 프로그램이 쓰는 키일 수 있습니다. 다른 키를 눌러 보세요."; }

// ---- 창 ----
static void setEditorIcons(HWND window, UINT dpi) {
    // 작업 표시줄과 창 전환기가 창에서 직접 조회할 수 있도록 두 크기 모두 지정한다.
    auto set = [window, dpi](WPARAM type, int metric) {
        int size = GetSystemMetricsForDpi(metric, dpi);
        auto icon = LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, size, size, LR_SHARED);
        if (icon) SendMessageW(window, WM_SETICON, type, reinterpret_cast<LPARAM>(icon));
    };
    set(ICON_BIG, SM_CXICON);
    set(ICON_SMALL, SM_CXSMICON);
}

bool Editor::open() {
#ifdef DD_TEST_HOOKS
    const wchar_t* cls = L"duruduru-test.editor";
#else
    const wchar_t* cls = L"duruduru.editor";
#endif
    if (!create(cls, L"duruduru", WS_OVERLAPPEDWINDOW, 0, nullptr, false)) return false;
    setEditorIcons(h_, GetDpiForWindow(h_));
    RECT k{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &k, 0);
    float s = scale();
    int W = std::min<int>(k.right - k.left - 20, std::lround(1280 * s)), H = std::min<int>(k.bottom - k.top - 20, std::lround(780 * s));
    SetWindowPos(h_, nullptr, k.left + (k.right - k.left - W) / 2, k.top + (k.bottom - k.top - H) / 2, W, H, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    return true;
}
void Editor::show() {
#ifdef DD_TEST_HOOKS
    SetWindowPos(h_, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
#else
    ShowWindow(h_, IsIconic(h_) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(h_);
#endif
    redraw();
}
void Editor::frontAfterApply() {
#ifndef DD_TEST_HOOKS
    if (visible() && !IsIconic(h_)) SetWindowPos(h_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE), SetForegroundWindow(h_);
#endif
}
LRESULT Editor::onMessage(UINT m, WPARAM w, LPARAM l) {
    auto pad = [&] { UINT d = (UINT)dpi_; return GetSystemMetricsForDpi(SM_CYSIZEFRAME, d) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, d); };
    switch (m) {
        case WM_DPICHANGED:
            setEditorIcons(h_, HIWORD(w));
            break;
        case WM_NCCALCSIZE:
            if (w) {  // 위쪽 제목 표시줄만 직접 그리고 나머지 테두리와 그림자는 Windows 기본값 사용
                auto p = (NCCALCSIZE_PARAMS*)l;
                LONG top = p->rgrc[0].top;
                DefWindowProcW(h_, m, w, l);
                p->rgrc[0].top = IsZoomed(h_) ? top + pad() : top;
                return 0;
            }
            break;
        case WM_NCHITTEST: {
            LRESULT r = DefWindowProcW(h_, m, w, l);
            if (r != HTCLIENT) return r;
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(h_, &p);
            if (!IsZoomed(h_) && p.y < pad() * 2 / 3) return HTTOP;
            return caption_.has({p.x / scale(), p.y / scale()}) ? HTCAPTION : HTCLIENT;
        }
        case WM_GETMINMAXINFO: {
            auto i = (MINMAXINFO*)l;
            i->ptMinTrackSize = {std::lround(940 * scale()), std::lround(560 * scale())};
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(w) == WA_INACTIVE) g_app->stopCapture();
            break;
        case WM_CLOSE: closeEdit(true), g_app->closeEditor(); return 0;
        case WM_LBUTTONDOWN:
            if (!g_app->capId.empty()) g_app->stopCapture();
            break;
        case WM_LBUTTONDBLCLK:  // 두 번 눌러 연 대화 상자가 곧바로 닫히지 않게 함
            if (g_app->dlg.type != Dialog::None && idAt({GET_X_LPARAM(l) / scale(), GET_Y_LPARAM(l) / scale()}) == L"d:dim") return 0;
            break;
        case WM_RBUTTONUP: {
            if (!g_app->capId.empty()) g_app->stopCapture();
            Pt p{GET_X_LPARAM(l) / scale(), GET_Y_LPARAM(l) / scale()};
            if (g_app->dlg.type != Dialog::None || g_app->draw || dragging()) return 0;
            closeEdit(true);
            const wstring h = idAt(p);  // 그림 위에 겹친 안내나 버튼은 제외
            int id = h == L"canvas" || h.rfind(L"ar", 0) == 0 || (h[0] == L'h' && h.size() < 4) ? areaAt(p) : 0;
            if (!id) {  // 모니터 이름이나 빈 자리
                wstring mon = h.rfind(L"mon:", 0) == 0 ? h.substr(4) : L"";
                if (h == L"canvas")
                    for (auto& i : cv_.ids)
                        if (cv_.at(cv_.mons[i].full).has(p)) mon = i;
                if (mon.empty()) return 0;
                std::vector<MenuItem> v{{L"모니터 이름 바꾸기", "pen", [mon] { g_app->askMonName(mon); }}};
                if (g_app->engine.nicks.contains(mon)) v.push_back({L"원래 이름으로 되돌리기", "undo", [mon] { g_app->renameMon(mon, L""); }});
                menu({p.x, p.y, 0, 0}, v);
                return 0;
            }
            if (g_app->sel != id) g_app->sel = id, g_app->cond = 0, g_app->fieldMsg.clear();
            focus(L"canvas"), redraw();
            areaMenu(id, {p.x, p.y, 0, 0});
            return 0;
        }
        case WM_SIZE:
            if (w == SIZE_MINIMIZED) freeGraphics();
            break;
    }
    return base(m, w, l);
}
bool Editor::onKey(UINT vk) {
    App& A = *g_app;
    if (!A.capId.empty()) { if (vk == VK_ESCAPE) A.stopCapture(); return true; }
    if (A.dlg.type != Dialog::None) {
        if (vk == VK_ESCAPE) { A.dlg = {}; return true; }
        return false;
    }
    if (vk == VK_F1) { A.openHelp(); return true; }
    if (vk == VK_ESCAPE && A.draw) { A.draw = false; return true; }
    bool ctrl = GetKeyState(VK_CONTROL) < 0;
    if (ctrl && vk == 'S') { if (A.book.dirty()) A.save(); return true; }
    if (focused() == L"canvas") {
        Area* a = A.area(A.sel);
        if (!a) return false;
        int st = GetKeyState(VK_SHIFT) < 0 ? 10 : 1;
        switch (vk) {
            case VK_LEFT: a->r.x -= st; break;
            case VK_RIGHT: a->r.x += st; break;
            case VK_UP: a->r.y -= st; break;
            case VK_DOWN: a->r.y += st; break;
            case VK_DELETE: A.deleteArea(a->id); return true;
            default: return false;
        }
        fitArea(a->r, A.workOf(a->mon));
        return true;
    }
    return false;
}

// ---- 전체 구성 ----
static constexpr float kListMin = 230, kAreaMin = 296, kPlanMin = 340;  // 940px 창에서도 세 칸이 모두 들어가는 크기

void Editor::divider(const wchar_t* id, float x, bool left, float listW, float areaW) {
    const float h = client().h - 52;
    const R grab{left ? x - 2 : x - 6, 52, 8, h};  // 목록의 스크롤 막대를 가리지 않게 배치 계획 쪽으로 치우침
    if (sizing_ == id || (!dragging() && hot(grab))) fill({x - 1, 52, 2, h}, T.cta);
    HitOpt o;
    o.cursor = IDC_SIZEWE, o.focus = false;
    o.down = [=, this](Pt p) {
        sizing_ = id;
        startDrag(
            [=, this](Pt q, bool) {
                const float d = q.x - p.x, room = client().w - kPlanMin;
                float l = listW, a = areaW;
                if (left) l = std::clamp(l + d, kListMin, std::max(kListMin, room - a));
                else a = std::clamp(a - d, kAreaMin, std::max(kAreaMin, room - l));
                g_app->set.listW = (int)std::lround(l), g_app->set.areaW = (int)std::lround(a);
            },
            [this, l = g_app->set.listW, a = g_app->set.areaW](Pt, bool cancel) {
                sizing_.clear();
                auto& s = g_app->set;
                if (cancel) s.listW = l, s.areaW = a;
                else if (s.listW != l || s.areaW != a) g_app->persist();
            });
    };
    hit(id, grab, nullptr, o);
}
void Editor::build() {
    App& A = *g_app;
    R c = client();
    modal = A.dlg.type != Dialog::None;
    fill(c, T.panel);
    drops_.clear();
    topBar({0, 0, c.w, 52});
    float bh = c.h - 52;
    // 창이 좁으면 저장한 너비는 그대로 두고 화면에서만 줄여 배치 계획의 최소 너비 확보
    float lw = std::max(kListMin, (float)A.set.listW), aw = std::max(kAreaMin, (float)A.set.areaW);
    if (float over = lw + aw + kPlanMin - c.w; over > 0) {
        float a = lw - kListMin, b = aw - kAreaMin, k = std::min(1.f, over / std::max(1.f, a + b));
        lw = std::round(lw - a * k), aw = std::round(aw - b * k);
    }
    windowList({0, 52, lw, bh});
    areaPanel({c.w - aw, 52, aw, bh});
    plan({lw, 52, c.w - lw - aw, bh});
    divider(L"zl", lw, true, lw, aw);
    divider(L"zr", c.w - aw, false, lw, aw);
    if (!ghost_.empty()) {
        float w = std::min(260.f, width(ghost_, fBold) + 26);
        R g{std::min(mouse().x + 12, c.w - w - 4), std::min(mouse().y + 10, c.h - 38), w, 33};
        fill(g, T.ink, 7), text(ghost_, {g.x + 13, g.y, g.w - 24, g.h}, fBold, T.panel);
    }
    if (modal) modal = false, dialog(c);
    if (!isWin11() && !IsZoomed(h_)) fill({0, 0, c.w, 1}, T.dark ? T.line2 : Color{0x8a9592});
}
void Editor::topBar(R r) {
    App& A = *g_app;
    line({0, r.b() - .5f}, {r.w, r.b() - .5f}, T.line);
    logo(16, 15, 22);
    const wstring& name = A.draft().name;
    const float iw = A.draft().icon.empty() ? 58.f : 44.f;
    const R ib{46, 8, iw, 36}, lb{ib.r(), 8, std::min(330 - iw, 5 + width(name, {15, 600}) + 10 + 16 + 9), 36};
    if (hot(ib)) fill(ib, T.hover, 7);
    if (hot(lb)) fill(lb, T.hover, 7);
    drawLayout(*this, A.draft(), {ib.x + 6, 11, iw - 12, 30});
    hit(L"licon", ib, [] { g_app->askIcon(); }, {L"눌러서 아이콘 바꾸기"});
    text(name, {lb.x + 5, 8, lb.w - 40, 36}, {15, 600}, T.ink);
    glyph("dn", lb.r() - 25, 18, 16, T.ink);
    hit(L"layouts", lb, [this, lb] {
        App& A = *g_app;
        auto v = A.layoutMenu(false);
        if (!A.book.current()) {
            MenuItem m;
            m.text = A.draft().name, m.check = true, m.run = [] {}, m.thumb = [](Surface& u, R r) { drawLayout(u, g_app->draft(), r); };
            v.push_back(m);
        }
        auto named = [](const wchar_t* title, wstring value, std::function<void(const wstring&)> ok) {
            Dialog d;
            d.type = Dialog::Name, d.title = title, d.value = value, d.ok = ok;
            g_app->dlg = d;
            g_app->editor->focus(L"d:name"), g_app->redraw();
        };
        v.push_back(menuLine());
        v.push_back({L"새로 만들기", "plus", [] { g_app->newLayout(); }});
        v.push_back({L"이름 바꾸기", "pen", [=] { named(L"레이아웃 이름 바꾸기", g_app->draft().name, [](const wstring& s) { g_app->book.rename(s); if (g_app->book.current()) g_app->persist(); g_app->updateKeys(false); }); }});
        v.push_back({L"아이콘 바꾸기", "face", [] { g_app->askIcon(); }});
        v.push_back({L"다른 이름으로 저장", "copy", [=] {
            named(L"다른 이름으로 저장", g_app->draft().name + L" 사본", [](const wstring& s) {
                App& A = *g_app;
                Layout keep = A.draft();
                A.book.saveAs(s, A.engine);
                if (!A.persist()) { int bad = A.draft().id; A.book.draft = keep; std::erase_if(A.book.presets, [&](auto& p) { return p.id == bad; }); return; }
                A.loadPreset(A.draft().id), A.say(L"‘" + s + L"’ 레이아웃을 저장했습니다.");
            });
        }});
        MenuItem del{L"삭제", "del", [] {
            Dialog d;
            d.type = Dialog::Confirm, d.title = L"‘" + g_app->draft().name + L"’ 레이아웃을 삭제할까요?", d.body = L"삭제한 레이아웃은 되돌릴 수 없습니다. 열려 있는 창은 그대로 있습니다.";
            d.btns = {{L"취소", Btn::Normal, [] {}}, {L"삭제", Btn::Danger, [] {
                App& A = *g_app;
                Book old = A.book;
                A.book.removeCurrent();
                if (!A.persist()) { A.book = old; return; }
                if (A.book.current()) A.loadPreset(A.draft().id);
                else A.sel = 0, A.view = L"all", A.notes.clear();
                A.updateKeys(false);
            }}};
            g_app->dlg = d, g_app->redraw();
        }};
        del.danger = true, del.off = !A.book.current();
        v.push_back(del);
        menu(lb, v);
    });
    const float x = lb.r() + 8;
    if (A.book.dirty()) button(L"save", {x, 10, 54, 32}, L"저장", Btn::Normal, [] { g_app->save(); }, true, nullptr, L"Ctrl+S");
    else if (A.book.current()) glyph("ck", x, 19, 14, T.ink3), text(L"저장됨", {x + 20, 10, 60, 32}, fSmall, T.ink3);
    float cx = x + 84;

    float e = r.w;
    auto cap = [&](const wchar_t* id, const char* g, const wchar_t* tip, Fn f, bool x2 = false) {
        e -= 46;
        R b{e, 0, 46, 51};
        bool h = hot(b);
        if (h) fill(b, x2 ? Color{0xc42b1c} : T.hover);
        glyph(g, b.x + 15, 18, 16, h && x2 ? T.white : T.ink2);
        HitOpt o;
        o.tip = tip, o.focus = false;
        hit(id, b, f, o);
    };
    cap(L"w:x", "x", L"닫기", [] { g_app->closeEditor(); }, true);
    cap(L"w:max", IsZoomed(h_) ? "rest" : "max", IsZoomed(h_) ? L"이전 크기로" : L"최대화", [this] { ShowWindow(h_, IsZoomed(h_) ? SW_RESTORE : SW_MAXIMIZE); });
    cap(L"w:min", "min", L"최소화", [this] { ShowWindow(h_, SW_MINIMIZE); });
    e -= 6 + 32;
    button(L"settings", {e, 10, 32, 32}, L"", Btn::Flat, [] { g_app->openSettings(); }, true, "gear", L"설정");
    const bool wide = e - 8 - 88 - cx > 60;  // 창을 끌어 옮길 자리를 남기고, 좁으면 그림만 표시
    e -= 8 + (wide ? 88 : 32);
    button(L"help", {e, 10, wide ? 88.f : 32.f, 32}, wide ? L"도움말" : L"", Btn::Flat, [] { g_app->openHelp(); }, true, "help", wide ? L"F1" : L"도움말 (F1)");
    caption_ = {cx, 0, std::max(0.f, e - cx), 52};
}

// ---- 열린 창 ----
void Editor::windowList(R r) {
    App& A = *g_app;
    auto all = A.engine.hereWins();
    wstring q = A.query;
    while (!q.empty() && std::iswspace(q.back())) q.pop_back();
    std::vector<const Window*> v;
    for (auto w : all)
        if (containsNoCase(w->title + L"\n" + w->program + L"\n" + w->path + L"\n" + w->exe, q) && (!A.freeOnly || !A.engine.linkOf(A.draft(), w->key).second)) v.push_back(w);
    text(L"열린 창", {16, r.y + 14, 120, 20}, fHead, T.ink);
    text(to_wstring(v.size()) + L"개", {r.r() - 74, r.y + 14, 60, 20}, fSmall, T.ink3, kRight);
    Field f;
    f.hint = L"창 찾기", f.glyph = "search", f.change = [](const wstring& s) { g_app->query = s; };
    field(L"find", {12, r.y + 42, r.w - 24, 32}, A.query, f);
    seg(L"free", {12, r.y + 82, r.w - 24, 30}, {L"전체", L"배치 안 한 창"}, A.freeOnly, [](int i) { g_app->freeOnly = i; });

    R box{0, r.y + 122, r.w, r.h - 122};
    float y0 = box.y - scroll(L"wins", box), y = y0;
    std::vector<wstring> exes;
    for (auto w : v)
        if (std::find(exes.begin(), exes.end(), w->exe) == exes.end()) exes.push_back(w->exe);
    for (auto& x : exes) {
        bool head = true;
        for (auto w : v) {
            if (w->exe != x) continue;
            if (head) drawWinIcon(*this, *w, {16, y + 9, 16, 16}), text(w->program, {40, y + 7, r.w - 60, 20}, fSmall, T.ink3), y += 31, head = false;
            const float mid = y + 20;
            R row{8, y, r.w - 16, 40};
            y += 40;
            if (row.y > box.b() || row.b() < box.y) continue;
            if (hot(row)) fill(row, T.hover, 7);
            wstring name = A.engine.label(*w);
            auto [a, s] = A.engine.linkOf(A.draft(), w->key);
            float right = row.r() - 8, pw = s ? 22.f : 44.f;
            R put{right - 44, mid - 13, pw, 26};
            R lo{right - 44 - 9 - 46, mid - 14, 46, 28};
            const float tw = lo.x - row.x - 17;
            wstring show = name;
            if (!w->path.empty()) {  // 폴더 이름이 잘리지 않게 끝에서 두 단계, 좁으면 한 단계
                show = A.engine.folder(*w, 2);
                if (width(show, fBold) > tw) show = A.engine.folder(*w, 1);
            }
            text(show, {row.x + 8, mid - 10, tw, 20}, fBold, T.ink);
            drawLocator(*this, *w, lo);
            wstring id = to_wstring(w->key.hwnd);
            HitOpt o;
            o.tip = w->path.empty() ? name : name + L"\n" + w->path, o.focus = false;
            o.down = [this, k = w->key](Pt p) { dragWindow(k, p); };
            hit(L"w" + id, row, nullptr, o);
            Fn choose = [this, k = w->key, put] {
                App& A = *g_app;
                std::vector<MenuItem> m;
                if (!A.draft().areas.empty()) m.push_back(menuHead(L"넣을 영역"));
                auto [cur, slot] = A.engine.linkOf(A.draft(), k);
                for (auto& a : A.draft().areas) {
                    MenuItem i;
                    i.text = A.engine.monInfo(A.draft(), a.mon).name + L", " + size(a.r.w, a.r.h), i.check = cur == &a;
                    i.thumb = [c = a.letter](Surface& u, R r) { u.tag(c, {r.x + 12, r.y + 4, 22, 22}); };
                    i.run = [id = a.id, k] { g_app->assign(id, k); };
                    m.push_back(i);
                }
                if (!m.empty()) m.push_back(menuLine());
                m.push_back({L"적용할 때 최소화", "min", [k] { g_app->assign(kMinTray, k); }, slot && !cur});
                menu(put, m);
            };
            if (s) {
                R t{put.x, mid - 11, 22, 22};
                a ? tag(a->letter, t) : drawMinTag(*this, t);
                hit(L"p" + id, t, choose, {a ? L"다른 영역으로 옮기기" : L"적용할 때 최소화. 눌러서 옮기기"});
                const int at = a ? a->id : kMinTray;
                iconBtn(L"wx" + id, {right - 20, mid - 12, 24, 24}, "x", A.placeName(at) + L"에서 빼기", [at, sid = s->id] { g_app->removeSlot(at, sid); });
            } else button(L"p" + id, put, L"넣기", Btn::Mini, choose, true, nullptr, L"영역에 넣기");
        }
    }
    if (v.empty()) text(all.empty() ? L"열려 있는 창이 없습니다." : L"조건에 맞는 창이 없습니다.", {16, y + 20, r.w - 32, 40}, fBody, T.ink3, kCenter | kWrap);
    endScroll(y - y0 + 10);
}
void Editor::dragWindow(WinKey k, Pt p0) {
    startDrag(
        [this, k, p0](Pt p, bool free) {
            if (ghost_.empty() && std::hypot(p.x - p0.x, p.y - p0.y) < 5) return;
            if (ghost_.empty()) { auto w = g_app->engine.win(k); ghost_ = w ? g_app->engine.label(*w) : L"창"; }
            drop_ = 0;
            for (auto& [id, r] : drops_)
                if (r.has(p)) drop_ = id;
            gx_.clear(), gy_.clear(), drawing_.reset();
            if (!drop_ && canvas_.has(p)) drawing_ = dropSpot(k, p, free);
        },
        [this, k](Pt p, bool cancel) {
            int to = drop_;
            bool moved = !ghost_.empty();
            auto spot = drawing_;
            ghost_.clear(), drop_ = 0, drawing_.reset(), gx_.clear(), gy_.clear();
            if (!moved || cancel) return;
            if (to) dropWindow(k, to, p);
            else if (spot) g_app->addWindow(spot->first, spot->second, k);
        });
}
std::optional<std::pair<wstring, Rect>> Editor::dropSpot(WinKey k, Pt p, bool free) {
    App& A = *g_app;
    const Window* w = A.engine.win(k);
    const Monitor* m = nullptr;
    const Pt v = cv_.from(p);
    float best = 0;
    for (auto& id : cv_.ids) {  // 모니터 사이의 빈 곳에서는 가장 가까운 모니터
        const Monitor* n = A.engine.mon(id);
        if (!n) continue;
        const Rect& f = n->full;
        const float d = std::hypot(std::max({(float)f.x - v.x, 0.f, v.x - f.r()}), std::max({(float)f.y - v.y, 0.f, v.y - f.b()}));
        if (!m || d < best) m = n, best = d;
    }
    if (!w || !m) return {};
    Rect r = A.engine.sizeOn(*w, *m);
    r.x = (int)std::lround(v.x - r.w / 2.f) - m->work.x, r.y = (int)std::lround(v.y - r.h / 2.f) - m->work.y;
    fitArea(r, m->work);
    snapMove(r, m->id, 0, free);
    return std::pair{m->id, r};
}
void Editor::dropWindow(WinKey k, int id, Pt p) {
    App& A = *g_app;
    if (id == kMinTray) return A.assign(id, k);
    Area* a = A.area(id);
    if (!a) return;
    std::vector<MenuItem> v{{L"영역 " + ch(a->letter) + L"에 추가", nullptr, [id, k] { g_app->assign(id, k); }}, menuLine()};
    for (auto& s : a->slots)
        if (auto w = A.engine.linked(s.id); w && w->key != k)
            v.push_back({L"‘" + A.engine.label(*w) + L"’ 창과 교체", nullptr, [id, k, sid = s.id] { g_app->assign(id, k, sid); }});
    if (v.size() == 2) return A.assign(id, k);
    menu({p.x, p.y, 1, 1}, v);
}

// ---- 배치 계획 ----
void Editor::plan(R r) {
    App& A = *g_app;
    fill(r, T.brand);
    pushClip(r);
    bool tiny = r.w < 460;
    float x = r.x + 16, y = r.y + 10;
    if (!tiny) text(L"배치 계획", {x, y, 66, 30}, fHead, T.onBrand), x += 74;
    auto vs = A.viewable();
    std::vector<wstring> names{L"전체"};
    int cur = 0;
    float sw = 4;
    for (auto& id : vs) {
        if (A.view == id) cur = (int)names.size();
        names.push_back(A.engine.monInfo(A.draft(), id).name);
    }
    for (auto& n : names) sw = std::max(sw, width(n, {12.5f, 600}) + 20);
    bool narrow = x + sw * names.size() + 404 > r.r();  // 자리가 부족하면 도구를 그림만 표시
    float e = r.r() - 14, tools = narrow ? 3 * 32 + (r.w < 560 ? 32 : 76) + 12.f : 92 + 76 + 104 + 76 + 24.f, room = e - tools - 12 - x;
    seg(L"view", {x, y, std::max(60.f, std::min(room, sw * names.size() + 4)), 30}, names, cur, [vs](int i) { g_app->view = i ? vs[i - 1] : L"all"; }, true);
    auto tool = [&](const wchar_t* id, const char* g, const wchar_t* t, float w, bool on, Fn f, bool can = true, const wchar_t* tip = nullptr) {
        const bool icon = narrow && (r.w < 560 || wcscmp(id, L"reset"));  // 초기화는 자리가 있으면 글자도 표시
        if (icon) w = 32;
        e -= w;
        button(id, {e, y, w, 30}, icon ? L"" : t, on ? Btn::OnBrandActive : Btn::OnBrand, f, can, g, tip ? tip : narrow ? t : L"");
        e -= narrow ? 4 : 8;
    };
    tool(L"reset", "undoall", L"초기화", 76, false, [] { g_app->resetWindows(); }, A.hasWindows(), L"넣은 프로그램을 모두 비우기");
    tool(L"addnum", "num", L"수치로 추가", 104, false, [this] {
        App& A = *g_app;
        const Monitor* m = A.engine.mon(A.view);
        if (!m) m = A.engine.primary();
        if (!m) return;
        Dialog d;
        d.type = Dialog::AddNum, d.title = L"수치로 영역 추가", d.mon = m->id;
        d.num = {L"0", L"0", to_wstring(std::min(1280, m->work.w)), to_wstring(std::min(720, m->work.h))};
        A.dlg = d, focus(L"d:n0");
    });
    tool(L"draw", "draw", L"그리기", 76, A.draw, [] { g_app->draw = !g_app->draw; });
    R tb{narrow ? e - 32 : e - 92, y, narrow ? 32.f : 92.f, 30};
    tool(L"tpls", "tpl", L"기본 배치", 92, false, [this, tb, vs] {
        App& A = *g_app;
        std::vector<MenuItem> v;
        for (auto& id : vs) {
            auto m = A.engine.mon(id);
            if (!m || (A.view != L"all" && A.view != id)) continue;
            v.push_back(menuHead(m->name));
            auto& ts = templatesFor(*m);
            for (int i = 0; i < (int)ts.size(); ++i) {
                MenuItem it;
                it.text = ts[i].name, it.run = [id, i] { g_app->useTemplate(id, i); };
                it.thumb = [cells = ts[i].cells, k = (float)m->full.w / m->full.h](Surface& u, R r) {
                    float h = 26, w = h * k;
                    if (w > 46) w = 46, h = w / k;
                    for (auto& c : cells) u.fill({r.x + (46 - w) / 2 + (float)c[0] * w + 1, r.y + (30 - h) / 2 + (float)c[1] * h + 1, (float)c[2] * w - 2, (float)c[3] * h - 2}, T.on, 1.5f);
                };
                v.push_back(it);
            }
        }
        menu(tb, v);
    });
    y += 40;
    for (auto& id : A.engine.missing(A.draft())) {
        R b{r.x + 14, y + 2, r.w - 28, 44};
        fill(b, T.warn, 7);
        auto s = A.engine.subs.find(id);
        auto m = s == A.engine.subs.end() ? nullptr : A.engine.mon(s->second);
        float cw = std::min(170.f, b.w * .36f), lw = b.w > 520 ? 92.f : 0;
        text(A.engine.monInfo(A.draft(), id).name + L" 모니터가 연결되어 있지 않습니다.", {b.x + 14, b.y, b.w - cw - lw - 34, b.h}, fBody, T.warnInk);
        if (lw) text(L"대신 쓸 모니터", {b.r() - cw - lw - 12, b.y, lw, b.h}, fBody, T.warnInk);
        combo(L"sub" + id, {b.r() - cw - 10, b.y + 8, cw, 28}, m ? m->name : L"지정 안 함", [id] {
            App& A = *g_app;
            auto cur = A.engine.subs.contains(id) ? A.engine.subs[id] : L"";
            std::vector<MenuItem> v{{L"지정 안 함", nullptr, [id] { g_app->engine.setSub(id, L""); g_app->redraw(); }, cur.empty()}};
            for (auto& m : A.engine.mons) v.push_back({m.name, nullptr, [id, t = m.id] { g_app->engine.setSub(id, t); g_app->redraw(); }, cur == m.id});
            return v;
        }, true);
        y += 50;
    }
    constexpr float kTray = 46;
    minTray({r.x, r.b() - kTray, r.w, kTray});
    r.h -= kTray;
    // 영역이 없는 모니터에는 기본 배치를 바로 제시
    struct Bare { const Monitor* m; float w; };
    std::vector<Bare> bare;
    float total = 0;
    if (!A.draw)
        for (auto& m : A.engine.mons)
            if ((A.view == L"all" || A.view == m.id) && std::none_of(A.draft().areas.begin(), A.draft().areas.end(), [&](auto& a) { return a.mon == m.id; })) {
                float h = m.full.w > m.full.h ? 26.f : 36.f, tw = std::round(h * m.full.w / m.full.h) + 12;
                float w = std::min(160.f, width(m.name, fSmall)) + 10 + templatesFor(m).size() * (tw + 6);
                bare.push_back({&m, w}), total += w + 26;
            }
    float bh = 0;
    if (!bare.empty()) {
        bool first = A.draft().areas.empty(), stack = total - 26 > r.w - 32;
        bh = (first ? 28 : 0) + 24 + (stack ? bare.size() * 52.f : 48.f);
        R b{r.x, r.b() - bh, r.w, bh};
        float ty = b.y + 10;
        if (first) text(L"모니터 위에서 드래그해 직접 그리거나, 기본 배치로 시작하세요", {b.x + 10, ty, b.w - 20, 20}, {12.5f, 400}, T.onBrand2, kCenter), ty += 26;
        float tx = b.x + (b.w - total + 26) / 2;
        for (auto& k : bare) {
            if (stack) tx = b.x + std::max(8.f, (b.w - k.w) / 2);
            float nw = std::min(160.f, width(k.m->name, fSmall));
            text(k.m->name, {tx, ty, nw, 48}, fSmall, T.onBrand2);
            float px = tx + nw + 10, h = k.m->full.w > k.m->full.h ? 26.f : 36.f, w = std::round(h * k.m->full.w / k.m->full.h);
            auto& ts = templatesFor(*k.m);
            for (int i = 0; i < (int)ts.size(); ++i, px += w + 18) {
                R t{px, ty + (48 - h - 12) / 2, w + 12, h + 12};
                bool on = hot(t);
                if (on) fill(t, T.brand2, 7);
                for (auto& c : ts[i].cells) fill({t.x + 6 + (float)c[0] * w + 1, t.y + 6 + (float)c[1] * h + 1, (float)c[2] * w - 2, (float)c[3] * h - 2}, on ? T.white : Color{0x8fc0c4}, 1.5f);
                hit(L"t" + k.m->id + to_wstring(i), t, [id = k.m->id, i] { g_app->useTemplate(id, i); }, {ts[i].name});
            }
            if (stack) ty += 52;
            else tx += k.w + 26;
        }
    }
    // 창이 영역보다 커지는 경우의 안내. 선택한 영역을 먼저 표시
    auto tight = [&](const Area& a) { return (A.view == L"all" || A.view == a.mon) && A.engine.tooSmall(A.draft(), a, A.engine.winsOf(a)); };
    const Area* s = A.area(A.sel);
    if (!limit_ && !(s && tight(*s))) {
        s = nullptr;
        for (auto& a : A.draft().areas) if (tight(a)) { s = &a; break; }
        auto locked = [&](const Area& a) {
            auto in = A.engine.winsOf(a);
            return (A.view == L"all" || A.view == a.mon) && std::any_of(in.begin(), in.end(), [&](auto w) { return A.engine.denied(*w); });
        };
        if (const Area* p = A.area(A.sel); !s && p && locked(*p)) s = p;  // 옮길 수 없는 창은 넣은 영역을 선택했을 때만 안내
    }
    float used = s ? sizeBar(*s, {r.x + 14, y + 2, r.w - 28, 0}, false) + 6 : 0;
    float cy = limit_ ? y : y + used;  // 크기를 조절하는 동안에는 그림 위에 겹쳐 표시
    canvas({r.x, cy, r.w, r.b() - bh - cy});
    if (used) sizeBar(*s, {r.x + 14, y + 2, r.w - 28, 0}, true);
    popClip();
    if (A.snack) snackBar({r.x, r.y, r.w, r.h - bh}, bh > 0);
}
float Editor::sizeBar(const Area& a, R r, bool draw) {
    App& A = *g_app;
    auto in = A.engine.winsOf(a);
    const Rect n = limit_ ? A.engine.least(A.draft(), a) : A.engine.needed(A.draft(), a, in);
    wstring name = in.size() == 1 ? A.engine.label(*in[0]) : L"";
    if (name.size() > 24) name = name.substr(0, 23) + L"…";
    wstring t = in.size() == 1 ? L"‘" + name + L"’ 창은 " : L"이 영역의 창은 ";
    t += limit_ ? size(n.w, n.h) + L" 픽셀보다 작아지지 않아 더 줄일 수 없습니다." : L"더 작아지지 않아 영역보다 크게 배치됩니다. 필요한 크기는 " + size(n.w, n.h) + L" 픽셀입니다.";
    bool locked = false;
    if (!limit_ && !A.engine.tooSmall(A.draft(), a, in))
        for (auto w : in)
            if (A.engine.denied(*w)) {
                t = L"‘" + A.engine.label(*w) + L"’ 창은 관리자 권한으로 실행 중이라 배치할 수 없습니다. duruduru도 관리자 권한으로 실행하면 배치할 수 있습니다.";
                locked = true;
                break;
            }
    const bool can = !limit_ && A.engine.canGrow(A.draft(), a), up = locked && A.canElevate();
    const wchar_t* lab = up ? (r.w < 480 ? L"권한 전환" : L"관리자 권한으로 실행") : r.w < 480 ? L"맞추기" : L"영역을 창 크기에 맞추기";
    const float bw = can || up ? width(lab, fBold) + 24 : 0, pad = 44 + (bw > 0 ? bw + 20 : 14);
    const float tw = std::min(width(t, fBody) + 2, std::min(r.w, 720.f) - pad), h = std::max(44.f, measure(t, fBody, tw).height + 18);
    if (!draw) return h;
    R b{r.x + (r.w - tw - pad) / 2, r.y, tw + pad, h};
    fill(b, T.warn, 7);
    tag(a.letter, {b.x + 11, b.y + (h - 22) / 2, 22, 22});
    text(t, {b.x + 44, b.y, tw, h}, fBody, T.warnInk, kWrap);
    if (up) button(L"elevate", {b.r() - bw - 9, b.y + (h - 30) / 2, bw, 30}, lab, Btn::Normal, [] { g_app->elevate(); });
    else if (can) button(L"grow", {b.r() - bw - 9, b.y + (h - 30) / 2, bw, 30}, lab, Btn::Normal, [id = a.id] { g_app->fitToWindows({id}); });
    return h;
}
void Editor::minTray(R r) {
    App& A = *g_app;
    const bool on = A.sel == kMinTray;
    fill({r.x, r.y, r.w, 1}, {0x35717a});
    drops_.push_back({kMinTray, r});
    HitOpt o;
    o.tip = L"적용할 때 최소화할 창";
    auto pick = [] { g_app->sel = kMinTray, g_app->cond = 0, g_app->fieldMsg.clear(); };
    hit(L"min", r, pick, o);
    float x = r.x + 14;
    const float cy = r.y + r.h / 2, end = r.r() - 12;
    if (drop_ == kMinTray) frame(r.in(2), T.white, 2, 4);
    else if (on || hot(r)) fill({x - 7, cy - 15, 74, 30}, T.brand2, 6);
    glyph("min", x, cy - 8, 16, T.onBrand), x += 22;
    text(L"최소화", {x, r.y, 46, r.h}, {12.5f, 600}, T.onBrand), x += 52;
    auto& v = A.draft().mins;
    if (v.empty()) {
        wstring t = L"적용할 때 최소화할 창을 여기로 끌어다 놓으세요";
        if (width(t, fSmall) > end - x) t = L"최소화할 창을 여기에 놓으세요";
        return text(t, {x, r.y, end - x, r.h}, fSmall, T.onBrand2);
    }
    for (size_t i = 0; i < v.size(); ++i) {
        const Slot& s = v[i];
        const Window* w = A.engine.linked(s.id);
        const wstring name = w ? A.engine.label(*w) : A.programName(s.exe) + L" 자리", id = to_wstring(s.id);
        const wstring rest = L"외 " + to_wstring(v.size() - i) + L"개";
        const float keep = i + 1 < v.size() ? width(L"외 " + to_wstring(v.size() - i - 1) + L"개", fSmall) + 8 : 0;
        float cw = std::min(170.f, 32 + width(name, fSmall) + 32);
        if (x + cw + keep > end) {  // 첫 창은 자리가 좁아도 줄여서 표시
            if (i || end - x - keep < 80) { text(rest, {x, r.y, end - x, r.h}, fSmall, T.onBrand); break; }
            cw = end - x - keep;
        }
        R c{x, cy - 15, cw, 30};
        x += cw + 6;
        if (hot(c)) fill(c, T.brand2, 6);
        const Window* ic = w ? w : A.sample(s.exe);
        if (ic) drawWinIcon(*this, *ic, {c.x + 8, cy - 8, 16, 16});
        else glyph("app", c.x + 8, cy - 8, 16, T.onBrand2);
        text(name, {c.x + 30, c.y, cw - 58, c.h}, fSmall, w ? T.white : T.onBrand2);
        HitOpt h;
        h.tip = name, h.focus = false;
        if (w) h.down = [this, pick, k = w->key](Pt p) { pick(), dragWindow(k, p); };
        hit(L"mc" + id, c, w ? Fn{} : Fn{pick}, h);
        iconBtn(L"mx" + id, {c.r() - 27, cy - 13, 26, 26}, "x", L"최소화 칸에서 빼기", [sid = s.id] { g_app->removeSlot(kMinTray, sid); }, true, T.onBrand);
    }
}
void Editor::snackBar(R r, bool) {
    App& A = *g_app;
    const Snack s = *A.snack;
    struct B { const wchar_t* id; const wchar_t* t; Fn f; };
    std::vector<B> bs;
    if (s.notes) bs.push_back({L"s:notes", L"자세히 보기", [] { g_app->showNotes(); }});
    if (s.back) bs.push_back({L"s:back", L"되돌리기", [b = *s.back] { g_app->undoEdit(b); }});
    if (s.undo) bs.push_back({L"s:undo", L"되돌리기", [] { g_app->restore(true); }});
    float bw = 0;
    for (auto& b : bs) bw += width(b.t, fBold) + 26;
    float tw = std::min(width(s.text, fBody), r.w - bw - 60), w = tw + bw + 34;
    float th = std::max(20.f, measure(s.text, fBody, tw + 1).height), h = std::max(42.f, th + 22);
    R b{r.x + (r.w - w) / 2, r.b() - h - 20, w, h};
    fill({b.x, b.y + 3, b.w, b.h}, T.black.alpha(.25f), 9), fill(b, T.ink, 8);
    HitOpt block;
    block.focus = false;
    hit(L"s:bg", b, nullptr, block);
    text(s.text, {b.x + 16, b.y, tw + 2, b.h}, fBody, T.panel, kWrap);
    float x = b.x + 16 + tw + 10;
    for (auto& k : bs) {
        float kw = width(k.t, fBold) + 20;
        R q{x, b.y + (b.h - 30) / 2, kw, 30};
        if (hot(q)) fill(q, Color{0x808080}.alpha(.28f), 5);
        text(k.t, q, fBold, T.snackBtn, kCenter);
        hit(k.id, q, k.f);
        x += kw + 6;
    }
}
void Editor::canvas(R r) {
    App& A = *g_app;
    auto& D = A.draft();
    canvas_ = r;
    if (!freeze_) {
        cv_.ids = A.view == L"all" ? A.viewable() : std::vector<wstring>{A.view};
        Rect b = cv_.load(D);
        cv_.s = std::max(.01f, std::min((r.w - 56) / b.w, (r.h - 92) / b.h));
        cv_.ox = b.x - (r.x + (r.w - b.w * cv_.s) / 2) / cv_.s;
        cv_.oy = b.y - (r.y + (r.h - 82 - b.h * cv_.s) / 2 + 36) / cv_.s;
    }
    pushClip(r);
    HitOpt o;
    o.cursor = A.draw ? IDC_CROSS : nullptr, o.down = [this](Pt p) { downOnCanvas(p); }, o.noRing = true;
    hit(L"canvas", r, nullptr, o);
    auto shows = [&](const wstring& id) { return std::find(cv_.ids.begin(), cv_.ids.end(), id) != cv_.ids.end(); };
    for (auto& id : cv_.ids) {
        const Monitor& m = cv_.mons[id];
        const R f = cv_.at(m.full), t{f.x - 5, f.y - 29, std::min(width(m.name, fSmall), f.w) + 10, 24};
        if (hot(t) && !A.draw && !dragging()) fill(t, T.white.alpha(.16f), 5);
        drawMonitor(*this, cv_, m, A.engine.on(id), true);
        if (!A.draw) hit(L"mon:" + id, t, [id] { g_app->askMonName(id); }, {L"눌러서 이름 바꾸기"});
    }
    auto place = [&](const Area& a) {
        Rect w = cv_.work(a.mon);
        return cv_.at({w.x + a.r.x, w.y + a.r.y, a.r.w, a.r.h});
    };
    std::vector<const Area*> order;
    for (auto i = D.areas.rbegin(); i != D.areas.rend(); ++i) order.push_back(&*i);
    std::stable_partition(order.begin(), order.end(), [&](auto a) { return a->id != lift_; });
    for (auto i : order) {
        auto& a = *i;
        if (!shows(a.mon)) continue;
        auto ws = A.engine.winsOf(a);
        TileOpt t;
        t.size = true, t.gone = !A.engine.on(a.mon), t.drop = drop_ == a.id, t.empty = L"창을 끌어다 놓으세요";
        for (auto& s : a.slots)
            if (!A.engine.linked(s.id)) { t.empty = A.programName(s.exe) + L" 자리"; break; }
        R q = place(a);
        t.hover = hot(q) && !A.draw;
        if (A.engine.tooSmall(D, a, ws)) t.min = A.engine.needed(D, a, ws);
        drawTile(*this, a, ws, q, t);
        drops_.push_back({a.id, q});
        if (!A.draw) {
            HitOpt h;
            h.cursor = IDC_SIZEALL, h.focus = false, h.down = [this](Pt p) { downOnCanvas(p); };
            hit(L"ar" + to_wstring(a.id), q, nullptr, h);
        }
    }
    for (auto& a : D.areas) {  // 대체 모니터에 놓일 위치
        auto s = A.engine.subs.find(a.mon);
        if (A.engine.on(a.mon) || s == A.engine.subs.end() || !shows(s->second)) continue;
        if (auto t = A.engine.target(D, a)) { R q = cv_.at(*t); frame(q, T.white, 2, 5, true), text(ch(a.letter), {q.x + 8, q.y + 6, 24, 20}, {14, 700}, T.white); }
    }
    Area* s = A.area(A.sel);
    if (s && shows(s->mon) && !A.draw) {
        R q = place(*s);
        frame({q.x - 1, q.y - 1, q.w + 2, q.h + 2}, T.cta, 2.5f, 4);
        static const struct { int d; float x, y; LPCWSTR c; } hs[] = {{5, 0, 0, IDC_SIZENWSE}, {4, .5f, 0, IDC_SIZENS}, {6, 1, 0, IDC_SIZENESW}, {2, 1, .5f, IDC_SIZEWE}, {10, 1, 1, IDC_SIZENWSE}, {8, .5f, 1, IDC_SIZENS}, {9, 0, 1, IDC_SIZENESW}, {1, 0, .5f, IDC_SIZEWE}};
        for (auto& k : hs) {
            Pt c{q.x + q.w * k.x, q.y + q.h * k.y};
            dot(c, 6, T.cta), dot(c, 3.7f, T.white);
            HitOpt h;
            h.cursor = k.c, h.focus = false;
            h.down = [this, d = k.d, id = s->id](Pt p) {
                Area* a = g_app->area(id);
                if (!a) return;
                freeze_ = true, focus(L"canvas");
                startDrag([=, this, o = a->r](Pt q, bool free) { sizeArea(id, d, o, p, q, free); },
                    [this, id, o = a->r](Pt, bool cancel) { freeze_ = limit_ = false, gx_.clear(), gy_.clear(); if (cancel) if (auto a = g_app->area(id)) a->r = o; });
            };
            hit(L"h" + to_wstring(k.d), {c.x - 8, c.y - 8, 16, 16}, nullptr, h);
        }
    }
    if (drawing_) {
        Rect w = cv_.work(drawing_->first);
        R q = cv_.at({w.x + drawing_->second.x, w.y + drawing_->second.y, drawing_->second.w, drawing_->second.h});
        fill(q, T.cta.alpha(.18f)), frame(q, T.cta, 2.5f, 3);
    }
    for (float v : gx_) { float x = (v - cv_.ox) * cv_.s; fill({x, r.y, 1, r.h}, T.cta); }
    for (float v : gy_) { float y = (v - cv_.oy) * cv_.s; fill({r.x, y, r.w, 1}, T.cta); }
    wstring g = drawing_ ? size(drawing_->second.w, drawing_->second.h) : A.snack ? L"" : A.guide();
    if (!g.empty()) {
        float w = width(g, fBody) + 28;
        R p{r.x + (r.w - w) / 2, r.b() - 46, w, 34};
        fill(p, T.brand), text(g, p, fBody, T.white, kCenter);
    }
    if (focused() == L"canvas" && GetFocus() == h_ && GetKeyState(VK_TAB) < 0) frame(r.in(3), T.white, 2);
    popClip();
}
int Editor::areaAt(Pt p) const {
    App& A = *g_app;
    auto rect = [&](const Area& a) {
        if (std::find(cv_.ids.begin(), cv_.ids.end(), a.mon) == cv_.ids.end()) return R{};
        Rect w = cv_.work(a.mon);
        return cv_.at({w.x + a.r.x, w.y + a.r.y, a.r.w, a.r.h});
    };
    for (auto& a : A.draft().areas) {
        if (!rect(a).has(p)) continue;
        // 선택한 영역이 겹쳐 가려져 있으면 왼쪽 위 손잡이로 선택
        if (Area* s = A.area(A.sel)) if (R q = rect(*s); q.w > 0 && R{q.x + 4, q.y + 4, 30, 26}.has(p)) return s->id;
        return a.id;
    }
    return 0;
}
void Editor::areaMenu(int id, R at) {
    Area* a = g_app->area(id);
    if (!a) return;
    MenuItem c{L"영역 비우기", "clear", [id] {
        App& A = *g_app;
        if (Area* a = A.area(id)) A.engine.clearArea(*a), A.say(L"영역 " + ch(a->letter) + objParticle(a->letter) + L" 비웠습니다. 창은 그대로 있습니다."), A.redraw();
    }};
    c.off = g_app->engine.winsOf(*a).empty();
    MenuItem d{L"영역 삭제", "del", [id] { g_app->deleteArea(id); }};
    d.danger = true;
    std::vector<MenuItem> v;
    if (!a->slots.empty()) v.push_back(menuHead(g_app->placeName(id) + L"에서 빼기"));
    for (auto& s : a->slots) {
        const Window* w = g_app->engine.linked(s.id);
        v.push_back({w ? g_app->engine.label(*w) : g_app->programName(s.exe) + L" 자리", "x", [id, sid = s.id] { g_app->removeSlot(id, sid); }});
    }
    if (!v.empty()) v.push_back(menuLine());
    v.push_back(c), v.push_back(d);
    menu(at, v);
}
void Editor::downOnCanvas(Pt p) {
    App& A = *g_app;
    focus(L"canvas");
    if (!A.draw)
        if (int id = areaAt(p)) {
            Area* t = A.area(id);
            if (A.sel != id) A.sel = id, A.cond = 0, A.fieldMsg.clear();
            freeze_ = true;
            startDrag([=, this, o = t->r, m = t->mon](Pt q, bool free) { moveArea(id, o, m, p, q, free); },
                [this, id, o = t->r, m = t->mon](Pt, bool cancel) { freeze_ = false, lift_ = 0, gx_.clear(), gy_.clear(); if (cancel) if (auto a = g_app->area(id)) a->r = o, a->mon = m; });
            return;
        }
    Pt v = cv_.from(p);
    for (auto& id : cv_.ids) {
        auto m = A.engine.mon(id);
        if (!m || !m->work.has(v.x, v.y)) continue;
        freeze_ = true;
        startDrag(
            [=, this, w = m->work](Pt q, bool free) {
                Pt a = cv_.from(p), b = cv_.from(q);
                float th = free ? 0 : 8 / cv_.s;
                std::vector<int> ex{0, w.w}, ey{0, w.h};
                for (auto& o : g_app->draft().areas)
                    if (o.mon == id) ex.insert(ex.end(), {o.r.x, o.r.r()}), ey.insert(ey.end(), {o.r.y, o.r.b()});
                gx_.clear(), gy_.clear();
                float x1 = snap(std::clamp<float>(a.x - w.x, 0, (float)w.w), ex, th, true, id), x2 = snap(std::clamp<float>(b.x - w.x, 0, (float)w.w), ex, th, true, id);
                float y1 = snap(std::clamp<float>(a.y - w.y, 0, (float)w.h), ey, th, false, id), y2 = snap(std::clamp<float>(b.y - w.y, 0, (float)w.h), ey, th, false, id);
                Rect n{(int)std::lround(std::min(x1, x2)), (int)std::lround(std::min(y1, y2)), (int)std::lround(std::fabs(x2 - x1)), (int)std::lround(std::fabs(y2 - y1))};
                if (std::hypot(q.x - p.x, q.y - p.y) > 4) drawing_ = {id, n};
            },
            [this](Pt, bool cancel) {
                auto d = drawing_;
                drawing_.reset(), freeze_ = false, gx_.clear(), gy_.clear();
                if (!d || cancel) return;
                App& A = *g_app;
                if (d->second.w >= kMinW && d->second.h >= kMinH) A.draw = false, A.addArea(d->first, d->second);
                else A.say(L"영역은 " + size(kMinW, kMinH) + L"보다 크게 그려야 합니다.");
            });
        return;
    }
}
float Editor::snap(float v, const std::vector<int>& c, float th, bool x, const wstring& mon) {
    const int* best = nullptr;
    for (auto& e : c)
        if (std::fabs(e - v) <= th && (!best || std::fabs(e - v) < std::fabs(*best - v))) best = &e;
    if (!best) return v;
    Rect w = cv_.work(mon);
    (x ? gx_ : gy_).push_back((float)(*best + (x ? w.x : w.y)));
    return (float)*best;
}
static std::pair<std::vector<int>, std::vector<int>> edges(const wstring& mon, int self) {
    Rect w = g_app->workOf(mon);
    std::vector<int> x{0, w.w}, y{0, w.h};
    for (auto& a : g_app->draft().areas)
        if (a.mon == mon && a.id != self) x.insert(x.end(), {a.r.x, a.r.r()}), y.insert(y.end(), {a.r.y, a.r.b()});
    return {x, y};
}
void Editor::moveArea(int id, Rect o, wstring mon, Pt from, Pt p, bool free) {
    App& A = *g_app;
    Area* a = A.area(id);
    if (!a) return;
    gx_.clear(), gy_.clear();
    if (std::hypot(p.x - from.x, p.y - from.y) < 3) { a->r = o, a->mon = mon; return; }
    lift_ = id;
    A.fieldMsg.clear();
    Pt v = cv_.from(p), u = cv_.from(from);
    Rect ow = cv_.work(mon);
    wstring to = a->mon;
    for (auto& i : cv_.ids)
        if (auto m = A.engine.mon(i); m && m->full.has(v.x, v.y)) to = i;
    Rect w = cv_.work(to);
    a->mon = to;
    a->r = {(int)std::lround(ow.x + o.x + v.x - u.x) - w.x, (int)std::lround(ow.y + o.y + v.y - u.y) - w.y, o.w, o.h};
    fitArea(a->r, w);
    snapMove(a->r, to, id, free);
}
void Editor::snapMove(Rect& r, const wstring& mon, int id, bool free) {  // 다른 영역과 화면 끝에 맞춤
    const Rect w = cv_.work(mon);
    float th = free ? 0 : 8 / cv_.s;
    auto [ex, ey] = edges(mon, id);
    auto fix = [&](int& pos, int len, const std::vector<int>& c, bool x) {
        float best = th + 1;
        int d = 0, at = 0;
        for (int e : c)
            for (int s : {pos, pos + len})
                if (std::fabs((float)e - s) <= th && std::fabs((float)e - s) < best) best = std::fabs((float)e - s), d = e - s, at = e;
        if (best > th) return;
        pos += d, (x ? gx_ : gy_).push_back((float)(at + (x ? w.x : w.y)));
    };
    fix(r.x, r.w, ex, true), fix(r.y, r.h, ey, false);
    fitArea(r, w);
}
void Editor::sizeArea(int id, int d, Rect o, Pt from, Pt p, bool free) {
    App& A = *g_app;
    Area* a = A.area(id);
    if (!a) return;
    A.fieldMsg.clear(), gx_.clear(), gy_.clear();
    Rect w = cv_.work(a->mon);
    auto [ex, ey] = edges(a->mon, id);
    float th = free ? 0 : 8 / cv_.s, dx = (p.x - from.x) / cv_.s, dy = (p.y - from.y) / cv_.s;
    float l = (float)o.x, r = (float)o.r(), t = (float)o.y, b = (float)o.b();
    auto ed = [&](float v, std::vector<int> c, bool x, float lo, float hi) {
        std::erase_if(c, [&](int e) { return e < lo || e > hi; });
        return std::clamp(snap(v, c, th, x, a->mon), lo, std::max(lo, hi));
    };
    // 창의 최소 크기보다 작게 줄이지 않음. 이미 더 작은 영역은 지금 크기까지만 허용
    const Rect lo = A.engine.least(A.draft(), *a);
    const float mw = (float)std::min(lo.w, o.w), mh = (float)std::min(lo.h, o.h);
    limit_ = (lo.w > kMinW && ((d & 1 && r - l - dx < mw) || (d & 2 && r + dx - l < mw))) || (lo.h > kMinH && ((d & 4 && b - t - dy < mh) || (d & 8 && b + dy - t < mh)));
    if (d & 1) l = ed(l + dx, ex, true, 0, r - mw);
    if (d & 2) r = ed(r + dx, ex, true, l + mw, (float)w.w);
    if (d & 4) t = ed(t + dy, ey, false, 0, b - mh);
    if (d & 8) b = ed(b + dy, ey, false, t + mh, (float)w.h);
    a->r.x = std::lround(l), a->r.y = std::lround(t), a->r.w = std::lround(r) - a->r.x, a->r.h = std::lround(b) - a->r.y;
}

// ---- 영역 목록과 상세 ----
void Editor::areaPanel(R r) {
    App& A = *g_app;
    // 복원과 적용은 목록을 스크롤해도 항상 보이도록 맨 아래에 고정
    constexpr float kFoot = 60;
    const R foot{r.x, r.b() - kFoot, r.w, kFoot};
    r.h -= kFoot;
    line({foot.x, foot.y + .5f}, {foot.r(), foot.y + .5f}, T.line);
    const float bw = std::round((foot.w - 32 - 8) * .36f);
    button(L"restore", {foot.x + 16, foot.y + 12, bw, 36}, L"복원", Btn::Normal, [] { g_app->restore(true); }, !A.engine.history.empty(), "undo", keyText(A.set.keys[kRestore]));
    button(L"apply", {foot.x + 16 + bw + 8, foot.y + 12, foot.w - 40 - bw, 36}, L"적용", Btn::Primary, [] { g_app->applyGui(); }, true, nullptr, keyText(A.set.keys[kApply]));
    auto& as = A.draft().areas;
    float y0 = r.y - scroll(L"right", r), y = y0;
    text(L"영역", {r.x + 16, y + 14, 80, 20}, fHead, T.ink);
    if (as.size() > 1) text(L"위쪽이 앞에 보임", {r.r() - 134, y + 14, 120, 20}, fSmall, T.ink3, kRight);
    y += 42;
    if (as.empty()) text(L"창을 놓을 자리를 만들면\n여기에서 크기와 순서를 조절할 수 있습니다.", {r.x + 18, y + 24, r.w - 36, 44}, fBody, T.ink3, kCenter | kWrap), y += 90;
    for (int i = 0; i < (int)as.size(); ++i) {
        auto& a = as[i];
        R row{r.x, y, r.w, 36};
        y += 37;
        bool on = a.id == A.sel, h = hot(row);
        if (drop_ == a.id) fill(row, T.press);
        else if (on || h) fill(row, on ? T.panel2 : T.hover);
        if (const R d = row.clip(r); d.h > 0) drops_.push_back({a.id, d});
        tag(a.letter, {row.x + 16, row.y + 7, 22, 22});
        float e = row.r() - 16;
        hit(L"sel" + to_wstring(a.id), {row.x + 5, row.y, row.w - 10, row.h}, [id = a.id] {
            App& A = *g_app;
            A.sel = id, A.cond = 0, A.fieldMsg.clear();
            if (auto a = A.area(id); a && A.view != L"all" && A.view != a->mon) A.view = a->mon;
        });
        if (as.size() > 1 && (h || on)) {
            auto mv = [id = a.id](int d) {
                auto& v = g_app->draft().areas;
                for (int k = 0; k < (int)v.size(); ++k)
                    if (v[k].id == id && k + d >= 0 && k + d < (int)v.size()) { std::swap(v[k], v[k + d]); return; }
            };
            iconBtn(L"dn" + to_wstring(a.id), {e - 22, row.y + 5, 22, 26}, "dn", L"뒤로 보내기", [mv] { mv(1); }, i + 1 < (int)as.size());
            iconBtn(L"up" + to_wstring(a.id), {e - 44, row.y + 5, 22, 26}, "up", L"앞으로 가져오기", [mv] { mv(-1); }, i > 0);
            e -= 50;
        }
        auto ws = A.engine.winsOf(a);
        if (ws.empty()) text(L"비어 있음", {e - 56, row.y, 56, row.h}, fSmall, T.ink3, kRight), e -= 62;
        else for (int k = (int)std::min<size_t>(4, ws.size()) - 1; k >= 0; --k) e -= 19, drawWinIcon(*this, *ws[k], {e + 3, row.y + 10, 16, 16});
        text(A.engine.monInfo(A.draft(), a.mon).name, {row.x + 48, row.y, e - row.x - 54, row.h}, fBody, T.ink);
    }
    if (Area* a = A.area(A.sel)) detail(r, y, *a);
    else if (A.sel == kMinTray) minDetail(r, y);
    endScroll(y - y0);
}
void Editor::minDetail(R r, float& y) {
    const float x = r.x + 16, w = r.w - 32;
    y += 8;
    line({r.x, y}, {r.r(), y}, T.line);
    drawMinTag(*this, {x, y + 14, 26, 26});
    text(L"최소화", {x + 34, y + 14, 150, 26}, fHead, T.ink);
    y += 50;
    const wchar_t* t = L"적용할 때 아래 창을 최소화합니다. 다시 열면 최소화하기 전 위치와 크기로 돌아옵니다.";
    const float h = measure(t, fSmall, w).height;
    text(t, {x, y, w, h + 2}, fSmall, T.ink2, kWrap | kTop);
    y += h + 16;
    slotCards(kMinTray, L"최소화할 창", x, y, w);
}
void Editor::detail(R r, float& y, Area& a) {
    App& A = *g_app;
    const int id = a.id;
    float x = r.x + 16, w = r.w - 32;
    y += 8;
    line({r.x, y}, {r.r(), y}, T.line);
    tag(a.letter, {x, y + 14, 26, 26}, 14);
    text(L"영역 " + ch(a.letter), {x + 34, y + 14, 150, 26}, fHead, T.ink);
    R more{r.r() - 42, y + 13, 28, 28};
    iconBtn(L"amore", more, "dots", L"더 보기", [this, id, more] { areaMenu(id, more); });
    y += 50;
    const Monitor mi = A.engine.monInfo(A.draft(), a.mon);
    combo(L"amon", {x, y, w, 32}, mi.name + (A.engine.on(a.mon) ? L"" : L" (연결 안 됨)"), [id] {
        App& A = *g_app;
        std::vector<MenuItem> v;
        Area* a = A.area(id);
        for (auto& m : A.viewable()) {
            if (!a || (!A.engine.on(m) && m != a->mon)) continue;
            v.push_back({A.engine.monInfo(A.draft(), m).name, nullptr, [id, m] {
                App& A = *g_app;
                if (Area* a = A.area(id)) { a->mon = m, fitArea(a->r, A.workOf(m)); if (A.view != L"all") A.view = m; A.redraw(); }
            }, m == a->mon});
        }
        return v;
    });
    y += 40;
    static const wchar_t* names[] = {L"왼쪽", L"위", L"너비", L"높이"};
    int vals[] = {a.r.x, a.r.y, a.r.w, a.r.h};
    for (int k = 0; k < 4; ++k) {
        Field f;
        f.label = names[k], f.suffix = L"px", f.number = true, f.max = 8;
        f.commit = [id, k](const wstring& s) {
            App& A = *g_app;
            Area* a = A.area(id);
            auto v = number(s);
            if (!a) return;
            if (!v) { A.fieldMsg = L"숫자로 입력하세요."; return; }
            Rect m = A.workOf(a->mon);
            const Rect least = A.engine.least(A.draft(), *a);
            int lo[] = {0, 0, least.w, least.h}, hi[] = {m.w - a->r.w, m.h - a->r.h, m.w - a->r.x, m.h - a->r.y};
            int n = (int)std::lround(*v), c = std::clamp(n, lo[k], std::max(lo[k], hi[k]));
            *(k == 0 ? &a->r.x : k == 1 ? &a->r.y : k == 2 ? &a->r.w : &a->r.h) = c;
            fitArea(a->r, m);
            const bool byWin = c > n && ((k == 2 && c > kMinW) || (k == 3 && c > kMinH));
            A.fieldMsg = c == n ? L"" : byWin ? L"이 영역의 창은 " + to_wstring(c) + L" 픽셀보다 작아지지 않아 그 크기로 맞췄습니다." : L"화면 안에 들어가도록 " + to_wstring(c) + L" 픽셀로 맞췄습니다. 입력 범위는 " + to_wstring(lo[k]) + L"~" + to_wstring(hi[k]) + L"입니다.";
        };
        field(L"f" + to_wstring(k), {x + (k % 2) * (w / 2 + 4), y + (k / 2) * 40, w / 2 - 4, 32}, to_wstring(vals[k]), f);
    }
    y += 80;
    if (!A.fieldMsg.empty()) {
        float h = measure(A.fieldMsg, fSmall, w - 20).height;
        fill({x, y, w, h + 14}, T.warn, 6), text(A.fieldMsg, {x + 10, y + 7, w - 20, h + 2}, fSmall, T.warnInk, kWrap | kTop);
        y += h + 22;
    }
    for (auto v : A.engine.winsOf(a)) {
        Rect f = A.engine.filled(A.draft(), a, *v);
        if (f == a.r) continue;
        wstring t = L"‘" + A.engine.label(*v) + L"’ 창은 더 커지지 않아 이 영역에 " + size(f.w, f.h) + L" 픽셀로 놓입니다.";
        float h = measure(t, fSmall, w - 20).height;
        fill({x, y, w, h + 14}, T.warn, 6), text(t, {x + 10, y + 7, w - 20, h + 2}, fSmall, T.warnInk, kWrap | kTop);
        y += h + 22;
    }
    text(L"화면 비율로 맞추기", {x, y, w, 18}, fSmallB, T.ink3);
    y += 26;
    for (int k = 0; k < 2; ++k) {
        bool wide = k == 0;
        int full = wide ? mi.work.w : mi.work.h, cur = wide ? a.r.w : a.r.h, sel = -1;
        double pct = std::round((double)cur / full * 1000) / 10;
        wchar_t b[24];
        swprintf_s(b, L"%g", pct);
        Field f;
        f.label = wide ? L"너비" : L"높이", f.suffix = L"%", f.number = true, f.max = 6;
        f.commit = [id, wide](const wstring& s) {
            App& A = *g_app;
            auto v = number(s);
            Area* a = A.area(id);
            if (!a) return;
            if (!v || *v <= 0 || *v > 100) { A.fieldMsg = L"비율은 100 이하의 숫자로 입력하세요."; return; }
            Rect m = A.workOf(a->mon);
            int px = (int)std::lround((wide ? m.w : m.h) * *v / 100);
            A.setRatioOf(id, wide, *v / 100);
            int got = wide ? a->r.w : a->r.h;
            if (px < got && A.fieldMsg.empty()) A.fieldMsg = L"영역의 최소 크기인 " + to_wstring(got) + L" 픽셀로 맞췄습니다.";
        };
        field(wide ? L"pw" : L"ph", {x, y, 94, 32}, b, f);
        std::vector<wstring> ls;
        for (int i = 0; i < (int)kRatios.size(); ++i) {
            ls.push_back(kRatios[i].label);
            if (cur == ratioPx(mi.work, wide, kRatios[i].f)) sel = i;
        }
        seg(wide ? L"rw" : L"rh", {x + 100, y + 1, w - 100, 30}, ls, sel, [id, wide](int i) { g_app->setRatioOf(id, wide, kRatios[i].f); }, false, {12, 400});
        y += 38;
    }
    y += 10;
    slotCards(id, L"이 영역의 창", x, y, w);
    text(L"쓰고 있는 창을 바로 넣는 단축키", {x, y, w, 18}, fSmallB, T.ink3);
    y += 26;
    y += keyBox(L"a:" + to_wstring(id), a.hotkey, {x, y, w, 32}, true) + 18;
}
void Editor::slotCards(int id, const wstring& title, float x, float& y, float w) {
    App& A = *g_app;
    auto in = A.draft().slotsOf(id);
    if (!in) return;
    text(title, {x, y, w, 18}, fSmallB, T.ink3);
    y += 26;
    for (auto& s : *in) {
        const Window* v = A.engine.linked(s.id);
        bool cond = A.cond == s.id;
        float h = 52 + (cond ? 102.f : 0);
        R c{x, y, w, h};
        y += h;
        line({c.x, c.b() - .5f}, {c.r(), c.b() - .5f}, T.line);
        const Window* ic = v ? v : A.sample(s.exe);
        if (ic) drawWinIcon(*this, *ic, {c.x, c.y + 15, 22, 22});
        else glyph("app", c.x, c.y + 15, 22, T.ink3);
        wstring name = v ? A.engine.label(*v) : A.programName(s.exe) + L" 자리";
        wstring sub = v ? A.engine.where(*v) : s.autoLink ? (s.kw.empty() ? L"맞는 창 자동 연결" : L"제목에 ‘" + s.kw + L"’ 있는 창 자동 연결") : isUnknown(s.exe) ? L"적용할 때 직접 선택" : L"비어 있음";
        float e = c.r() - 26;
        R mb{e, c.y + 12, 28, 28};
        iconBtn(L"sm" + to_wstring(s.id), mb, "dots", L"더 보기", [this, id, sid = s.id, mb] { slotMenu(id, sid, mb); });
        auto choose = [this, id](int sid, bool rep) {
            Dialog d;
            if (!g_app->draft().slotsOf(id)) return;
            auto cur = sid ? g_app->engine.linked(sid) : nullptr;
            d.type = Dialog::Pick, d.area = id, d.slot = sid, d.replace = rep && cur;
            d.title = d.replace ? L"‘" + g_app->engine.label(*cur) + L"’ 창 교체" : g_app->placeName(id) + L"에 넣을 창";
            g_app->dlg = d, g_app->redraw();
        };
        if (!v) e -= 68, button(L"sp" + to_wstring(s.id), {e, c.y + 13, 64, 26}, L"창 선택", Btn::Mini, [choose, sid = s.id] { choose(sid, false); });
        text(name, {c.x + 32, c.y + 7, e - c.x - 36, 20}, fBold, T.ink);
        text(sub, {c.x + 32, c.y + 27, e - c.x - 36, 18}, fSmall, T.ink3);
        if (cond) {
            text(L"맞는 창을 찾아 자동 연결", {c.x + 32, c.y + 52, w - 74, 28}, fBody, T.ink);
            auto edit = [id, sid = s.id](auto f) { if (auto v = g_app->draft().slotsOf(id)) for (auto& x : *v) if (x.id == sid) f(x); };
            toggle(L"sa" + to_wstring(s.id), {c.r() - 34, c.y + 56, 34, 20}, s.autoLink, [edit](bool on) { edit([on](Slot& x) { x.autoLink = on; }); });
            text(L"제목에 들어 있는 단어 (선택)", {c.x + 32, c.y + 84, w - 32, 18}, fSmall, T.ink2);
            Field f;
            f.hint = L"예: 보고서", f.off = !s.autoLink;
            f.commit = [edit](const wstring& t0) {
                wstring t = t0;
                while (!t.empty() && std::iswspace(t.back())) t.pop_back();
                while (!t.empty() && std::iswspace(t.front())) t.erase(0, 1);
                edit([&](Slot& x) { x.kw = t; });
            };
            field(L"sk" + to_wstring(s.id), {c.x + 32, c.y + 108, w - 32, 32}, s.kw, f);
        }
    }
    button(L"addwin", {x - 5, y + 4, width(L"창 추가", fBold) + 39, 32}, L"창 추가", Btn::Link, [id] {
        if (!g_app->draft().slotsOf(id)) return;
        Dialog d;
        d.type = Dialog::Pick, d.area = id, d.title = g_app->placeName(id) + L"에 넣을 창";
        g_app->dlg = d;
    }, true, "plus");
    y += 54;
}
void Editor::slotMenu(int area, int slot, R at) {
    App& A = *g_app;
    auto in = A.draft().slotsOf(area);
    if (!in) return;
    int i = 0, n = (int)in->size();
    while (i < n && (*in)[i].id != slot) ++i;
    if (i == n) return;
    const Window* w = A.engine.linked(slot);
    std::vector<MenuItem> v;
    if (w) {
        wstring name = A.engine.label(*w);
        v.push_back({L"다른 창으로 교체", "swap", [=] {
            Dialog d;
            d.type = Dialog::Pick, d.area = area, d.slot = slot, d.replace = true, d.title = L"‘" + name + L"’ 창 교체";
            g_app->dlg = d, g_app->redraw();
        }});
        v.push_back({L"연결 해제", "off", [=] { g_app->engine.unlink(g_app->draft(), area, slot), g_app->say(L"‘" + name + L"’ 창의 연결을 해제했습니다."), g_app->redraw(); }});
    }
    if (!isUnknown((*in)[i].exe)) v.push_back({L"자동 연결 설정", "link", [=] { g_app->cond = g_app->cond == slot ? 0 : slot; g_app->redraw(); }, A.cond == slot});
    auto move = [=](int d) {
        if (Area* a = g_app->area(area))
            for (int k = 0; k < (int)a->slots.size(); ++k)
                if (a->slots[k].id == slot && k + d >= 0 && k + d < (int)a->slots.size()) { std::swap(a->slots[k], a->slots[k + d]); break; }
        g_app->redraw();
    };
    if (n > 1 && area != kMinTray) {
        v.push_back(menuLine());
        MenuItem u{L"앞으로 가져오기", "up", [=] { move(-1); }}, d{L"뒤로 보내기", "dn", [=] { move(1); }};
        u.off = i == 0, d.off = i == n - 1;
        v.push_back(u), v.push_back(d);
    }
    if (area == kMinTray) {
        if (!v.empty()) v.push_back(menuLine());
        MenuItem d{L"최소화 칸에서 빼기", "del", [=] { g_app->removeSlot(kMinTray, slot); }};
        d.danger = true;
        v.push_back(d);
    } else if (!w) {
        if (!v.empty()) v.push_back(menuLine());
        MenuItem d{L"자리 삭제", "del", [=] { if (Area* a = g_app->area(area)) std::erase_if(a->slots, [=](auto& s) { return s.id == slot; }); g_app->redraw(); }};
        d.danger = true;
        v.push_back(d);
    }
    menu(at, v);
}

// ---- 단축키 입력 칸 ----
float Editor::keyBox(const wstring& id, Hotkey k, R r, bool left) {
    App& A = *g_app;
    bool cap = A.capId == id, bad = A.keyFailed(id) && k;
    const R b{r.x, r.y, left ? std::min(176.f, r.w - 30) : r.w - 30, r.h}, in{left ? b.x : b.x + 6, b.y, b.w - 6, b.h};
    if (cap || hot(b)) fill(b, cap ? T.brand : T.hover, 6);
    if (cap) text(L"새 단축키를 누르세요", b, {12.5f, 400}, T.white, kCenter);
    else if (k) drawKeys(*this, k, in, left);
    else text(L"지정 안 함", in, fBold, T.loc, left ? 0 : kRight);
    hit(L"k" + id, b, [id] { g_app->startCapture(id); }, {L"눌러서 변경"});
    if (k) iconBtn(L"kx" + id, {b.r() + 2, r.y + 2, 28, 28}, "x", L"단축키 지우기", [id] { g_app->stopCapture(), g_app->setKey(id, {}), g_app->updateKeys(false); });
    wstring msg = cap ? (A.capErr.empty() ? keyHint() : A.capErr) : bad ? L"다른 프로그램이 쓰고 있는 단축키입니다. 다른 키를 지정하세요." : L"";
    if (msg.empty()) return r.h;
    float full = r.w, h = measure(msg, fSmall, full).height;
    text(msg, {r.x, r.y + r.h + 6, full, h + 2}, fSmall, cap && A.capErr.empty() ? T.ink3 : T.danger, kWrap | kTop);
    return r.h + 8 + h;
}
float Editor::keyRow(const KeyDef& k, float x, float y, float w) {
    float bw = 236;
    text(k.label, {x, y + 9, w - bw - 12, 32}, fBody, T.ink);
    float h = keyBox(k.id, k.key, {x + w - bw, y + 9, bw, 32}) + 18;
    line({x, y + h}, {x + w, y + h}, T.line);
    return h + 1;
}

// ---- 대화 상자 ----
float Editor::pickRow(const wstring& id, const Window& w, R r, bool on, bool off, Fn pick, wchar_t letter, bool many) {
    App& A = *g_app;
    if (on) fill(r, T.panel2, 7);
    else if (!off && hot(r)) fill(r, T.hover, 7);
    if (const R c{r.x + 10, r.y + (r.h - 16) / 2, 16, 16}; many) {
        fill(c, on ? T.on : T.field, 4);
        on ? glyph("ck", c.x + 2, c.y + 2, 12, T.white) : frame(c, T.line2, 1.5f, 4);
    } else radio({r.x + 10, r.y, 16, r.h}, on);
    drawWinIcon(*this, w, {r.x + 37, r.y + (r.h - 20) / 2, 20, 20});
    float e = r.r() - 10;
    if (letter) {
        e -= 22;
        const R t{e, r.y + (r.h - 22) / 2, 22, 22};
        letter == kMinTag ? drawMinTag(*this, t) : tag(letter, t);
        e -= 10;
    }
    e -= 46;
    drawLocator(*this, w, {e, r.y + (r.h - 28) / 2, 46, 28});
    text(A.engine.label(w), {r.x + 68, r.y + 6, e - r.x - 78, 20}, fBold, off ? T.ink3 : T.ink);
    text(w.path.empty() ? A.engine.where(w) : w.path, {r.x + 68, r.y + 26, e - r.x - 78, 18}, fSmall, T.ink3);
    if (off) fill(r, T.panel.alpha(.5f));
    else hit(id, r, pick, {});
    return r.h + 1;
}
static void closeSettings() {
    App& A = *g_app;
    A.stopCapture();
    if (A.dlg.tab == 3 && !A.dlg.err.empty()) return A.dlg.err.clear();  // 저장하지 못한 이름을 알아볼 수 있게 한 번은 유지
    A.dlg = {};
}
void Editor::dialog(R all) {
    App& A = *g_app;
    Dialog& d = A.dlg;
    fill(all, Color{0x061416}.alpha(.55f));
    HitOpt block;
    block.focus = false;
    const bool set = d.type == Dialog::Settings, guide = d.type == Dialog::Help;
    auto close = [] { g_app->dlg = {}; };
    hit(L"d:dim", all, set ? Fn(closeSettings) : Fn(close), block);  // 바깥을 누르면 취소와 같음
    float w = std::min(set || guide ? 720.f : 500.f, all.w - 32), in = w - 44, maxBody = all.h - 32 - 60 - 62;
    // 내용 높이는 종류별로 계산
    float bh = 0, bodyText = d.body.empty() ? 0 : measure(d.body, fBody, in).height + 14;
    auto here = A.engine.hereWins();
    wstring intro;
    const auto asks = d.type == Dialog::Match ? A.engine.choices(A.draft(), d.match.vague) : std::vector<Choice>{};
    auto askH = [](const Choice& c) { return 42 + c.cand.size() * 51.f + (c.many() ? 0 : 41) + 7 + 12; };
    switch (d.type) {
        case Dialog::Settings: bh = std::min(470.f - 122, maxBody); break;
        case Dialog::Help: bh = std::min(452.f, maxBody); break;
        case Dialog::Confirm: bh = bodyText + 4; break;
        case Dialog::Name: bh = 40.f + (d.err.empty() ? 0 : 24); break;
        case Dialog::Icon: bh = 328.f + (d.err.empty() ? 0 : 24); break;
        case Dialog::AddNum: bh = 154.f + (d.err.empty() ? 0 : 44); break;
        case Dialog::Pick:
            if (d.replace) intro = L"기존 창은 연결만 해제되고 지금 위치에 그대로 있습니다.";
            bh = (intro.empty() ? 0 : 34) + (here.empty() ? 80 : here.size() * 51.f) + 8;
            break;
        case Dialog::Match:
            intro = L"자동으로 정할 수 없는 자리가 있습니다. 위치를 보고 원하는 창을 고르세요.";
            bh = 34;
            for (auto& c : asks) bh += askH(c) + 5;
            break;
        case Dialog::Notes:
            intro = A.notesMsg;
            bh = 34;
            for (auto& n : A.notes) bh += std::max(24.f, measure(n.text, fBody, in - n.areas.size() * 33).height) + 23;
            break;
        default: break;
    }
    bh = std::min(bh, maxBody);
    float h = 60 + bh + 62;
    R b{(all.w - w) / 2, std::max(8.f, (all.h - h) / 2), w, h};
    fill({b.x, b.y + 4, b.w, b.h}, T.black.alpha(.28f), 11), fill(b, T.panel, 10);
    if (T.dark) frame(b, T.line2, 1, 10);
    hit(L"d:bg", b, nullptr, block);
    float x = b.x + 22, y = b.y + 54;
    text(d.title, {x, b.y + 18, in, 28}, fTitle, T.ink);
    auto err = [&](float ey) { if (!d.err.empty()) text(d.err, {x, ey, in, 40}, fSmall, T.danger, kWrap | kTop); };
    struct F { const wchar_t* t; Btn k; Fn f; bool on; };
    std::vector<F> ft;
    if (set) return settings(b);
    if (guide) return help(b);
    if (d.type == Dialog::Confirm) {
        text(d.body, {x, y, in, bodyText}, fBody, T.ink2, kWrap | kTop);
        for (auto& k : d.btns) ft.push_back({k.text.c_str(), k.kind, [f = k.run] { g_app->dlg = {}; f(); }, true});
    } else if (d.type == Dialog::Name) {
        Fn ok = [] {
            App& A = *g_app;
            wstring v = A.dlg.value;
            while (!v.empty() && std::iswspace(v.back())) v.pop_back();
            while (!v.empty() && std::iswspace(v.front())) v.erase(0, 1);
            A.dlg.err = A.dlg.check ? A.dlg.check(v) : v.empty() ? L"이름을 입력하세요." : L"";
            if (!A.dlg.err.empty()) return;
            auto f = A.dlg.ok;
            A.dlg = {}, f(v), A.redraw();
        };
        Field f;
        f.max = d.max, f.hint = d.hint, f.change = [](const wstring& s) { g_app->dlg.value = s; }, f.enter = ok;
        field(L"d:name", {x, y, in, 32}, d.value, f);
        err(y + 38);
        ft = {{L"취소", Btn::Normal, close, true}, {L"확인", Btn::Primary, ok, true}};
    } else if (d.type == Dialog::Icon) {
        iconPicker(x, y, in);
        err(y + 328);
        ft = {{L"닫기", Btn::Normal, close, true}};
    } else if (d.type == Dialog::AddNum) {
        const Monitor* m = A.engine.mon(d.mon);
        if (!m) m = A.engine.primary();
        if (!m) { A.dlg = {}; return; }
        text(m->name + L"에서 쓸 수 있는 범위는 " + size(m->work.w, m->work.h) + L"입니다.", {x, y, in, 20}, fBody, T.ink2);
        combo(L"d:mon", {x, y + 34, in, 32}, m->name, [] {
            std::vector<MenuItem> v;
            for (auto& m : g_app->engine.mons) v.push_back({m.name, nullptr, [id = m.id] { g_app->dlg.mon = id, g_app->dlg.err.clear(), g_app->redraw(); }, m.id == g_app->dlg.mon});
            return v;
        });
        Fn ok = [id = m->id] {
            App& A = *g_app;
            auto m = A.engine.mon(id);
            int v[4];
            bool good = m != nullptr;
            for (int i = 0; i < 4 && good; ++i) { auto n = number(A.dlg.num[i]); good = n.has_value(); if (n) v[i] = std::lround(*n); }
            if (!m) return;
            if (!good || v[0] < 0 || v[1] < 0 || v[2] < kMinW || v[3] < kMinH || v[0] + v[2] > m->work.w || v[1] + v[3] > m->work.h) {
                A.dlg.err = m->name + L"에서 쓸 수 있는 범위는 " + size(m->work.w, m->work.h) + L"이고, 영역은 " + size(kMinW, kMinH) + L" 이상이어야 합니다.";
                return;
            }
            A.dlg = {}, A.addArea(id, {v[0], v[1], v[2], v[3]}), A.redraw();
        };
        static const wchar_t* names[] = {L"왼쪽", L"위", L"너비", L"높이"};
        for (int i = 0; i < 4; ++i) {
            Field f;
            f.label = names[i], f.suffix = L"px", f.number = true, f.max = 8, f.change = [i](const wstring& s) { g_app->dlg.num[i] = s, g_app->dlg.err.clear(); }, f.enter = ok;
            field(L"d:n" + to_wstring(i), {x + (i % 2) * (in / 2 + 4), y + 74 + (i / 2) * 40, in / 2 - 4, 32}, d.num[i], f);
        }
        err(y + 156);
        ft = {{L"취소", Btn::Normal, close, true}, {L"추가", Btn::Primary, ok, true}};
    } else {
        const float side = d.type == Dialog::Match ? 8.f : 12.f;
        R box{b.x + side, y, b.w - 2 * side, bh};
        float y0 = y - scroll(L"d", box), yy = y0;
        if (!intro.empty()) text(intro, {x, yy, in, 20}, fBody, T.ink2), yy += 34;
        if (d.type == Dialog::Pick) {
            for (auto w1 : here) {
                auto [a, s] = A.engine.linkOf(A.draft(), w1->key);
                const int at = a ? a->id : s ? kMinTray : 0;
                yy += pickRow(L"d:p" + to_wstring(w1->key.hwnd), *w1, {x, yy, in, 50}, d.win == w1->key, at == d.area, [k = w1->key] { g_app->dlg.win = k; }, a ? a->letter : s ? kMinTag : 0);
            }
            if (here.empty()) text(L"열려 있는 창이 없습니다.", {x, yy, in, 60}, fBody, T.ink3, kCenter), yy += 80;
            ft = {{L"취소", Btn::Normal, close, true}, {d.replace ? L"교체" : L"넣기", Btn::Primary, [] { Dialog d = g_app->dlg; g_app->dlg = {}; g_app->assign(d.area, d.win, d.slot); }, (bool)d.win}};
        } else if (d.type == Dialog::Match) {
            for (auto& c : asks) {
                const Area* a = A.area(c.area);
                const bool many = c.many();
                const int slot = c.slots[0];
                int nth = 0, same = 0;
                for (auto& o : asks) if (o.area == c.area) { ++same; if (&o == &c) nth = same; }
                auto& got = d.pick[slot];
                const float ch0 = askH(c) - 12;
                if (&c != &asks.back()) line({x, yy + ch0 + 4}, {x + in, yy + ch0 + 4}, T.line);
                a ? tag(a->letter, {x, yy + 11, 22, 22}) : drawMinTag(*this, {x, yy + 11, 22, 22});
                float tw = 0;
                if (many) {
                    const int more = (int)got.size() - (int)c.slots.size();
                    const wstring n = got.empty() ? L"여러 개 선택 가능" : to_wstring(got.size()) + L"개 선택" + (more > 0 ? L", 자리 " + to_wstring(more) + L"개 추가" : L"");
                    tw = width(n, fSmall) + 12, text(n, {x + in - tw, yy + 11, tw, 22}, fSmall, T.ink3, kRight);
                }
                text((a ? L"" : L"최소화할 ") + A.programName(c.exe) + (many ? c.kw.empty() ? L"" : L", 제목에 ‘" + c.kw + L"’" : same > 1 ? L", " + to_wstring(nth) + L"번째 자리" : L""), {x + 32, yy + 11, in - 32 - tw, 22}, fBold, T.ink);
                float ry = yy + 42;
                for (auto k : c.cand) {
                    auto v = A.engine.win(k);
                    if (!v) continue;
                    const bool on = std::find(got.begin(), got.end(), k) != got.end();
                    const bool used = !on && std::any_of(d.pick.begin(), d.pick.end(), [&](auto& p) { return std::find(p.second.begin(), p.second.end(), k) != p.second.end() && p.first != slot; });
                    ry += pickRow(L"d:m" + to_wstring(slot) + L":" + to_wstring(k.hwnd), *v, {x - 10, ry, in + 20, 50}, on, used, [slot, k, many] {
                        auto& p = g_app->dlg.pick[slot];
                        if (!many) p = {k};
                        else if (!std::erase(p, k)) p.push_back(k);
                    }, 0, many);
                }
                if (!many) {
                    R e{x - 10, ry, in + 20, 40};
                    if (got.empty()) fill(e, T.panel2, 7);
                    else if (hot(e)) fill(e, T.hover, 7);
                    radio({e.x + 10, e.y, 16, e.h}, got.empty()), text(L"비워 두기", {e.x + 37, e.y, 200, e.h}, fBody, T.ink);
                    hit(L"d:e" + to_wstring(slot), e, [slot] { g_app->dlg.pick.erase(slot); });
                }
                yy += ch0 + 12;
            }
            ft = {{L"취소", Btn::Normal, close, true}, {L"선택한 창으로 적용", Btn::Primary, [] {
                App& A = *g_app;
                Dialog d = A.dlg;
                A.dlg = {};
                const auto left = A.engine.choose(A.draft(), d.match.vague, d.pick);
                A.finishApply(A.draft(), d.match.sure, left, true);
            }, true}};
        } else if (d.type == Dialog::Notes) {
            for (auto& n : A.notes) {
                line({x, yy}, {x + in, yy}, T.line);
                float tx = x;
                for (wchar_t c : n.areas) tag(c, {tx, yy + 11, 22, 22}), tx += 33;
                float th = std::max(24.f, measure(n.text, fBody, x + in - tx).height);
                text(n.text, {tx, yy + 11, x + in - tx, th}, fBody, T.ink, kWrap | (th > 24 ? kTop : 0));
                yy += th + 23;
            }
            std::vector<int> big;
            for (auto& n : A.notes)
                if (auto a = A.area(n.area); a && A.engine.canGrow(A.draft(), *a) && std::find(big.begin(), big.end(), n.area) == big.end()) big.push_back(n.area);
            if (!big.empty()) ft.push_back({L"영역을 창 크기에 맞추기", Btn::Normal, [big] { g_app->dlg = {}; g_app->fitToWindows(big); }, true});
            ft.push_back({L"확인", Btn::Primary, close, true});
        }
        endScroll(yy - y0);
    }
    float fx = b.r() - 22;
    for (auto i = ft.rbegin(); i != ft.rend(); ++i) {
        float bw = width(i->t, fBold) + 36;
        fx -= bw;
        button(L"d:b" + to_wstring(i - ft.rbegin()), {fx, b.b() - 48, bw, 32}, i->t, i->k, i->f, i->on);
        fx -= 8;
    }
}
void Editor::iconPicker(float x, float y, float w) {
    static const wchar_t* const all[] = {
        L"💼", L"📊", L"📈", L"📝", L"📅", L"📧", L"📞", L"📁", L"📚", L"📌", L"✏️", L"🖨️",
        L"💻", L"🖥️", L"⌨️", L"🖱️", L"⚙️", L"🔧", L"🧪", L"🎨", L"📷", L"🎬", L"🎧", L"🎙️",
        L"🎮", L"🕹️", L"🎵", L"📺", L"🍿", L"⚽", L"🏃", L"🎸", L"🎲", L"🧩", L"🚗", L"✈️",
        L"🏠", L"🏢", L"🏫", L"☕", L"🍚", L"🛒", L"💰", L"💬", L"🌐", L"🔍", L"🔒", L"⏰",
        L"⭐", L"❤️", L"🔥", L"⚡", L"✅", L"🚀", L"🎯", L"💡", L"🌙", L"☀️", L"🌱", L"🐶",
        L"1️⃣", L"2️⃣", L"3️⃣", L"4️⃣", L"5️⃣", L"🔴", L"🟠", L"🟡", L"🟢", L"🔵", L"🟣", L"⚫"};
    constexpr int kCols = 12, n = (int)std::size(all);
    const Layout& l = g_app->draft();
    // 처음 상태인 배치 그림
    const R own{x - 10, y, w + 20, 42};
    if (hot(own)) fill(own, T.hover, 6);
    drawLayout(*this, l, {x, y + 6, 46, 30}, false);
    text(L"배치 그림으로 표시", {x + 58, y, w - 90, 42}, fBody, T.ink);
    if (l.icon.empty()) glyph("ck", x + w - 18, y + 13, 16, T.ink);
    HitOpt o;
    o.key = [this](UINT vk) { if (vk != VK_DOWN) return false; focus(L"d:em0"); return true; };
    hit(L"d:thumb", own, [] { g_app->setIcon(L""); }, o);
    line({x, y + 49}, {x + w, y + 49}, T.line);
    const float s = w / kCols;
    for (int i = 0; i < n; ++i) {
        const R c{x + i % kCols * s, y + 56 + i / kCols * 38.f, s, 38};
        const bool on = l.icon == all[i];
        if (on || hot(c)) fill(c.in(1), on ? T.press : T.hover, 6);
        if (on) frame(c.in(1), T.on, 2, 6);
        emoji(all[i], c, 20);
        o.key = [this, i](UINT vk) {
            const int to = i + (vk == VK_LEFT ? -1 : vk == VK_RIGHT ? 1 : vk == VK_UP ? -kCols : vk == VK_DOWN ? kCols : 0);
            if (to == i) return false;
            if (to < n) focus(to < 0 ? L"d:thumb" : L"d:em" + to_wstring(to));
            return true;
        };
        hit(L"d:em" + to_wstring(i), c, [i] { g_app->setIcon(all[i]); }, o);
    }
    // 목록에 없는 이모지
    Fn ok = [] {
        App& A = *g_app;
        const wstring e = oneEmoji(A.dlg.value);
        if (e.empty()) A.dlg.err = L"이모지를 하나만 입력하세요.";
        else A.setIcon(e);
    };
    Field f;
    f.hint = L"다른 이모지. Windows 키와 마침표(.)를 함께 눌러 입력", f.change = [](const wstring& s) { g_app->dlg.value = s, g_app->dlg.err.clear(); }, f.enter = ok;
    field(L"d:emoji", {x, y + 292, w - 72, 32}, g_app->dlg.value, f);
    button(L"d:emok", {x + w - 64, y + 292, 64, 32}, L"지정", Btn::Normal, ok, !g_app->dlg.value.empty());
}
void Editor::sideTabs(R b, const std::vector<NavTab>& tabs, bool lastBelow) {
    const float top = b.y + 54, bot = b.b() - 62;
    for (int i = 0; i < (int)tabs.size(); ++i) {
        R t{b.x + 10, top + 6 + i * 36, 152, 34};
        if (lastBelow && i + 1 == (int)tabs.size()) t.y = std::max(t.y, bot - 36);
        const bool on = g_app->dlg.tab == i;
        if (on) fill(t, T.panel2, 6);
        else if (hot(t)) fill(t, T.hover, 6);
        glyph(tabs[i].glyph, t.x + 12, t.y + 9, 16, T.ink);
        text(tabs[i].text, {t.x + 37, t.y, t.w - 40, t.h}, {13, on ? 600 : 400}, T.ink);
        hit(L"d:t" + to_wstring(i), t, [i] { g_app->stopCapture(), g_app->dlg.tab = i, g_app->dlg.license = 0, g_app->dlg.err.clear(); });
    }
    line({b.x + 172, top}, {b.x + 172, bot}, T.line);
}
// 실행 파일에 넣어 둔 라이선스 원문
static wstring licenseText(int id) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    HGLOBAL g = r ? LoadResource(nullptr, r) : nullptr;
    auto p = g ? (const char*)LockResource(g) : nullptr;
    return p ? wide(std::string(p, SizeofResource(nullptr, r))) : L"";
}
float Editor::about(float x, float y, float w) {
    Dialog& d = g_app->dlg;
    static const struct { const wchar_t *name, *use, *type; int text; } libs[] = {
        {L"Microsoft C++ Standard Library", L"프로그램 실행에 사용", L"Apache License 2.0 (LLVM 예외 포함)", 101},
        {L"Inno Setup", L"설치 프로그램에 사용", L"Inno Setup License", 102}};
    if (d.license) {
        auto& l = libs[d.license - 1];
        button(L"d:licback", {x - 8, y + 4, 72, 30}, L"목록", Btn::Flat, [] { g_app->dlg.license = 0; }, true, "back");
        text(l.name, {x + 74, y + 4, w - 74, 30}, fHead, T.ink);
        const wstring s = licenseText(l.text);
        const float h = measure(s, fSmall, w).height;
        text(s, {x, y + 44, w, h}, fSmall, T.ink2, kWrap | kTop);
        return y + 44 + h + 16;
    }
    logo(x, y + 13, 34);
    text(L"duruduru", {x + 48, y + 8, w - 48, 24}, {16, 600}, T.ink);
    text(L"버전 " L"" DD_VERSION, {x + 48, y + 32, w - 48, 20}, fBody, T.ink2);
    y += 76;
    text(L"오픈소스 라이선스", {x, y, w, 20}, fHead, T.ink);
    text(L"duruduru는 아래 오픈소스 소프트웨어를 사용합니다.", {x, y + 24, w, 18}, fSmall, T.ink3), y += 54;
    for (int i = 0; i < (int)std::size(libs); ++i) {
        line({x, y}, {x + w, y}, T.line);
        text(libs[i].name, {x, y + 9, w - 100, 20}, fBold, T.ink);
        text(wstring(libs[i].type) + L", " + libs[i].use, {x, y + 30, w - 100, 18}, fSmall, T.ink3);
        button(L"d:lic" + to_wstring(i + 1), {x + w - 86, y + 16, 86, 26}, L"전문 보기", Btn::Mini, [i] { g_app->dlg.license = i + 1; });
        y += 58;
    }
    return y;
}
void Editor::settings(R b) {
    App& A = *g_app;
    Dialog& d = A.dlg;
    sideTabs(b, {{"keys", L"단축키"}, {"tpl", L"레이아웃 단축키"}, {"tune", L"일반"}, {"mon", L"모니터 이름"}, {"info", L"버전 및 라이선스"}}, true);
    float top = b.y + 54, bot = b.b() - 62;
    R box{b.x + 173, top, b.w - 175, bot - top};
    float x = b.x + 194, w = b.w - 216, y0 = top - scroll(L"set" + to_wstring(d.tab) + (d.license ? L":" + to_wstring(d.license) : L""), box), y = y0;
    if (d.tab < 2) {
        bool any = false;
        for (auto& k : A.keys())
            if (k.id[0] == (d.tab ? L'p' : L'c')) y += keyRow(k, x, y, w), any = true;
        if (!d.tab) button(L"d:kreset", {x, y + 12, 168, 26}, L"기본 단축키로 되돌리기", Btn::Mini, [] { App& A = *g_app; A.stopCapture(), A.set.keys = Settings::defaults(), A.persist(), A.updateKeys(true); }), y += 50;
        else if (!any) text(L"레이아웃을 저장하면 바로 적용하는 단축키를 지정할 수 있습니다.", {x, y + 24, w, 44}, fBody, T.ink3, kCenter | kWrap), y += 80;
    } else if (d.tab == 4) {
        y = about(x, y, w);
    } else if (d.tab == 3) {
        text(L"비워 두면 원래 이름으로 표시합니다.", {x, y + 8, w, 20}, fSmall, T.ink3), y += 36;
        for (auto& id : A.viewable()) {
            const Monitor m = A.engine.monInfo(A.draft(), id);
            const bool bad = d.mon == id && !d.err.empty();
            const float fw = std::min(210.f, w * .5f);
            line({x, y}, {x + w, y}, T.line);
            text(m.real, {x, y + 7, w - fw - 14, 20}, fBody, T.ink);
            text(size(m.full.w, m.full.h) + (A.engine.on(id) ? L"" : L", 연결 안 됨"), {x, y + 27, w - fw - 14, 18}, fSmall, T.ink3);
            Field f;
            f.hint = m.real, f.max = kNickMax;
            f.commit = [id](const wstring& t0) {
                wstring t = t0;
                while (!t.empty() && std::iswspace(t.back())) t.pop_back();
                while (!t.empty() && std::iswspace(t.front())) t.erase(0, 1);
                App& A = *g_app;
                const wstring e = A.renameMon(id, t);
                if (A.dlg.type == Dialog::Settings) A.dlg.mon = id, A.dlg.err = e;
            };
            field(L"d:mn" + id, {x + w - fw, y + 10, fw, 32}, m.name == m.real ? L"" : m.name, f);
            y += 52;
            if (bad) text(d.err, {x, y - 2, w, 20}, fSmall, T.danger, kRight), y += 24;
        }
    } else {
        text(L"닫기 버튼을 누르면", {x, y, w - 210, 50}, fBody, T.ink);
        combo(L"d:close", {x + w - 200, y + 9, 200, 32}, A.set.closeExits ? L"duruduru 종료" : L"숨기고 계속 실행", [] {
            auto f = [](bool v) { return [v] { g_app->set.closeExits = v, g_app->persist(), g_app->redraw(); }; };
            return std::vector<MenuItem>{{L"숨기고 계속 실행", nullptr, f(false), !g_app->set.closeExits}, {L"duruduru 종료", nullptr, f(true), g_app->set.closeExits}};
        });
        line({x, y + 50}, {x + w, y + 50}, T.line), y += 51;
        text(L"되돌릴 수 있는 횟수", {x, y + 6, w - 110, 20}, fBody, T.ink), text(L"1회부터 50회까지", {x, y + 26, w - 110, 18}, fSmall, T.ink3);
        Field f;
        f.suffix = L"회", f.number = true, f.max = 3;
        f.commit = [](const wstring& s) {
            App& A = *g_app;
            if (auto v = number(s)) A.set.hist = std::clamp((int)std::lround(*v), 1, 50), A.engine.histMax = A.set.hist, A.engine.trimHistory(), A.persist();
        };
        field(L"d:hist", {x + w - 92, y + 9, 92, 32}, to_wstring(A.set.hist), f);
        line({x, y + 50}, {x + w, y + 50}, T.line), y += 51;
        const Boot boot = A.autoStart();
        text(L"Windows를 시작할 때 자동 실행", {x, y + 6, w - 60, 20}, fBody, T.ink), text(boot == Boot::Blocked ? L"Windows 설정에서 꺼져 있습니다" : L"창을 자동으로 옮기지는 않습니다", {x, y + 26, w - 60, 18}, fSmall, T.ink3);
        toggle(L"d:boot", {x + w - 34, y + 15, 34, 20}, boot == Boot::On, [](bool on) { g_app->setAutoStart(on); });
        y += 51;
    }
    endScroll(y - y0);
    button(L"d:done", {b.r() - 22 - 62, b.b() - 48, 62, 32}, L"완료", Btn::Primary, closeSettings);
    iconBtn(L"d:x", {b.r() - 44, b.y + 18, 28, 28}, "x", L"닫기", closeSettings);
}

}  // namespace dd

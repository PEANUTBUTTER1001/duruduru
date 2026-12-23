#include "surface.h"

#include <windows.h>

#include <commctrl.h>
#include <dwmapi.h>
#include <windowsx.h>

#include <cmath>

namespace dd {
using std::wstring;

static D2D1_COLOR_F col(Color c) { return {(c.rgb >> 16 & 255) / 255.f, (c.rgb >> 8 & 255) / 255.f, (c.rgb & 255) / 255.f, c.a}; }
static D2D1_RECT_F rc(R r) { return {r.x, r.y, r.r(), r.b()}; }
static COLORREF gdi(Color c) { return RGB(c.rgb >> 16 & 255, c.rgb >> 8 & 255, c.rgb & 255); }

// ---- 창 ----
bool Surface::create(const wchar_t* cls, const wchar_t* title, DWORD style, DWORD ex, HWND owner, bool shadow) {
    WNDCLASSEXW c{sizeof c};
    c.style = CS_DBLCLKS | (shadow ? CS_DROPSHADOW : 0), c.lpfnWndProc = proc, c.hInstance = GetModuleHandleW(nullptr), c.lpszClassName = cls;
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.hIcon = LoadIconW(c.hInstance, MAKEINTRESOURCEW(1));
    c.hIconSm = (HICON)LoadImageW(c.hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    RegisterClassExW(&c);
    HWND h = CreateWindowExW(ex, cls, title, style | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 400, 300, owner, nullptr, c.hInstance, this);
    if (!h) return false;
    if (isWin11()) {
        int round = 2;  // DWMWCP_ROUND
        DwmSetWindowAttribute(h, 33, &round, sizeof round);
    }
    return true;
}
Surface::~Surface() {
    if (h_) DestroyWindow(h_);
    if (editBrush_) DeleteObject(editBrush_);
}
#ifdef DD_TEST_HOOKS
// 화면 시험 중 사용자가 다른 프로그램을 쓰면 열어 둔 메뉴·입력란·단축키 입력이 닫히므로, 이 앱의 창으로 바뀐 경우만 처리
static bool leftApp(HWND to) { return GetWindowThreadProcessId(to, nullptr) != GetCurrentThreadId(); }
#endif
LRESULT CALLBACK Surface::proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto s = (Surface*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (m == WM_NCCREATE) {
        s = (Surface*)((CREATESTRUCTW*)l)->lpCreateParams;
        s->h_ = h, s->dpi_ = (float)GetDpiForWindow(h);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)s);
    }
    if (!s) return DefWindowProcW(h, m, w, l);
#ifdef DD_TEST_HOOKS
    if (m == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE && leftApp((HWND)l)) return 0;
#endif
    LRESULT r = s->onMessage(m, w, l);
    if (m == WM_NCDESTROY) s->h_ = nullptr, s->tipWnd_ = nullptr, SetWindowLongPtrW(h, GWLP_USERDATA, 0);
    return r;
}
LRESULT Surface::onMessage(UINT m, WPARAM w, LPARAM l) { return base(m, w, l); }
R Surface::client() const {
    RECT r{};
    GetClientRect(h_, &r);
    return {0, 0, r.right / scale(), r.bottom / scale()};
}
POINT Surface::toScreen(Pt p) const {
    POINT o{(LONG)std::lround(p.x * scale()), (LONG)std::lround(p.y * scale())};
    ClientToScreen(h_, &o);
    return o;
}
void Surface::freeGraphics() { bmps_.clear(), brush_.Reset(), rt_.Reset(); }

// 그래픽 드라이버를 올리지 않아 상주 메모리가 작은 소프트웨어 방식 사용
void Surface::paint() {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h_, &ps);
    RECT cr;
    GetClientRect(h_, &cr);
    auto& f = Factories::get();
    if (!rt_) {
        auto p = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
        f.d2d->CreateDCRenderTarget(&p, &rt_);
        if (rt_) rt_->CreateSolidColorBrush(col({0}), &brush_);
        if (!round_) {
            auto r = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
            f.d2d->CreateStrokeStyle(r, nullptr, 0, &round_);
            auto d = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_MITER, 10, D2D1_DASH_STYLE_CUSTOM);
            float v[] = {3, 2.5f};
            f.d2d->CreateStrokeStyle(d, v, 2, &dash_);
        }
    }
    if (rt_ && cr.right > 0 && cr.bottom > 0 && SUCCEEDED(rt_->BindDC(dc, &cr))) {
        inPaint_ = true;
        rt_->SetDpi(dpi_, dpi_);
        rt_->BeginDraw();
        rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        hits_.clear(), clips_.clear(), scroll_.clear();
#ifdef DD_TEST_HOOKS
        texts_.clear();
#endif
        edit_.seen = false;
        build();
        if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) freeGraphics(), redraw();
        inPaint_ = false;
        if (edit_.h && !edit_.seen) PostMessageW(h_, WM_APP + 90, 0, 0);
        if (!wantEdit_.empty() && !edit_.h) wantEdit_.clear();
    }
    EndPaint(h_, &ps);
}

// ---- 그리기 ----
ID2D1SolidColorBrush* Surface::brush(Color c) { brush_->SetColor(col(c)); return brush_.Get(); }
void Surface::fill(R r, Color c, float rad) {
    if (rad > 0) rt_->FillRoundedRectangle({rc(r), rad, rad}, brush(c));
    else rt_->FillRectangle(rc(r), brush(c));
}
void Surface::frame(R r, Color c, float w, float rad, bool dash) {
    r = r.in(w / 2);
    auto st = dash ? dash_.Get() : nullptr;
    if (rad > 0) rt_->DrawRoundedRectangle({rc(r), rad - w / 2, rad - w / 2}, brush(c), w, st);
    else rt_->DrawRectangle(rc(r), brush(c), w, st);
}
void Surface::line(Pt a, Pt b, Color c, float w) { rt_->DrawLine({a.x, a.y}, {b.x, b.y}, brush(c), w); }
void Surface::dot(Pt c, float r, Color f) { rt_->FillEllipse({{c.x, c.y}, r, r}, brush(f)); }
static Com<IDWriteTextLayout> layout(const wstring& s, Font f, float w, float h, int flags) {
    Com<IDWriteTextLayout> l;
    auto& x = Factories::get();
    x.dw->CreateTextLayout(s.c_str(), (UINT32)s.size(), x.format(f), std::max(0.f, w), std::max(0.f, h), &l);
    if (l) {
        l->SetWordWrapping(flags & kWrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        l->SetTextAlignment(flags & kCenter ? DWRITE_TEXT_ALIGNMENT_CENTER : flags & kRight ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING);
        l->SetParagraphAlignment(flags & kTop ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR : DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (flags & kWrap) l->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, f.size * 1.5f, f.size * 1.15f);
    }
    return l;
}
void Surface::text(const wstring& s, R r, Font f, Color c, int flags) {
    if (r.w <= 1 || s.empty()) return;
#ifdef DD_TEST_HOOKS
    texts_.push_back(s + (f.size > 0 && !(flags & kWrap) && measure(s, f).width > r.w + 1 ? L"\t잘림" : L""));
#endif
    if (auto l = layout(s, f, r.w, r.h, flags)) rt_->DrawTextLayout({r.x, r.y}, l.Get(), brush(c), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}
void Surface::emoji(const wstring& s, R r, float size) {
#ifdef DD_TEST_HOOKS
    texts_.push_back(s);
#endif
    auto l = layout(s, {size, 400}, r.w, r.h, kCenter);
    if (!l) return;
    l->SetFontFamilyName(L"Segoe UI Emoji", {0, (UINT32)s.size()});
    Com<IDWriteInlineObject> none;
    DWRITE_TRIMMING t{DWRITE_TRIMMING_GRANULARITY_NONE, 0, 0};
    l->SetTrimming(&t, none.Get());
    rt_->DrawTextLayout({r.x, r.y}, l.Get(), brush(T.ink), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}
D2D1_SIZE_F Surface::measure(const wstring& s, Font f, float w) {
    auto l = layout(s, f, w, 10000, kWrap | kTop);
    DWRITE_TEXT_METRICS m{};
    if (l) l->GetMetrics(&m);
    return {m.widthIncludingTrailingWhitespace, m.height};
}
void Surface::glyph(const char* n, float x, float y, float size, Color c) {
    if (!strcmp(n, "logo")) return logo(x, y, size);
    auto g = Factories::get().path(glyphPath(n));
    float k = size / 16, w = !strcmp(n, "dots") ? 2.2f : !strcmp(n, "ck") ? 1.7f : !strcmp(n, "min") || !strcmp(n, "max") || !strcmp(n, "rest") ? 1.1f : 1.4f;
    D2D1_MATRIX_3X2_F old;
    rt_->GetTransform(&old);
    rt_->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(x, y) * *D2D1::Matrix3x2F::ReinterpretBaseType(&old));
    rt_->DrawGeometry(g, brush(c), w, round_.Get());
    rt_->SetTransform(old);
}
void Surface::logo(float x, float y, float s) {
    auto src = Factories::get().logo((int)std::lround(s * scale()));
    if (!src) return;
    auto& b = bmps_[src];
    if (!b) rt_->CreateBitmapFromWicBitmap(src, nullptr, &b);
    if (b) rt_->DrawBitmap(b.Get(), rc({x, y, s, s}));
}
void Surface::appIcon(const wstring& path, const wstring& appId, R r) {
    auto src = Factories::get().appIcon(path, appId);
    if (!src) return glyph("app", r.x, r.y, r.w, r.w > 0 ? Color{0x7f8c8a} : T.ink3);
    auto& b = bmps_[src];
    if (!b) rt_->CreateBitmapFromWicBitmap(src, nullptr, &b);
    if (b) rt_->DrawBitmap(b.Get(), rc(r), 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}
void Surface::pushClip(R r) {
    if (!clips_.empty()) r = r.clip(clips_.back());
    clips_.push_back(r);
    rt_->PushAxisAlignedClip(rc(r), D2D1_ANTIALIAS_MODE_ALIASED);
}
void Surface::popClip() { clips_.pop_back(), rt_->PopAxisAlignedClip(); }

// ---- 부품 ----
bool Surface::hot(R r) const {
    if (modal || dragMove_) return false;
    if (!clips_.empty()) r = r.clip(clips_.back());
    return r.has(mouse_);
}
void Surface::hit(const wstring& id, R r, Fn click, HitOpt o) {
    if (modal) return;
    if (ringOn_ && focus_ == id && !o.noRing && GetFocus() == h_) frame({r.x - 3, r.y - 3, r.w + 6, r.h + 6}, T.focus, 2, o.ring + 2);
    Hit h{id, scroll_, clips_.empty() ? r : r.clip(clips_.back()), r, std::move(click), std::move(o)};
    hits_.push_back(std::move(h));
}
void Surface::button(const wstring& id, R r, const wstring& label, Btn k, Fn click, bool on, const char* g, const wstring& tip) {
    bool h = on && hot(r), p = h && down_ == id;
    float rad = 6;
    Color ink = on ? T.ink : T.ink3.alpha(.7f);
    Font f = fBold;
    switch (k) {
        case Btn::Primary: fill(r, on ? (h ? T.cta2 : T.cta) : T.press, rad), ink = on ? T.onCta : T.ink3; break;
        case Btn::Danger: fill(r, T.danger.alpha(h ? .88f : 1), rad), ink = T.panel; break;
        case Btn::Flat: if (h) fill(r, p ? T.press : T.hover, rad); break;
        case Btn::Link: if (h) fill(r, p ? T.press : T.hover, rad); ink = T.loc; break;
        case Btn::OnBrand: if (h) fill(r, T.brand2, rad); ink = T.onBrand.alpha(on ? 1 : .35f), f = fBody; break;
        case Btn::OnBrandActive: fill(r, T.cta, rad), ink = T.onCta; break;
        case Btn::Mini: f = fSmallB; [[fallthrough]];
        default: fill(r, p ? T.press : h ? T.hover : T.panel, rad), frame(r, T.line2, 1, rad);
    }
    float tw = label.empty() ? 0 : width(label, f), gw = g ? 16 + (label.empty() ? 0.f : 7.f) : 0, x = r.x + (r.w - tw - gw) / 2;
    if (g) glyph(g, x, r.y + (r.h - 16) / 2, 16, ink);
    text(label, {x + gw, r.y, std::min(tw + 2, r.r() - x - gw), r.h}, f, ink);
    if (on) hit(id, r, std::move(click), {tip});
}
void Surface::iconBtn(const wstring& id, R r, const char* g, const wstring& tip, Fn click, bool on, Color c) {
    bool h = on && hot(r);
    if (h) fill(r, c.a ? T.brand2 : T.ink.alpha(.075f), 6);  // 강조된 줄 위에서도 구분되도록 반투명 사용
    Color ink = c.a ? c : h ? T.ink : T.ink2;
    glyph(g, r.x + (r.w - 16) / 2, r.y + (r.h - 16) / 2, 16, on ? ink : ink.alpha(.3f));
    if (on) hit(id, r, std::move(click), {tip});
}
void Surface::seg(const wstring& id, R r, const std::vector<wstring>& names, int sel, std::function<void(int)> pick, bool brand, Font f) {
    float x = r.x + 2, w = (r.w - 4) / names.size();
    for (int i = 0; i < (int)names.size(); ++i) {
        R c{x, r.y + 2, w, r.h - 4};
        x += w;
        bool on = i == sel, h = hot(c);
        const float in = c.w < 50 ? 3.f : 6.f;
        if (h) fill(c, brand ? T.brand2 : T.hover, 4);
        if (on) fill({c.x + in, c.b() - 2, c.w - 2 * in, 2}, brand ? T.cta : T.on);
        text(names[i], {c.x + 3, c.y, c.w - 6, c.h}, {f.size, on ? 600 : 400}, brand ? (on ? T.white : T.onBrand2) : on ? T.ink : T.ink2, kCenter);
        hit(id + std::to_wstring(i), c, [pick, i] { pick(i); });
    }
}
void Surface::combo(const wstring& id, R r, const wstring& value, std::function<std::vector<MenuItem>()> items, bool warn) {
    if (!warn) fill(r, T.field, 6);
    frame(r, warn ? T.warnInk : hot(r) ? T.ink3 : T.line2, 1, 6);
    Color c = warn ? T.warnInk : T.ink;
    text(value, {r.x + 9, r.y, r.w - 34, r.h}, fBody, c);
    glyph("dn", r.r() - 23, r.y + (r.h - 16) / 2, 16, c);
    hit(id, r, [this, r, items] { menu(r, items(), r.w); });
}
void Surface::toggle(const wstring& id, R r, bool on, std::function<void(bool)> set) {
    fill(r, on ? T.on : T.line2, r.h / 2);
    dot({on ? r.r() - 10 : r.x + 10, r.y + r.h / 2}, 7, T.white);
    hit(id, r, [set, on] { set(!on); }, {L"", nullptr, true, nullptr, nullptr, 10});
}
void Surface::radio(R r, bool on) {
    dot({r.x + 8, r.y + r.h / 2}, 8, on ? T.on : T.line2);
    dot({r.x + 8, r.y + r.h / 2}, 6.5f, T.field);
    if (on) dot({r.x + 8, r.y + r.h / 2}, 4, T.on);
}
void Surface::tag(wchar_t c, R r, float size) { fill(r, areaColor(c), 5), text(wstring(1, c), r, {size, 700}, T.white, kCenter); }
float Surface::kbd(const wstring& t, float x, float y) {
    float w = std::max(22.f, width(t, {11.5f, 600}) + 12);
    fill({x, y, w, 23}, T.line2, 4), fill({x + 1, y + 1, w - 2, 20}, T.panel, 3);
    text(t, {x, y, w, 21}, {11.5f, 600}, T.ink, kCenter);
    return w;
}

// ---- 스크롤 ----
float Surface::scroll(const wstring& id, R r) {
    auto& s = scrolls_[id];
    s.r = r;
    s.pos = std::clamp(s.pos, 0.f, s.max);
    if (!modal) {
        Hit h{L"", id, r, r, nullptr, {}};
        h.o.focus = false;
        hits_.push_back(h);
    }
    pushClip(r);
    scroll_ = id;
    return s.pos;
}
void Surface::ensure(const wstring& id, float y, float h) {
    auto& s = scrolls_[id];
    if (y < s.pos) s.pos = y;
    else if (s.r.h > 0 && y + h + 16 > s.pos + s.r.h) s.pos = y + h + 16 - s.r.h, s.max = std::max(s.max, s.pos);
}
void Surface::endScroll(float content) {
    auto& s = scrolls_[scroll_];
    wstring id = scroll_;
    popClip();
    scroll_.clear();
    float max = std::max(0.f, content - s.r.h);
    if (max != s.max) { s.max = max; if (s.pos > max) s.pos = max, redraw(); }
    if (max > .5f) {
        float h = std::max(28.f, s.r.h * s.r.h / content), y = s.r.y + (s.r.h - h) * s.pos / max;
        R bar{s.r.r() - 9, y + 2, 9, h - 4};
        bool on = hot(bar) || down_ == L"bar:" + id;
        fill({s.r.r() - (on ? 7.f : 5.f), y + 2, on ? 5.f : 3.f, h - 4}, T.ink3.alpha(on ? .7f : .4f), 2.5f);
        HitOpt o;
        o.focus = false;
        o.down = [this, id, max, track = s.r.h - h, start = s.pos](Pt p) {
            startDrag([=, this](Pt q, bool) { scrolls_[id].pos = std::clamp(start + (q.y - p.y) * max / track, 0.f, max); }, [](Pt, bool) {});
        };
        hit(L"bar:" + id, bar, nullptr, o);
    }
}
void Surface::wheel(float d) {
    for (auto i = hits_.rbegin(); i != hits_.rend(); ++i)
        if (!i->scroll.empty() && i->r.has(mouse_)) {
            auto& s = scrolls_[i->scroll];
            float n = std::clamp(s.pos - d, 0.f, s.max);
            if (n != s.pos) closeEdit(true), s.pos = n, redraw();
            return;
        }
}

// ---- 글자 입력. 입력 중인 칸 하나만 Windows 기본 입력란으로 바꿈 ----
void Surface::field(const wstring& id, R r, const wstring& value, const Field& f) {
    bool live = edit_.h && edit_.id == id && !modal;
    fill(r, T.field, 6);
    frame(r, live ? T.focus : hot(r) && !f.off ? T.ink3 : T.line2, live ? 2.f : 1.f, 6);
    float l = r.x + 9, e = r.r() - 9;
    if (f.glyph) glyph(f.glyph, l, r.y + (r.h - 16) / 2, 16, T.ink3), l += 22;
    if (!f.label.empty()) { float w = width(f.label, fSmall); text(f.label, {l, r.y, w, r.h}, fSmall, T.ink3), l += w + 6; }
    if (!f.suffix.empty()) { float w = width(f.suffix, fSmall); text(f.suffix, {e - w, r.y, w, r.h}, fSmall, T.ink3), e -= w + 5; }
    R in{l, r.y + 6, e - l, r.h - 12};
    if (!live) {
        bool empty = value.empty();
        text(empty ? f.hint : value, {in.x, r.y, in.w, r.h}, fBody, empty || f.off ? T.ink3 : T.ink, f.number ? kRight : 0);
    }
    if (f.off || modal) return;
    HitOpt o;
    o.cursor = IDC_IBEAM, o.noRing = true;
    hit(id, r, nullptr, o);
    hits_.back().edit = true;
    if (live) {
        edit_.seen = true, edit_.f = f;
        R c = clips_.empty() ? in : in.clip(clips_.back());
        float s = scale();
        RECT w{std::lround(in.x * s), std::lround(in.y * s), std::lround(in.r() * s), std::lround(in.b() * s)};
        RECT cur;
        GetWindowRect(edit_.h, &cur), MapWindowPoints(nullptr, h_, (POINT*)&cur, 2);
        if (!EqualRect(&cur, &w)) MoveWindow(edit_.h, w.left, w.top, w.right - w.left, w.bottom - w.top, TRUE);
        ShowWindow(edit_.h, c.h > in.h - 1 ? SW_SHOWNA : SW_HIDE);
    } else if (wantEdit_ == id) openEdit(id, in, value, f);
}
void Surface::openEdit(const wstring& id, R in, const wstring& value, const Field& f) {
    float s = scale();
    edit_.id = id, edit_.f = f, edit_.seen = true;
    edit_.h = CreateWindowExW(0, L"EDIT", value.c_str(), WS_CHILD | ES_AUTOHSCROLL | (f.number ? ES_RIGHT : 0), std::lround(in.x * s), std::lround(in.y * s), std::lround(in.w * s), std::lround(in.h * s), h_, nullptr, nullptr, nullptr);
    edit_.font = CreateFontW(-std::lround(13 * s), 0, 0, 0, 400, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    SendMessageW(edit_.h, WM_SETFONT, (WPARAM)edit_.font, FALSE);
    SendMessageW(edit_.h, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
    SendMessageW(edit_.h, EM_LIMITTEXT, f.max, 0);
    if (!f.hint.empty()) SendMessageW(edit_.h, EM_SETCUEBANNER, TRUE, (LPARAM)f.hint.c_str());
    SetWindowSubclass(edit_.h, editProc, 1, (DWORD_PTR)this);
    ShowWindow(edit_.h, SW_SHOWNA);
    PostMessageW(h_, WM_APP + 91, 0, 0);  // 그리는 도중에는 포커스를 바꾸지 않음
    wantEdit_.clear();
}
wstring Surface::editText() const {
    int n = GetWindowTextLengthW(edit_.h);
    wstring s(n + 1, 0);
    s.resize(GetWindowTextW(edit_.h, s.data(), n + 1));
    return s;
}
void Surface::closeEdit(bool commit) {
    if (!edit_.h) return;
    HWND e = edit_.h;
    wstring s = editText();
    Field f = edit_.f;
    bool mod = SendMessageW(e, EM_GETMODIFY, 0, 0) != 0;
    edit_.h = nullptr, edit_.id.clear();
    bool had = GetFocus() == e;
    RemoveWindowSubclass(e, editProc, 1);
    if (had) SetFocus(h_);
    DestroyWindow(e);
    DeleteObject(edit_.font);
    if (commit && mod && f.commit) f.commit(s);
    redraw();
}
LRESULT CALLBACK Surface::editProc(HWND e, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR d) {
    auto s = (Surface*)d;
    if (m == WM_KEYDOWN && (w == VK_TAB || w == VK_RETURN || w == VK_ESCAPE)) {
        if (w == VK_TAB) { bool back = GetKeyState(VK_SHIFT) < 0; s->closeEdit(true), s->ringOn_ = true, s->tab(back); return 0; }
        Fn enter = s->edit_.f.enter;
        if (w == VK_RETURN) { s->closeEdit(true); if (enter) enter(); s->redraw(); return 0; }
        s->closeEdit(false);
        SendMessageW(s->h_, WM_KEYDOWN, w, l);
        return 0;
    }
    if (m == WM_KEYDOWN && w == VK_F1) { s->closeEdit(true), SendMessageW(s->h_, m, w, l); return 0; }
    if (m == WM_CHAR && (w == L'\r' || w == L'\t' || w == 27)) return 0;
    if (m == WM_KILLFOCUS) {
        LRESULT r = DefSubclassProc(e, m, w, l);
#ifdef DD_TEST_HOOKS
        if (leftApp((HWND)w)) return r;
#endif
        PostMessageW(s->h_, WM_APP + 92, (WPARAM)e, 0);
        return r;
    }
    if (m == WM_MOUSEWHEEL) return SendMessageW(s->h_, m, w, l);
    return DefSubclassProc(e, m, w, l);
}

// ---- 입력 ----
const Surface::Hit* Surface::at(Pt p) const {
    for (auto i = hits_.rbegin(); i != hits_.rend(); ++i)
        if (!i->id.empty() && i->r.has(p)) return &*i;
    return nullptr;
}
void Surface::tab(bool back) {
    std::vector<const Hit*> v;
    for (auto& h : hits_)
        if (h.o.focus && !h.id.empty()) v.push_back(&h);
    if (v.empty()) return;
    int n = (int)v.size(), i = -1;
    for (int k = 0; k < n; ++k)
        if (v[k]->id == focus_) i = k;
    i = i < 0 ? (back ? n - 1 : 0) : (i + (back ? -1 : 1) + n) % n;
    const Hit& h = *v[i];
    focus_ = h.id;
    if (!h.scroll.empty()) {  // 스크롤 밖의 항목으로 이동하면 보이도록 맞춤
        auto& s = scrolls_[h.scroll];
        if (h.full.y < s.r.y + 6) s.pos -= s.r.y + 6 - h.full.y;
        if (h.full.b() > s.r.b() - 6) s.pos += h.full.b() - s.r.b() + 6;
        s.pos = std::clamp(s.pos, 0.f, s.max);
    }
    if (h.edit) wantEdit_ = h.id;
    redraw();
}
void Surface::startDrag(std::function<void(Pt, bool)> move, std::function<void(Pt, bool)> end) {
    dragMove_ = std::move(move), dragEnd_ = std::move(end);
    SetCapture(h_);
}
void Surface::setTip(const wstring& t, R r) {
    if (t == tip_) return;
    tip_ = t;
    TOOLINFOW ti{TTTOOLINFOW_V1_SIZE};
    ti.hwnd = h_, ti.uId = 1;
    if (!tipWnd_) {
        tipWnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TRANSPARENT, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0, 0, h_, nullptr, nullptr, nullptr);
        ti.uFlags = TTF_SUBCLASS, ti.lpszText = (LPWSTR)L"";
        SendMessageW(tipWnd_, TTM_ADDTOOLW, 0, (LPARAM)&ti);
        SendMessageW(tipWnd_, TTM_SETMAXTIPWIDTH, 0, 420);
    }
    float s = scale();
    ti.lpszText = (LPWSTR)tip_.c_str();
    ti.rect = {std::lround(r.x * s), std::lround(r.y * s), std::lround(r.r() * s), std::lround(r.b() * s)};
    SendMessageW(tipWnd_, TTM_POP, 0, 0);
    SendMessageW(tipWnd_, TTM_UPDATETIPTEXTW, 0, (LPARAM)&ti);
    SendMessageW(tipWnd_, TTM_NEWTOOLRECTW, 0, (LPARAM)&ti);
}
void Surface::menu(R a, std::vector<MenuItem> items, float minW) {
    POINT p = toScreen({a.x, a.y}), q = toScreen({a.r(), a.b()});
    MenuWnd::open(h_, {p.x, p.y, q.x, q.y}, std::move(items), minW);
}

LRESULT Surface::base(UINT m, WPARAM w, LPARAM l) {
    auto pos = [&] { return Pt{GET_X_LPARAM(l) / scale(), GET_Y_LPARAM(l) / scale()}; };
    switch (m) {
        case WM_ERASEBKGND: return 1;
#ifdef DD_TEST_HOOKS
        case WM_APP + 200: UpdateWindow(h_), dump(); return 1;
#endif
        case WM_PAINT: paint(); return 0;
        case WM_SIZE: redraw(); return 0;
        case WM_DPICHANGED: {
            dpi_ = (float)HIWORD(w);
            auto r = (RECT*)l;
            closeEdit(true);
            SetWindowPos(h_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            redraw();
            return 0;
        }
        case WM_SETFOCUS: case WM_KILLFOCUS: redraw(); return 0;
        case WM_CTLCOLOREDIT: {
            static unsigned last = ~0u;
            if (last != T.field.rgb || !editBrush_) {
                if (editBrush_) DeleteObject(editBrush_);
                editBrush_ = CreateSolidBrush(gdi(T.field)), last = T.field.rgb;
            }
            SetTextColor((HDC)w, gdi(T.ink)), SetBkColor((HDC)w, gdi(T.field));
            return (LRESULT)editBrush_;
        }
        case WM_COMMAND:
            if (HIWORD(w) == EN_CHANGE && (HWND)l == edit_.h && edit_.f.change) edit_.f.change(editText()), redraw();
            return 0;
        case WM_APP + 90: if (edit_.h && !edit_.seen) closeEdit(true); return 0;
        case WM_APP + 91:
            if (edit_.h) { SetFocus(edit_.h); if (edit_.f.number || edit_.f.change) SendMessageW(edit_.h, EM_SETSEL, 0, -1); else SendMessageW(edit_.h, EM_SETSEL, 9999, 9999); }
            return 0;
        case WM_APP + 92: if ((HWND)w == edit_.h && GetFocus() != edit_.h) closeEdit(true); return 0;
        case WM_MOUSEMOVE: {
            mouse_ = pos();
            if (!tracking_) { TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h_}; tracking_ = TrackMouseEvent(&t); }
            if (dragMove_) { auto f = dragMove_; f(mouse_, GetKeyState(VK_MENU) < 0); }
            else if (auto h = at(mouse_)) setTip(h->o.tip, h->r);
            else setTip(L"", {});
            redraw();
            return 0;
        }
        case WM_MOUSELEAVE: tracking_ = false; if (!dragMove_) mouse_ = {-1, -1}, redraw(); return 0;
        case WM_SETCURSOR:
            if (LOWORD(l) == HTCLIENT) {
                auto h = at(mouse_);
                SetCursor(LoadCursorW(nullptr, h && h->o.cursor ? h->o.cursor : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
            mouse_ = pos(), ringOn_ = false;
            if (edit_.h) closeEdit(true);
            if (GetFocus() != h_) SetFocus(h_);
            down_.clear();
            if (auto p = at(mouse_)) {
                Hit h = *p;
                down_ = h.id;
                if (h.o.focus) focus_ = h.id;
                if (h.edit) wantEdit_ = h.id;
                if (!h.o.down) SetCapture(h_);
                else h.o.down(mouse_);
            } else focus_.clear();
            redraw();
            return 0;
        }
        case WM_LBUTTONUP: {
            mouse_ = pos();
            wstring d = down_;
            down_.clear();
            if (dragMove_) {
                auto e = dragEnd_;
                dragMove_ = nullptr, dragEnd_ = nullptr;
                ReleaseCapture();
                e(mouse_, false);
            } else {
                if (GetCapture() == h_) ReleaseCapture();
                auto p = at(mouse_);
                if (p && p->id == d && p->click) { Fn f = p->click; f(); }
            }
            redraw();
            return 0;
        }
        case WM_CAPTURECHANGED:
            if (dragMove_) { auto e = dragEnd_; dragMove_ = nullptr, dragEnd_ = nullptr, down_.clear(); e(mouse_, true); redraw(); }
            return 0;
        case WM_MOUSEWHEEL: {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(h_, &p);
            mouse_ = {p.x / scale(), p.y / scale()};
            UINT n = 3;
            SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &n, 0);
            wheel(GET_WHEEL_DELTA_WPARAM(w) / 120.f * 18 * std::min(n, 20u));
            return 0;
        }
        case WM_KEYDOWN: case WM_SYSKEYDOWN: {
            UINT vk = (UINT)w;
            if (m == WM_SYSKEYDOWN) break;
            if (dragMove_) { if (vk == VK_ESCAPE) ReleaseCapture(); return 0; }
            if (vk == VK_TAB) { ringOn_ = true, tab(GetKeyState(VK_SHIFT) < 0); return 0; }
            if (vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU && !ringOn_) ringOn_ = true, redraw();
            for (auto& h : hits_)
                if (h.id == focus_ && h.o.key) { auto f = h.o.key; if (f(vk)) { redraw(); return 0; } break; }
            if (onKey(vk)) { redraw(); return 0; }
            if (vk == VK_RETURN || vk == VK_SPACE)
                for (auto& h : hits_)
                    if (h.id == focus_) {
                        if (h.edit) wantEdit_ = h.id;
                        else if (h.click) { Fn f = h.click; f(); }
                        redraw();
                        return 0;
                    }
            return 0;
        }
    }
    return DefWindowProcW(h_, m, w, l);
}

#ifdef DD_TEST_HOOKS
// 화면 자동 검증용: 지금 표시 중인 글자와 클릭 영역을 파일로 기록
void Surface::dump() {
    wchar_t dir[512]{};
    GetEnvironmentVariableW(L"DD_TEST_DIR", dir, 512);
    FILE* f = nullptr;
    if (_wfopen_s(&f, (wstring(dir) + L"\\dump.txt").c_str(), L"w, ccs=UTF-8") || !f) return;
    float s = scale();
    for (auto& h : hits_)
        if (!h.id.empty()) fwprintf(f, L"H\t%s\t%d\t%d\t%d\t%d\n", h.id.c_str(), (int)(h.r.x * s), (int)(h.r.y * s), (int)(h.r.w * s), (int)(h.r.h * s));
    for (auto& t : texts_) fwprintf(f, L"T\t%s\n", t.c_str());
    if (edit_.h) fwprintf(f, L"E\t%s\t%s\t%llu\n", edit_.id.c_str(), editText().c_str(), (unsigned long long)(uintptr_t)edit_.h);
    fclose(f);
}
#endif

// ---- 메뉴 ----
static MenuWnd* g_menu = nullptr;
bool MenuWnd::isOpen() { return g_menu != nullptr; }
void MenuWnd::close() {
    auto m = g_menu;
    g_menu = nullptr;
    if (!m) return;
    if (m->owner_ && IsWindowVisible(m->owner_) && GetForegroundWindow() == m->h_) SetForegroundWindow(m->owner_);
    ShowWindow(m->h_, SW_HIDE);
    PostMessageW(m->h_, WM_APP + 95, 0, 0);
}
void MenuWnd::open(HWND owner, RECT a, std::vector<MenuItem> items, float minW) {
    close();
    auto m = new MenuWnd;
    if (!m->create(L"duruduru.menu", L"", WS_POPUP, WS_EX_TOOLWINDOW | WS_EX_TOPMOST, owner, true)) { delete m; return; }
    g_menu = m;
    m->items_ = std::move(items), m->owner_ = owner;
    HMONITOR mon = MonitorFromRect(&a, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(mon, &mi);
    SetWindowPos(m->h_, nullptr, a.left, a.top, 10, 10, SWP_NOZORDER | SWP_NOACTIVATE);  // 이 모니터의 배율 적용
    m->dpi_ = (float)GetDpiForWindow(m->h_);
    float s = m->scale(), w = std::max(minW, 200.f), h = 10;
    bool lead = false, wide = false;
    for (auto& i : m->items_) lead |= i.glyph || i.thumb, wide |= (bool)i.thumb;
    for (auto& i : m->items_) {
        h += i.sep ? 11 : i.head ? 28 : i.thumb ? 38 : 34;
        if (!i.sep) w = std::max(w, m->width(i.text, fBody) + 40 + (lead ? 28 : 0) + (wide ? 28 : 0) + (i.check ? 24 : 0));
    }
    w = std::min(w, std::max(360.f, minW));
    const RECT& k = mi.rcWork;
    int W = std::lround(w * s), H = std::min((int)std::lround(h * s), (int)((k.bottom - k.top) * 3 / 4));
    int x = std::clamp<int>(a.left, k.left + 4, std::max<int>(k.left + 4, k.right - W - 4)), y = a.bottom + 4;
    if (y + H > k.bottom - 4) y = std::max<int>(k.top + 4, a.top - H - 4);
    for (int i = 0; i < (int)m->items_.size() && m->cur_ < 0; ++i)
        if (m->items_[i].run && !m->items_[i].off) m->cur_ = i;
    SetWindowPos(m->h_, HWND_TOPMOST, x, y, W, H, SWP_NOACTIVATE);
    ShowWindow(m->h_, SW_SHOWNA);
    SetForegroundWindow(m->h_), SetFocus(m->h_);
}
void MenuWnd::pick(size_t i) {
    Fn f = items_[i].run;
    close();
    if (f) f();
}
void MenuWnd::build() {
    R c = client();
    fill(c, T.panel), frame(c, T.line2);
    bool lead = false, wide = false;
    for (auto& i : items_) lead |= i.glyph || i.thumb, wide |= (bool)i.thumb;
    R box{c.x + 1, c.y + 5, c.w - 2, c.h - 10};
    float y = box.y - scroll(L"m", box), y0 = y;
    for (size_t n = 0; n < items_.size(); ++n) {
        auto& i = items_[n];
        if (i.sep) { line({c.x + 11, y + 5.5f}, {c.r() - 11, y + 5.5f}, T.line), y += 11; continue; }
        if (i.head) { text(i.text, {c.x + 15, y + 4, c.w - 30, 22}, fSmall, T.ink3), y += 28; continue; }
        float h = i.thumb ? 38.f : 34.f;
        R r{c.x + 5, y, c.w - 10, h};
        y += h;
        if (!i.off && hot(r)) cur_ = (int)n;
        if (!i.off && cur_ == (int)n) fill(r, T.hover, 6);
        Color ink = i.off ? T.ink3.alpha(.6f) : i.danger ? T.danger : T.ink;
        float x = r.x + 10;
        if (i.thumb) i.thumb(*this, {x, r.y + (h - 30) / 2, 46, 30});
        else if (i.glyph) glyph(i.glyph, x, r.y + (h - 16) / 2, 16, i.danger ? ink : T.ink3);
        if (lead) x += wide ? 56 : 28;
        text(i.text, {x, r.y, r.r() - x - (i.check ? 30 : 8), h}, fBody, ink);
        if (i.check) glyph("ck", r.r() - 26, r.y + (h - 16) / 2, 16, T.ink);
        if (!i.off && i.run) hit(L"i" + std::to_wstring(n), r, [this, n] { pick(n); }, {L"", nullptr, false});
    }
    endScroll(y - y0);
}
bool MenuWnd::onKey(UINT vk) {
    if (vk == VK_ESCAPE) { close(); return true; }
    int n = (int)items_.size();
    if (vk == VK_DOWN || vk == VK_UP) {
        for (int k = 0, i = cur_; k < n; ++k) {
            i = (i + (vk == VK_DOWN ? 1 : -1) + n) % n;
            if (items_[i].run && !items_[i].off) { cur_ = i; break; }
        }
        return true;
    }
    if (vk == VK_RETURN || vk == VK_SPACE) { if (cur_ >= 0) pick(cur_); return true; }
    return true;
}
LRESULT MenuWnd::onMessage(UINT m, WPARAM w, LPARAM l) {
    if (m == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE && g_menu == this) close();
    if (m == WM_APP + 95) { delete this; return 0; }
    return base(m, w, l);
}

}  // namespace dd

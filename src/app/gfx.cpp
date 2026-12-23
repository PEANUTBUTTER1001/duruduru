#include "gfx.h"

#include <ole2.h>

#include <commctrl.h>
#include <commoncontrols.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <cmath>
#include <cstring>

namespace dd {
Theme T;

R R::clip(const R& o) const {
    float l = std::max(x, o.x), t = std::max(y, o.y);
    return {l, t, std::max(0.f, std::min(r(), o.r()) - l), std::max(0.f, std::min(b(), o.b()) - t)};
}
Color mix(Color a, Color b, float t) {
    unsigned v = 0;
    for (int s = 0; s < 24; s += 8) v |= (unsigned)std::lround((a.rgb >> s & 255) * t + (b.rgb >> s & 255) * (1 - t)) << s;
    return {v};
}
Color areaColor(wchar_t c) {
    static const unsigned v[] = {0x2f66dc, 0x8050d6, 0xcb3a70, 0x177f4e, 0x96650a, 0x0b7a92};
    return {v[(c - L'A') % 6]};
}
Theme Theme::load() {
    DWORD light = 1, n = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &n);
    wchar_t force[8]{};
    if (GetEnvironmentVariableW(L"DD_THEME", force, 8)) light = force[0] != L'd';
    Theme t;
    t.dark = !light;
    if (light) {
        t.ink = {0x14211f}, t.ink2 = {0x44534f}, t.ink3 = {0x5d6b67}, t.panel = {0xffffff}, t.panel2 = {0xf5f4f1}, t.hover = {0xeeece7}, t.press = {0xe2dfd8};
        t.line = {0xe4e1da}, t.line2 = {0xc4c0b6}, t.field = {0xffffff}, t.brand = {0x113f45}, t.brand2 = {0x1b5660}, t.brand3 = {0x0b2c31};
        t.warn = {0xfff1d6}, t.warnInk = {0x6b4300}, t.danger = {0xb3261e}, t.focus = {0x0f6fd6}, t.on = {0x1b5660}, t.loc = {0x1b5660}, t.snackBtn = {0xffb48f};
    } else {
        t.ink = {0xedf1ef}, t.ink2 = {0xb7c1be}, t.ink3 = {0x96a29e}, t.panel = {0x1b1f20}, t.panel2 = {0x232829}, t.hover = {0x2b3132}, t.press = {0x374041};
        t.line = {0x2f3637}, t.line2 = {0x4d5758}, t.field = {0x141718}, t.brand = {0x0d3238}, t.brand2 = {0x174a53}, t.brand3 = {0x08201f};
        t.warn = {0x3b2d10}, t.warnInk = {0xffd892}, t.danger = {0xff9a90}, t.focus = {0x7db8ff}, t.on = {0x3f97a1}, t.loc = {0x6fb6bd}, t.snackBtn = {0xa33f0c};
    }
    return t;
}
bool isWin11() {
    static const bool v = [] {
        OSVERSIONINFOW o{sizeof o};
        auto f = (LONG(WINAPI*)(OSVERSIONINFOW*))(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
        return f && !f(&o) && o.dwBuildNumber >= 22000;
    }();
    return v;
}

Factories& Factories::get() {
    static Factories f = [] {
        Factories x;
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, x.d2d.GetAddressOf());
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)x.dw.GetAddressOf());
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&x.wic));
        return x;
    }();
    return f;
}
IDWriteTextFormat* Factories::format(Font f) {
    auto& p = formats_[f];
    if (!p) {
        dw->CreateTextFormat(L"Segoe UI", nullptr, (DWRITE_FONT_WEIGHT)f.weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, f.size, L"ko-kr", &p);
        if (p) {
            Com<IDWriteInlineObject> dots;
            dw->CreateEllipsisTrimmingSign(p.Get(), &dots);
            DWRITE_TRIMMING t{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            p->SetTrimming(&t, dots.Get());
        }
    }
    return p.Get();
}

// SVG 경로 중 사용하는 명령(M L H V C A Z)만 해석
ID2D1PathGeometry* Factories::path(const char* d) {
    auto& g = paths_[d];
    if (g) return g.Get();
    d2d->CreatePathGeometry(&g);
    Com<ID2D1GeometrySink> s;
    g->Open(&s);
    const char* p = d;
    auto num = [&] {
        while (*p == ' ' || *p == ',') ++p;
        char b[24];
        int n = 0;
        bool dot = false;
        if (*p == '-') b[n++] = *p++;
        while ((*p >= '0' && *p <= '9') || (*p == '.' && !dot)) {
            dot |= *p == '.';
            if (n < 22) b[n++] = *p;
            ++p;
        }
        b[n] = 0;
        return (float)std::atof(b);
    };
    char c = 0;
    float x = 0, y = 0, sx = 0, sy = 0;
    bool open = false;
    while (true) {
        while (*p == ' ') ++p;
        if (!*p) break;
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')) c = *p++;
        bool rel = c >= 'a';
        float ox = rel ? x : 0, oy = rel ? y : 0;
        switch (c & ~32) {
            case 'M':
                if (open) s->EndFigure(D2D1_FIGURE_END_OPEN);
                x = ox + num(), y = oy + num(), sx = x, sy = y, open = true;
                s->BeginFigure({x, y}, D2D1_FIGURE_BEGIN_HOLLOW), c = rel ? 'l' : 'L';
                break;
            case 'L': x = ox + num(), y = oy + num(), s->AddLine({x, y}); break;
            case 'H': x = ox + num(), s->AddLine({x, y}); break;
            case 'V': y = oy + num(), s->AddLine({x, y}); break;
            case 'C': {
                D2D1_BEZIER_SEGMENT b;
                b.point1.x = ox + num(), b.point1.y = oy + num(), b.point2.x = ox + num(), b.point2.y = oy + num(), b.point3.x = x = ox + num(), b.point3.y = y = oy + num();
                s->AddBezier(b);
                break;
            }
            case 'A': {
                float rx = num(), ry = num(), rot = num();
                auto flag = [&] { while (*p == ' ') ++p; return *p++ == '1'; };
                bool large = flag(), sweep = flag();
                x = ox + num(), y = oy + num();
                s->AddArc({{x, y}, {rx, ry}, rot, sweep ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, large ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL});
                break;
            }
            case 'Z': s->EndFigure(D2D1_FIGURE_END_CLOSED), open = false, x = sx, y = sy; break;
            default: ++p;
        }
    }
    if (open) s->EndFigure(D2D1_FIGURE_END_OPEN);
    s->Close();
    return g.Get();
}
const char* glyphPath(const char* n) {
    static const std::map<std::string, const char*> m{
        {"up", "M4.5 9.5L8 6l3.5 3.5"}, {"dn", "M4.5 6.5L8 10l3.5-3.5"}, {"x", "M4 4l8 8M12 4l-8 8"}, {"min", "M4 8h8"}, {"max", "M4.5 4.5h7v7h-7z"},
        {"rest", "M4.5 6h5.5v5.5h-5.5zM6 6V4.5h5.5V10H10"}, {"ck", "M3.5 8.5l3 3 6-7"}, {"search", "M7 12A5 5 0 1 0 7 2a5 5 0 0 0 0 10zM10.7 10.7L14 14"},
        {"undo", "M5.5 3L2.5 6l3 3M3 6h6.5a3.7 3.7 0 0 1 0 7.5H6"},
        {"gear", "M6.73 3.42L6.93 1.59L9.07 1.59L9.27 3.42L10.34 3.87L11.77 2.71L13.29 4.23L12.13 5.66L12.58 6.73L14.41 6.93L14.41 9.07L12.58 9.27L12.13 10.34L13.29 11.77L11.77 13.29L10.34 12.13L9.27 12.58L9.07 14.41L6.93 14.41L6.73 12.58L5.66 12.13L4.23 13.29L2.71 11.77L3.87 10.34L3.42 9.27L1.59 9.07L1.59 6.93L3.42 6.73L3.87 5.66L2.71 4.23L4.23 2.71L5.66 3.87zM8 5.8a2.2 2.2 0 1 0 0 4.4a2.2 2.2 0 0 0 0-4.4z"},
        {"tune", "M2 4.5h6M12 4.5h2M2 11.5h2M8 11.5h6M10 2.8a1.7 1.7 0 1 0 0 3.4a1.7 1.7 0 0 0 0-3.4zM6 9.8a1.7 1.7 0 1 0 0 3.4a1.7 1.7 0 0 0 0-3.4z"},
        {"draw", "M2.5 5.5v-3h3M10.5 2.5h3v3M13.5 10.5v3h-3M5.5 13.5h-3v-3M8 5.5v5M5.5 8h5"}, {"num", "M2 5h12v6H2zM5 5v2.5M8 5v3.5M11 5v2.5"}, {"tpl", "M2.5 3h11v10h-11zM8.5 3v10M8.5 8h5"},
        {"dots", "M3.5 8h.01M8 8h.01M12.5 8h.01"}, {"plus", "M8 3.5v9M3.5 8h9"}, {"keys", "M1.8 4h12.4v8H1.8zM4.5 6.8h.01M7 6.8h.01M9.5 6.8h.01M11.8 6.8h.01M5 9.5h6"},
        {"swap", "M3 5.5h9.5M10 3l2.5 2.5L10 8M13 10.5H3.5M6 8l-2.5 2.5L6 13"},
        {"off", "M6.5 9.5l3-3M7 4.5l1.3-1.3a2.9 2.9 0 0 1 4.5 4.5L11.5 9M9 11.5l-1.3 1.3a2.9 2.9 0 0 1-4.5-4.5L4.5 7"},
        {"link", "M6.5 9.5l3-3M7 4.5l1.3-1.3a2.9 2.9 0 0 1 4.5 4.5L11.5 9M9 11.5l-1.3 1.3a2.9 2.9 0 0 1-4.5-4.5L4.5 7M12.5 12.5h.01"},
        {"mon", "M2 3h12v8H2zM5.5 13.5h5M8 11v2.5"}, {"pen", "M3 13l.7-3L11 2.7l2.3 2.3L6 12.3z"}, {"copy", "M5.5 5.5h8v8h-8zM10.5 5.5v-3h-8v8h3"}, {"del", "M3 4.5h10M6.5 4.5v-2h3v2M4.5 4.5l.6 9h5.8l.6-9"},
        {"help", "M8 2a6 6 0 1 0 0 12a6 6 0 0 0 0-12zM6.2 6.5a1.8 1.8 0 1 1 2.7 1.6c-.6.3-.9.6-.9 1.2M8 11.3h.01"}, {"info", "M8 2a6 6 0 1 0 0 12a6 6 0 0 0 0-12zM8 7.3v3.7M8 5h.01"}, {"back", "M9.5 4L5.5 8l4 4"}, {"flag", "M4 14V2.5h8.5L10.5 5.5l2 3H4"},
        {"face", "M8 2a6 6 0 1 0 0 12a6 6 0 0 0 0-12zM5.4 9.3a2.9 2.9 0 0 0 5.2 0M6 6.4h.01M10 6.4h.01"},
        {"undoall", "M3 2.8v3.4h3.4M3.2 6A5.3 5.3 0 1 1 2.7 9"},
        {"clear", "M2.5 2.5h11v11h-11zM5.5 8h5"}, {"open", "M6 3H3v10h10v-3M9 3h4v4M13 3L7.5 8.5"}, {"exit", "M6.5 2.5h-4v11h4M6 8h7.5M11 5.5L13.5 8L11 10.5"},
        {"pop", "M2.5 3h11v8h-11zM5.5 13.5h5M8 5v4M6 7h4"}, {"app", "M2.5 2.5h11v11h-11zM2.5 5.5h11"}};
    auto i = m.find(n);
    return i == m.end() ? "" : i->second;
}

static Com<IWICBitmapSource> premul(IWICImagingFactory* f, IWICBitmapSource* s) {
    Com<IWICFormatConverter> c;
    if (FAILED(f->CreateFormatConverter(&c)) || FAILED(c->Initialize(s, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return nullptr;
    return c;
}
IWICBitmapSource* Factories::logo(int pixels) {
    if (!wic) return nullptr;
    auto& out = icons_[L"logo:" + std::to_wstring(pixels)];
    if (!out) {
        auto icon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, pixels, pixels, 0);
        if (!icon) return nullptr;
        Com<IWICBitmap> bitmap;
        if (SUCCEEDED(wic->CreateBitmapFromHICON(icon, &bitmap))) out = premul(wic.Get(), bitmap.Get());
        DestroyIcon(icon);
    }
    return out.Get();
}
IWICBitmapSource* Factories::appIcon(const std::wstring& path, const std::wstring& appId) {
    const std::wstring key = appId.empty() ? path : L"app:" + appId;
    if (key.empty() || !wic) return nullptr;
    if (auto i = icons_.find(key); i != icons_.end()) return i->second.Get();
    auto& out = icons_[key];
    if (!appId.empty()) {
        Com<IShellItemImageFactory> f;
        HBITMAP b = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName((L"shell:AppsFolder\\" + appId).c_str(), nullptr, IID_PPV_ARGS(&f))) && SUCCEEDED(f->GetImage({48, 48}, SIIGBF_ICONONLY, &b))) {
            Com<IWICBitmap> w;
            if (SUCCEEDED(wic->CreateBitmapFromHBITMAP(b, nullptr, WICBitmapUsePremultipliedAlpha, &w))) out = premul(wic.Get(), w.Get());
            DeleteObject(b);
            if (out) return out.Get();
        }
    }
    if (path.empty()) return nullptr;
    SHFILEINFOW si{};
    if (!SHGetFileInfoW(path.c_str(), 0, &si, sizeof si, SHGFI_SYSICONINDEX)) return nullptr;
    Com<IImageList> list;
    HICON ic = nullptr;
    if (SUCCEEDED(SHGetImageList(SHIL_EXTRALARGE, IID_PPV_ARGS(&list)))) list->GetIcon(si.iIcon, ILD_TRANSPARENT, &ic);
    if (!ic) return nullptr;
    Com<IWICBitmap> w;
    if (SUCCEEDED(wic->CreateBitmapFromHICON(ic, &w))) out = premul(wic.Get(), w.Get());
    DestroyIcon(ic);
    return out.Get();
}
void Factories::trim() { icons_.clear(), paths_.clear(), formats_.clear(); }

}  // namespace dd

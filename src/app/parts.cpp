// 여러 화면에서 함께 쓰는 그림
#include "app.h"

namespace dd {
using std::wstring;

static Rect bounds(const std::vector<Rect>& v) {
    if (v.empty()) return {0, 0, 1920, 1080};
    int x = v[0].x, y = v[0].y, r = v[0].r(), b = v[0].b();
    for (auto& a : v) x = std::min(x, a.x), y = std::min(y, a.y), r = std::max(r, a.r()), b = std::max(b, a.b());
    return {x, y, r - x, b - y};
}
static bool overlaps(const Rect& a, const Rect& b) { return a.x < b.r() && b.x < a.r() && a.y < b.b() && b.y < a.b(); }

Rect MapView::load(const Layout& l) {
    mons.clear();
    std::vector<Rect> v;
    for (int gone = 0; gone < 2; ++gone)
        for (auto& id : ids) {
            if (g_app->engine.on(id) == (bool)gone) continue;
            Monitor m = g_app->engine.monInfo(l, id);
            if (gone && std::any_of(v.begin(), v.end(), [&](auto& r) { return overlaps(r, m.full); })) {
                int d = bounds(v).r() + m.full.w / 12 - m.full.x;
                m.full.x += d, m.work.x += d;
            }
            v.push_back(m.full), mons[id] = m;
        }
    return bounds(v);
}
Rect MapView::work(const std::wstring& id) const {
    auto i = mons.find(id);
    return i == mons.end() ? g_app->workOf(id) : i->second.work;
}
struct Fit {
    float s, ox, oy;
    Fit(const Rect& b, R r) : s(std::min(r.w / b.w, r.h / b.h)), ox(r.x + (r.w - b.w * s) / 2 - b.x * s), oy(r.y + (r.h - b.h * s) / 2 - b.y * s) {}
    R at(const Rect& a, float g) const { return {ox + a.x * s + g, oy + a.y * s + g, std::max(3.f, a.w * s - 2 * g), std::max(3.f, a.h * s - 2 * g)}; }
};
void drawLocator(Surface& u, const Window& w, R r, bool onDark) {
    std::vector<Rect> v;
    for (auto& m : g_app->engine.mons) v.push_back(m.full);
    Fit f(bounds(v), r);
    u.pushClip(r);
    for (auto& m : v) u.fill(f.at(m, .6f), onDark ? T.brand3 : T.press, 1);
    R p = f.at(w.shown, .8f);
    if (w.state == WinState::Min) u.frame(p, onDark ? T.white : T.ink3, 1, 0, true);
    else u.fill(p, onDark ? T.white : T.loc, 1);
    u.popClip();
}
void drawLayout(Surface& u, const Layout& l, R r, bool icon) {
    if (icon && !l.icon.empty()) return u.emoji(l.icon, r, std::round(r.h * .72f));
    MapView v;
    for (auto& a : l.areas)
        if (std::find(v.ids.begin(), v.ids.end(), a.mon) == v.ids.end()) v.ids.push_back(a.mon);
    if (v.ids.empty()) for (auto& m : g_app->engine.mons) v.ids.push_back(m.id);
    Fit f(v.load(l), r);
    for (auto& [_, m] : v.mons) u.fill(f.at(m.full, .3f), T.press, 1.5f);
    for (auto a = l.areas.rbegin(); a != l.areas.rend(); ++a) {
        Rect m = v.work(a->mon);
        u.fill(f.at({m.x + a->r.x, m.y + a->r.y, a->r.w, a->r.h}, .7f), areaColor(a->letter), 1);
    }
}
void drawWinIcon(Surface& u, const Window& w, R r) { u.appIcon(w.exePath, w.appId, r); }

void drawMonitor(Surface& u, const MapView& v, const Monitor& m, bool on, bool showSize) {
    R r = v.at(m.full);
    wstring extra = !on ? L"연결 안 됨" : showSize && r.w > 172 ? std::to_wstring(m.full.w) + L" × " + std::to_wstring(m.full.h) : L"";
    const float ew = extra.empty() ? 0 : u.width(extra, fSmall);
    float w = std::min(u.width(m.name, fSmall), on ? r.w : std::max(40.f, r.w - ew - 6)), x = r.x + w + 6;
    if (on && x + ew > r.r() + 40) extra.clear();  // 이름이 길면 크기는 생략
    u.text(m.name, {r.x, r.y - 26, w, 18}, fSmall, T.onBrand);
    if (!extra.empty()) u.text(extra, {x, r.y - 26, std::max(0.f, r.r() - x + 40), 18}, fSmall, T.onBrand2);
    if (!on) return u.frame({r.x - 3, r.y - 3, r.w + 6, r.h + 6}, {0x6b9a9d}, 1.5f, 3, true);
    u.fill({r.x - 4, r.y - 4, r.w + 8, r.h + 8}, {0x2f6a72}, 5);
    u.fill({r.x - 3, r.y - 3, r.w + 6, r.h + 6}, {0x071d20}, 4);
    u.fill(v.at(m.work), T.brand2);
}
void drawTile(Surface& u, const Area& a, const std::vector<const Window*>& ws, R r, const TileOpt& o) {
    R b = r.in(1.5f);
    if (b.w < 4 || b.h < 4) return;
    Color c = areaColor(a.letter);
    if (ws.empty()) c = mix(c, T.brand3, .48f);
    if (o.gone) c = mix(c, T.brand, .55f);
    u.fill(b, c, 5);
    u.frame(b, T.white.alpha(o.hover ? .65f : .16f), o.hover ? 1.5f : 1, 5);
    if (o.drop) u.frame(b, T.white, 3, 5);
    if (o.need) u.frame(b.in(4), T.white, 2, 3, true);
    u.pushClip(b);
    u.text(wstring(1, a.letter), {b.x + 9, b.y + 5, 24, 22}, {16, 700}, T.white);
    size_t n = std::min<size_t>(3, ws.size());
    const bool big = r.w > 104 && r.h > 92;
    auto hits = [](const R& a, const R& b) { return a.x < b.r() && b.x < a.r() && a.y < b.b() && b.y < a.b(); };
    // 작은 영역의 아이콘도 정가운데에 놓음. 영역 글자와 겹치면 하나만, 그래도 겹치면 오른쪽에 표시
    const R letter{b.x + 9, b.y + 5, 14, 22};
    auto mid = [&] { float w = 22 + (n - 1) * 15.f; return R{b.x + (b.w - w) / 2, b.y + (b.h - 22) / 2, w, 22}; };
    R ic{};
    if (!big && n && b.w >= 28 && b.h >= 24) {
        ic = mid();
        if (hits(ic, letter) || ic.x < b.x + 3) n = 1, ic = mid();
        if (hits(ic, letter)) ic = r.w > 62 ? R{b.r() - 28, std::max(b.y + 4, ic.y), 22, 22} : R{};
    }
    if (o.min.w) {  // 창이 영역보다 커지는 경우
        wstring t = L"최소 " + std::to_wstring(o.min.w) + L" × " + std::to_wstring(o.min.h);
        float w = u.width(t, {11.5f, 600}) + 14;
        if (b.w < w + 44 || (ic.w > 0 && hits(ic, {b.x + 30, b.y + 6, w, 18}))) t = L"!", w = 18;
        const bool side = b.w > 76;  // 좁은 영역은 글자 아래에 표시
        if (side || (b.w > 28 && b.h > 46)) {
            R p{!side ? b.x + 6 : b.w > 104 && b.h > 89 ? b.r() - w - 6 : b.x + 30, side ? b.y + 6 : b.b() - 23, w, 18};
            if (ic.w > 0 && hits(ic, p)) p.x = b.r() - 6 - w;  // 아이콘은 가운데에 두고 표시를 옮김
            u.fill(p, T.warn, 9), u.text(t, p, {11.5f, 600}, T.warnInk, kCenter);
        }
    } else if (o.size && r.w > 132) {
        const wstring t = std::to_wstring(a.r.w) + L" × " + std::to_wstring(a.r.h);
        const float w = u.width(t, {11.5f, 400}) + 4;
        if (!(ic.w > 0 && hits(ic, {b.r() - 9 - w, b.y + 6, w, 18}))) u.text(t, {b.x + 34, b.y + 6, b.w - 43, 18}, {11.5f, 400}, T.white.alpha(.92f), kRight);
    }
    if (big) {
        float z = std::clamp(std::min(r.w, r.h) * .24f, 26.f, 42.f);
        if (ws.empty()) u.text(o.empty, {b.x + 8, b.y + 26, b.w - 16, b.h - 32}, fSmall, T.white, kCenter | (r.w < 190 ? kWrap : 0));
        else {
            float tw = z + (n - 1) * (z - 9), x = b.x + (b.w - tw) / 2, y = b.y + (b.h - z) / 2;
            for (size_t i = 0; i < n; ++i, x += z - 9) {
                u.fill({x, y + 1.5f, z, z}, T.black.alpha(.22f), 9), u.fill({x, y, z, z}, T.white, 9);
                float s = std::round(z * .6f);
                drawWinIcon(u, *ws[i], {x + (z - s) / 2, y + (z - s) / 2, s, s});
            }
            wstring t = g_app->engine.label(*ws[0]) + (ws.size() > 1 ? L" 외 " + std::to_wstring(ws.size() - 1) + L"개" : L"");
            u.text(t, {b.x + 8, y + z + 6, b.w - 16, 20}, {12.5f, 600}, T.white, kCenter);
        }
    } else if (ic.w > 0) {
        float x = ic.x;
        for (size_t i = 0; i < n; ++i, x += 15) u.fill({x, ic.y, 22, 22}, T.white, 5), drawWinIcon(u, *ws[i], {x + 4, ic.y + 4, 14, 14});
    }
    u.popClip();
}
void drawMinTag(Surface& u, R r) {
    const float g = std::round(r.w * .64f);
    u.fill(r, T.brand2, 5), u.glyph("min", r.x + (r.w - g) / 2, r.y + (r.h - g) / 2, g, T.white);
}
void drawKeys(Surface& u, Hotkey k, R r, bool left) {
    auto v = keyParts(k);
    float w = -3;
    for (auto& p : v) w += std::max(22.f, u.width(p, {11.5f, 600}) + 12) + 3;
    float x = left ? r.x : r.r() - w;
    for (auto& p : v) x += u.kbd(p, x, r.y + (r.h - 23) / 2) + 3;
}
}  // namespace dd

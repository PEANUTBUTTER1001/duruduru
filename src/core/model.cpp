#include "model.h"

#include <cmath>
#include <cwctype>

namespace dd {

Area* Layout::area(int areaId) {
    for (auto& a : areas)
        if (a.id == areaId) return &a;
    return nullptr;
}
std::vector<Slot>* Layout::slotsOf(int areaId) {
    if (areaId == kMinTray) return &mins;
    Area* a = area(areaId);
    return a ? &a->slots : nullptr;
}
std::vector<int> Layout::places() const {
    std::vector<int> v;
    for (auto& a : areas) v.push_back(a.id);
    v.push_back(kMinTray);
    return v;
}

int newId() {
    static int seq = 0;
    return ++seq;
}

static std::wstring lower(std::wstring s) {
    for (auto& c : s) c = (wchar_t)std::towlower(c);
    return s;
}

bool isUnknown(const std::wstring& exe) { return lower(exe) == lower(kUnknownApp); }

bool containsNoCase(const std::wstring& text, const std::wstring& part) {
    return part.empty() || lower(text).find(lower(part)) != std::wstring::npos;
}

Slot makeSlot(const std::wstring& exe, const std::wstring& kw) { return {newId(), exe, kw, !isUnknown(exe)}; }

wchar_t freeLetter(const Layout& l) {
    for (wchar_t c = L'A'; c <= L'Z'; ++c)
        if (std::none_of(l.areas.begin(), l.areas.end(), [c](const Area& a) { return a.letter == c; })) return c;
    return 0;
}

std::wstring pathTail(const std::wstring& path, int n) {
    size_t end = path.size();
    while (end && path[end - 1] == L'\\') --end;
    size_t at = end;
    for (int i = 0; i < n; ++i) {
        if (!at || (at = path.rfind(L'\\', at - 1)) == std::wstring::npos) return path;
    }
    if (path.find_first_not_of(L'\\') > at) return path;  // 네트워크 경로의 첫 이름
    return L"..." + path.substr(at + 1, end - at - 1);
}
std::wstring objParticle(wchar_t c) { return std::wstring(L"LMNR").find(c) != std::wstring::npos ? L"을" : L"를"; }

void fitArea(Rect& r, const Rect& work) {
    r.w = std::clamp(r.w, std::min(kMinW, work.w), work.w);
    r.h = std::clamp(r.h, std::min(kMinH, work.h), work.h);
    r.x = std::clamp(r.x, 0, work.w - r.w);
    r.y = std::clamp(r.y, 0, work.h - r.h);
}

const std::array<Ratio, 6> kRatios{{{L"25", .25}, {L"33", 1. / 3}, {L"50", .5}, {L"67", 2. / 3}, {L"75", .75}, {L"100", 1.}}};

int ratioPx(const Rect& work, bool width, double f) {
    int full = width ? work.w : work.h, low = std::min(width ? kMinW : kMinH, full);
    return std::clamp((int)std::lround(full * f), low, full);
}

void setRatio(Rect& r, const Rect& work, bool width, double f) {
    int& pos = width ? r.x : r.y;
    int& len = width ? r.w : r.h;
    int full = width ? work.w : work.h, n = ratioPx(work, width, f);
    bool atEnd = pos > 0 && pos + len == full;  // 오른쪽·아래쪽 끝에 붙은 영역은 끝 유지
    pos = atEnd ? full - n : std::min(pos, full - n);
    len = n;
}

const std::vector<Template>& templatesFor(const Monitor& m) {
    constexpr double T = 1. / 3;
    static const std::vector<Template> land{
        {L"좌우 반씩", {{0, 0, .5, 1}, {.5, 0, .5, 1}}},
        {L"왼쪽 넓게", {{0, 0, 2 * T, 1}, {2 * T, 0, T, 1}}},
        {L"세 칸", {{0, 0, T, 1}, {T, 0, T, 1}, {2 * T, 0, T, 1}}},
        {L"가운데 넓게", {{.25, 0, .5, 1}, {0, 0, .25, 1}, {.75, 0, .25, 1}}},
        {L"왼쪽 하나, 오른쪽 둘", {{0, 0, .6, 1}, {.6, 0, .4, .5}, {.6, .5, .4, .5}}},
        {L"네 칸", {{0, 0, .5, .5}, {.5, 0, .5, .5}, {0, .5, .5, .5}, {.5, .5, .5, .5}}},
    };
    static const std::vector<Template> port{
        {L"위아래 반씩", {{0, 0, 1, .5}, {0, .5, 1, .5}}},
        {L"위 넓게", {{0, 0, 1, 2 * T}, {0, 2 * T, 1, T}}},
        {L"아래 넓게", {{0, 0, 1, T}, {0, T, 1, 2 * T}}},
        {L"세 칸", {{0, 0, 1, T}, {0, T, 1, T}, {0, 2 * T, 1, T}}},
    };
    return m.full.w >= m.full.h ? land : port;
}

void applyTemplate(Layout& l, const Monitor& m, const Template& t) {
    std::vector<Area> old, next;
    for (auto& a : l.areas) (a.mon == m.id ? old : next).push_back(a);
    size_t keep = next.size();
    auto at = [](double f, int full) { return (int)std::lround(f * full); };
    for (size_t i = 0; i < t.cells.size(); ++i) {
        auto [x, y, w, h] = t.cells[i];
        Area a;
        if (i < old.size()) a = old[i];  // 글자·연결·조건·단축키 유지
        else a.id = newId(), a.letter = 0;
        a.mon = m.id;
        a.r.x = at(x, m.work.w), a.r.y = at(y, m.work.h);
        a.r.w = at(x + w, m.work.w) - a.r.x, a.r.h = at(y + h, m.work.h) - a.r.y;
        next.push_back(a);
    }
    for (size_t i = t.cells.size(); i < old.size(); ++i)
        next.back().slots.insert(next.back().slots.end(), old[i].slots.begin(), old[i].slots.end());
    l.areas = std::move(next);
    for (size_t i = keep; i < l.areas.size();) {
        if (!l.areas[i].letter && !(l.areas[i].letter = freeLetter(l))) l.areas.erase(l.areas.begin() + i);
        else ++i;
    }
    l.mons[m.id] = m;
}

}  // namespace dd

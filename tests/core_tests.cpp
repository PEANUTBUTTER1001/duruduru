// 배치 규칙과 저장 형식 검증. 실제 창 대신 가짜 Platform 사용
#include "../src/core/book.h"
#include "../src/core/json.h"
#include "check.h"

using namespace dd;
using std::wstring;

struct Fake : Platform {
    std::vector<Window> w;
    std::vector<Monitor> m;
    std::vector<WinKey> raised;
    std::map<uint64_t, Fail> fails;
    std::map<uint64_t, std::pair<int, int>> minSize, maxSize;
    bool tells = false;  // 창이 크기 제한을 미리 알려 줌
    std::set<uint64_t> mute, locked;
    int asked = 0;
    SizeLimit limits(const Window& x) override {
        auto a = minSize.find(x.key.hwnd), b = maxSize.find(x.key.hwnd);
        SizeLimit l;
        ++asked;
        if ((l.failed = mute.contains(x.key.hwnd)) || (l.denied = locked.contains(x.key.hwnd))) return l;
        if (tells && a != minSize.end()) l.w = a->second.first, l.h = a->second.second;
        if (tells && b != maxSize.end()) l.maxW = b->second.first, l.maxH = b->second.second;
        return l;
    }
    Fake() {
        m = {{L"lg", L"LG", {0, 0, 2560, 1440}, {0, 0, 2560, 1400}, 96, true}, {L"aoc", L"AOC", {2560, -185, 1080, 1920}, {2560, -185, 1080, 1920}, 96, false}};
        add(1, L"explorer.exe", L"보고서", {120, 90, 1000, 680}), add(2, L"explorer.exe", L"사진", {2620, 60, 900, 700});
        add(3, L"explorer.exe", L"다운로드", {1350, 560, 1000, 700}), add(4, L"chrome.exe", L"매출", {620, 220, 1300, 880});
        add(5, L"chrome.exe", L"예약", {2600, 900, 1000, 700});
    }
    Window& add(uint64_t id, wstring exe, wstring title, Rect r) {
        Window x;
        x.key = {id, 9}, x.exe = exe, x.program = exe, x.title = title, x.rect = x.shown = r;
        w.push_back(x);
        return w.back();
    }
    Window& at(uint64_t id) { for (auto& x : w) if (x.key.hwnd == id) return x; std::abort(); }
    void scan(std::vector<Window>& a, std::vector<Monitor>& b) override { a = w, b = m; }
    bool snapshot(const Window& x, Before& o) override { o.key = x.key, o.rect = x.rect, o.state = x.state; return true; }
    PlaceResult place(const Window& x, const Rect& r) override {
        if (auto f = fails.find(x.key.hwnd); f != fails.end()) return {f->second, {}};
        Rect n = r;
        if (auto s = minSize.find(x.key.hwnd); s != minSize.end()) n.w = std::max(n.w, s->second.first), n.h = std::max(n.h, s->second.second);
        if (auto s = maxSize.find(x.key.hwnd); s != maxSize.end()) n.w = std::min(n.w, s->second.first), n.h = std::min(n.h, s->second.second);
        auto& t = at(x.key.hwnd);
        t.rect = t.shown = n, t.state = WinState::Normal;
        return {Fail::None, n};
    }
    Fail minimize(const Window& x) override {
        if (auto f = fails.find(x.key.hwnd); f != fails.end()) return f->second;
        at(x.key.hwnd).state = WinState::Min;
        return Fail::None;
    }
    void raise(const std::vector<WinKey>& f) override { raised = f; }
    Fail restore(const Before& b) override { auto& t = at(b.key.hwnd); t.rect = t.shown = b.rect, t.state = b.state; return Fail::None; }
};
static WinKey K(uint64_t n) { return {n, 9}; }
struct Env {
    Fake os;
    Engine e{os};
    Book b;
    Env() { e.refresh(); }
    Area& A(wchar_t c) { for (auto& a : b.draft.areas) if (a.letter == c) return a; std::abort(); }
    void tpl(const wchar_t* mon, int i) { auto m = *e.mon(mon); applyTemplate(b.draft, m, templatesFor(m)[i]); }
    Outcome apply(bool gui = true) { auto m = e.match(b.draft); return e.apply(b.draft, m.sure, m.vague, gui); }
    uint64_t link(wchar_t c, int i) { auto w = e.linked(A(c).slots[i].id); return w ? w->key.hwnd : 0; }
};

static void geometry() {
    Env v;
    for (auto& m : v.os.m)
        for (auto& t : templatesFor(m)) {  // T30 틈과 겹침 없음
            applyTemplate(v.b.draft, m, t);
            long long sum = 0;
            std::vector<Rect> rs;
            for (auto& a : v.b.draft.areas)
                if (a.mon == m.id) {
                    sum += 1ll * a.r.w * a.r.h;
                    CHECK(a.r.x >= 0 && a.r.y >= 0 && a.r.r() <= m.work.w && a.r.b() <= m.work.h);
                    for (auto& o : rs) CHECK(a.r.r() <= o.x || o.r() <= a.r.x || a.r.b() <= o.y || o.b() <= a.r.y);
                    rs.push_back(a.r);
                }
            CHECK(sum == 1ll * m.work.w * m.work.h);
        }
    Rect w = v.os.m[0].work, r{0, 0, 1000, 700};
    setRatio(r, w, true, 1. / 3);
    CHECK(r.w == 853);
    Rect q{0, 0, 100, 700};
    setRatio(q, w, true, 2. / 3), CHECK(q.w + r.w == 2560);  // T25 1/3과 2/3 사이 틈 없음
    r = {1560, 0, 1000, 1400}, setRatio(r, w, true, .25), CHECK(r.x == 1920 && r.w == 640);  // 끝 유지
    r = {2000, 0, 300, 700}, setRatio(r, w, true, 1), CHECK(r.x == 0 && r.w == 2560);
    r = {0, 0, 300, 700}, setRatio(r, w, true, .01), CHECK(r.w == kMinW);
    r = {-50, 5000, 9999, 10}, fitArea(r, w), CHECK((r == Rect{0, 1280, 2560, 120}));
}
static void templatesKeepLinks() {
    Env v;
    v.tpl(L"lg", 5), v.tpl(L"aoc", 0);
    CHECK(v.b.draft.areas.size() == 6);
    v.A(L'A').hotkey = {7, '1'}, v.A(L'D').hotkey = {7, '4'};
    v.e.assign(v.b.draft, v.A(L'A').id, K(1)), v.e.assign(v.b.draft, v.A(L'C').id, K(4)), v.e.assign(v.b.draft, v.A(L'D').id, K(3));
    v.tpl(L"lg", 0);
    CHECK(v.b.draft.areas.size() == 4 && v.A(L'A').hotkey == (Hotkey{7, '1'}));
    CHECK(v.link(L'A', 0) == 1 && v.A(L'B').slots.size() == 2 && v.link(L'B', 0) == 4 && v.link(L'B', 1) == 3);
    std::set<wchar_t> ls;
    for (auto& a : v.b.draft.areas) ls.insert(a.letter);
    CHECK(ls.size() == 4);
}
static void applyRestore() {
    Env v;
    v.tpl(L"lg", 0);
    int A = v.A(L'A').id, B = v.A(L'B').id;
    v.e.assign(v.b.draft, A, K(1)), v.e.assign(v.b.draft, A, K(3)), v.e.assign(v.b.draft, B, K(4));
    CHECK(v.link(L'A', 0) == 3);  // T29 새 창이 맨 앞
    auto before = v.os.at(1).rect, other = v.os.at(5).rect;
    auto o = v.apply();
    CHECK(o.placed == 3 && o.changed && o.notes.empty());
    CHECK((v.os.at(1).rect == Rect{0, 0, 1280, 1400}) && (v.os.at(4).rect == Rect{1280, 0, 1280, 1400}));
    CHECK(v.os.at(5).rect == other);  // 미할당 창 유지
    CHECK(v.os.raised.size() == 3 && v.os.raised[0] == K(3) && v.os.raised[1] == K(1));
    CHECK(!v.apply().changed && v.e.history.size() == 1);  // 변경 없는 적용은 기록하지 않음
    CHECK(v.e.restore().placed == 3 && v.os.at(1).rect == before);
    CHECK(v.e.restore().msg == L"복원할 배치가 없습니다.");

    v.os.at(1).state = WinState::Max, v.os.at(3).state = WinState::Min, v.os.at(4).state = WinState::Full;
    v.e.refresh(), o = v.apply();
    CHECK(o.placed == 2 && o.skipped == 1 && v.os.at(1).state == WinState::Normal && v.os.at(4).state == WinState::Full);
    v.e.restore();
    CHECK(v.os.at(1).state == WinState::Max && v.os.at(3).state == WinState::Min);

    v.os.at(4).state = WinState::Normal, v.os.fails[4] = Fail::Elevated, v.os.minSize[1] = {1500, 200};
    v.e.refresh(), o = v.apply();
    CHECK(o.skipped == 1 && o.notes.size() == 2 && o.placed == 2 && v.os.at(1).rect.w == 1500);
    for (int i = 0; i < 13; ++i) v.os.at(3).rect.x = 10 + i, v.e.refresh(), v.apply();
    CHECK(v.e.history.size() == 10);  // T19
    v.os.w.erase(v.os.w.begin()), v.e.refresh();
    CHECK(!v.e.linked(v.A(L'A').slots[1].id) && v.A(L'A').r.w == 1280);  // T06 창 종료 후 영역 유지
}
static void sizeLimits() {
    auto two = [](Env& v, Rect a, Rect b) {
        v.tpl(L"lg", 0);
        v.A(L'A').r = a, v.A(L'B').r = b;
        v.e.assign(v.b.draft, v.A(L'A').id, K(1)), v.e.assign(v.b.draft, v.A(L'B').id, K(4));
    };
    auto small = [](Env& v, wchar_t c) { return v.e.tooSmall(v.b.draft, v.A(c), v.e.winsOf(v.A(c))); };
    {  // 배치 전에 확인하고, 옆 영역을 줄여 맞춤
        Env v;
        v.os.tells = true, v.os.minSize[1] = {392, 502};
        two(v, {0, 0, 300, 400}, {300, 0, 2260, 1400});
        CHECK(small(v, L'A') && !small(v, L'B') && v.e.canGrow(v.b.draft, v.A(L'A')));
        CHECK((v.e.least(v.b.draft, v.A(L'A')) == Rect{0, 0, 392, 502}) && (v.e.least(v.b.draft, v.A(L'B')) == Rect{0, 0, kMinW, kMinH}));
        auto g = v.e.grow(v.b.draft, v.A(L'A').id);
        CHECK((v.A(L'A').r == Rect{0, 0, 392, 502}) && (v.A(L'B').r == Rect{392, 0, 2168, 1400}));
        CHECK(g.cut.size() == 1 && g.over.empty() && !small(v, L'A') && !v.e.canGrow(v.b.draft, v.A(L'A')));
        auto o = v.apply();
        CHECK(o.placed == 2 && o.notes.empty());
    }
    {  // 오른쪽 끝 영역: 옆 모니터로 넘어가지 않고, 영역은 왼쪽으로 넓힘
        Env v;
        v.os.minSize[1] = {392, 502};
        two(v, {2360, 1100, 200, 300}, {0, 0, 2360, 1400});
        CHECK(!small(v, L'A'));  // 창이 미리 알려 주지 않음
        auto o = v.apply();
        CHECK((v.os.at(1).rect == Rect{2168, 898, 392, 502}));
        CHECK(o.notes.size() == 1 && o.notes[0].big == K(1) && o.notes[0].area == v.A(L'A').id && !o.skipped && o.placed == 2);
        CHECK(small(v, L'A'));  // 배치한 뒤에는 기억
        v.e.grow(v.b.draft, v.A(L'A').id);
        CHECK((v.A(L'A').r == Rect{2168, 898, 392, 502}) && (v.A(L'B').r == Rect{0, 0, 2168, 1400}));
        CHECK(v.apply().notes.empty() && v.e.restore().placed);
        v.os.minSize.clear(), v.A(L'A').r = {2360, 1100, 200, 300}, v.apply();
        CHECK(!small(v, L'A'));  // 창이 작아질 수 있게 바뀌면 다시 확인한 크기 사용
    }
    {  // 옆 영역의 창도 들어가지 않게 되면 줄이지 않고 겹침을 알림
        Env v;
        v.os.tells = true, v.os.minSize[1] = {800, 300}, v.os.minSize[4] = {2000, 300};
        two(v, {0, 0, 500, 1400}, {500, 0, 2060, 1400});
        auto g = v.e.grow(v.b.draft, v.A(L'A').id);
        CHECK(g.cut.empty() && g.over.size() == 1 && v.A(L'A').r.w == 800 && v.A(L'B').r.w == 2060);
    }
    {  // 모니터보다 큰 창, 배율이 다른 모니터, 최소화한 창
        Env v;
        v.os.tells = true, v.os.minSize[1] = {3000, 300}, v.os.at(4).state = WinState::Min, v.os.minSize[4] = {900, 900};
        v.e.refresh(), two(v, {0, 0, 2560, 700}, {0, 700, 800, 700});
        CHECK(small(v, L'A') && !v.e.canGrow(v.b.draft, v.A(L'A')) && small(v, L'B'));  // 최소화한 창도 미리 안내
        CHECK(v.e.least(v.b.draft, v.A(L'A')).w == 2560);  // 모니터보다 큰 창은 모니터 크기까지
        v.apply();
        CHECK(v.os.at(1).rect.x == 0 && small(v, L'B'));
        v.os.minSize[3] = {400, 500}, v.os.m[1].dpi = 144, v.e.refresh();
        v.tpl(L"aoc", 0);
        Area* a = nullptr;
        for (auto& x : v.b.draft.areas) if (x.mon == L"aoc") a = &x;
        a->r = {0, 0, 500, 700}, v.e.assign(v.b.draft, a->id, K(3));
        Rect n = v.e.needed(v.b.draft, *a, v.e.winsOf(*a));
        CHECK(n.w == 600 && n.h == 750);
    }
    {  // 나중에 제한을 정한 창, 답하지 않는 창, 관리자 권한 창
        Env v;
        two(v, {0, 0, 300, 400}, {300, 0, 700, 1400});
        CHECK(!small(v, L'A') && !v.e.updateLimits());
        v.os.tells = true, v.os.minSize[1] = {392, 502};
        CHECK(v.e.updateLimits() && small(v, L'A') && !v.e.updateLimits());
        v.os.mute = {1};
        CHECK(!v.e.updateLimits() && small(v, L'A'));  // 잠시 답하지 않아도 알던 크기 유지
        for (int i = 0; i < 9; ++i) v.e.updateLimits();
        v.os.asked = 0, v.e.updateLimits();
        CHECK(v.os.asked == 0);  // 계속 답하지 않는 창에는 더 묻지 않음
        v.os.locked = {5}, v.e.assign(v.b.draft, v.A(L'A').id, K(5));
        CHECK(v.e.denied(*v.e.win(K(5))) && !v.e.denied(*v.e.win(K(1))));
    }
    {  // 배치해서 확인한 크기는 창의 답이 그대로면 유지
        Env v;
        v.os.minSize[1] = {392, 502};
        two(v, {0, 0, 300, 400}, {300, 0, 700, 1400});
        v.apply();
        CHECK(small(v, L'A') && !v.e.updateLimits() && small(v, L'A'));
    }
    {  // 크기가 고정된 창
        Env v;
        v.os.tells = true, v.os.minSize[1] = v.os.maxSize[1] = {600, 400};
        two(v, {0, 0, 1000, 300}, {1000, 0, 1560, 1400});
        Rect f = v.e.filled(v.b.draft, v.A(L'A'), *v.e.win(K(1)));
        CHECK(f.w == 600 && f.h == 300 && small(v, L'A'));
        v.os.tells = false, v.os.maxSize[4] = {700, 700};
        CHECK(v.e.filled(v.b.draft, v.A(L'B'), *v.e.win(K(4))) == v.A(L'B').r);
        v.apply();
        CHECK(v.e.filled(v.b.draft, v.A(L'B'), *v.e.win(K(4))).w == 700);
        v.os.maxSize[4] = {1545, 1390}, v.apply();  // 글자 칸 때문에 조금 작아진 창은 제한으로 보지 않음
        CHECK(v.e.filled(v.b.draft, v.A(L'B'), *v.e.win(K(4))) == v.A(L'B').r);
    }
}
static void slotsRules() {
    Env v;
    v.tpl(L"lg", 0);
    int A = v.A(L'A').id, B = v.A(L'B').id;
    v.e.assign(v.b.draft, A, K(1)), v.e.assign(v.b.draft, A, K(4)), v.e.assign(v.b.draft, B, K(2));
    int s4 = v.A(L'A').slots[0].id;
    v.e.assign(v.b.draft, A, K(3), s4);  // T05 교체
    CHECK(v.link(L'A', 0) == 3 && v.link(L'A', 1) == 1 && v.A(L'A').slots[0].exe == L"explorer.exe");
    v.e.unlink(v.b.draft, A, v.A(L'A').slots[0].id);
    CHECK(v.A(L'A').slots.size() == 2 && !v.link(L'A', 0));
    auto m = v.e.match(v.b.draft);
    CHECK(m.sure.empty() && m.vague.empty());  // T16 분리한 창 자동 재연결 없음
    v.e.assign(v.b.draft, B, K(1));  // 다른 영역으로 옮기면 이전 자리 제거
    CHECK(v.A(L'A').slots.size() == 1 && v.A(L'B').slots.size() == 2);
    v.e.clearArea(v.A(L'B'));
    CHECK(v.A(L'B').slots.size() == 2 && !v.link(L'B', 0) && !v.link(L'B', 1));
    CHECK(v.e.assign(v.b.draft, B, K(2)) != L"" && v.e.assign(v.b.draft, B, K(2)).find(L"이미") == 0);
}
static void matching() {
    Env v;
    v.tpl(L"lg", 0);
    v.A(L'A').slots.push_back(makeSlot(L"explorer.exe")), v.A(L'B').slots.push_back(makeSlot(L"chrome.exe", L"예약"));
    auto m = v.e.match(v.b.draft);
    CHECK(m.sure.size() == 1 && m.sure[0].cand[0] == K(5) && m.vague.size() == 1 && m.vague[0].cand.size() == 3);
    CHECK(v.e.askAreas(v.b.draft, m).size() == 1);
    v.A(L'A').slots[0].kw = L"없는 제목";
    CHECK(v.e.match(v.b.draft).vague.empty() && v.e.askAreas(v.b.draft, v.e.match(v.b.draft)).empty());
    v.A(L'A').slots[0].kw = L"예약", v.A(L'A').slots[0].exe = L"chrome.exe";
    CHECK(v.e.match(v.b.draft).sure.empty() && v.e.match(v.b.draft).vague.size() == 2);  // 한 창이 두 조건과 일치
    v.os.at(5).here = false, v.e.refresh();
    CHECK(v.e.match(v.b.draft).vague.empty());  // T32 다른 데스크톱 제외
}
static void desktopsAndStore() {
    Env v;
    v.tpl(L"lg", 0);
    int A = v.A(L'A').id;
    v.e.assign(v.b.draft, A, K(1)), v.e.assign(v.b.draft, v.A(L'B').id, K(4));
    v.os.at(1).here = false, v.e.refresh();
    auto r = v.os.at(1).rect;
    auto o = v.apply();
    CHECK(o.placed == 1 && o.skipped == 1 && v.os.at(1).rect == r && v.link(L'A', 0) == 1 && v.e.hereWins().size() == 4);
    v.os.at(1).here = true, v.e.refresh();
    CHECK(v.apply().placed == 2);
    v.os.at(1).here = false, v.e.refresh(), o = v.e.restore();
    CHECK(o.skipped == 1 && o.placed == 0);

    Env u;  // T33 확인할 수 없는 스토어 앱
    u.os.add(8, kUnknownApp, L"날씨", {0, 0, 600, 500}), u.e.refresh(), u.tpl(L"lg", 0);
    u.e.assign(u.b.draft, u.A(L'A').id, K(8));
    CHECK(!u.A(L'A').slots[0].autoLink && u.apply().placed == 1);
    u.e.links.clear();
    auto m = u.e.match(u.b.draft);
    CHECK(m.sure.empty() && m.vague.size() == 1);
    u.e.assign(u.b.draft, u.A(L'A').id, K(1), u.A(L'A').slots[0].id);
    CHECK(u.A(L'A').slots[0].autoLink);
}
static void monitors() {
    Env v;
    v.tpl(L"aoc", 0);
    v.b.save(v.e), v.e.assign(v.b.draft, v.A(L'A').id, K(1));
    auto aoc = v.os.m[1];
    v.os.m.pop_back(), v.e.refresh();
    auto r = v.os.at(1).rect;
    auto o = v.apply();
    CHECK(o.placed == 0 && o.skipped == 1 && v.os.at(1).rect == r && v.e.missing(v.b.draft).size() == 1);  // T07
    v.e.setSub(L"aoc", L"lg"), v.apply();
    CHECK((v.os.at(1).rect == Rect{0, 0, 788, 700}));  // T13 같은 비율로 축소
    v.os.m.push_back(aoc), v.e.refresh();
    CHECK(v.e.subs.empty()), v.apply();
    CHECK((v.os.at(1).rect == Rect{2560, -185, 1080, 960}));
    v.os.m[0].full = {0, 0, 5000, 5000}, v.os.m[0].work = {0, 0, 5000, 5000}, v.os.m.pop_back(), v.e.refresh(), v.e.setSub(L"aoc", L"lg"), v.apply();
    CHECK((v.os.at(1).rect == Rect{0, 0, 1080, 960}));  // 더 큰 모니터는 원래 크기
    Env s;
    s.tpl(L"lg", 0), s.os.m[0].work = {0, 0, 1000, 700}, s.e.refresh();
    auto t = *s.e.target(s.b.draft, s.A(L'B'));
    CHECK(t.x >= 0 && t.r() <= 1000 && t.b() <= 700);  // 해상도 축소 후에도 화면 안
}
static void quick() {
    Env v;
    v.tpl(L"lg", 0), v.b.save(v.e);
    auto q = v.e.quickOpen(*v.b.layoutOf(v.b.draft.id), K(4));
    CHECK(q.need.size() == 2 && q.sel == K(4));
    int A = q.layout.areas[0].id, B = q.layout.areas[1].id;
    v.e.quickPut(q, A, K(4));
    CHECK(q.sel == K(1) && v.e.quickCount(q) == 1 && v.e.links.empty());  // T27 확정 전 연결 변경 없음
    v.e.quickPut(q, A, K(4)), CHECK(v.e.quickCount(q) == 0 && q.layout.areas[0].slots.empty());
    v.e.quickPut(q, B, K(4)), v.e.quickCommit(q);
    v.b.draft.areas = q.layout.areas;
    auto o = v.e.apply(v.b.draft, {}, {}, false);
    CHECK(o.placed == 1 && v.os.at(4).rect.x == 1280);
    CHECK(v.e.askAreas(v.b.draft, v.e.match(v.b.draft)).empty());  // T28 두 번째는 묻지 않음
    CHECK(v.b.current()->areas[1].slots.empty() && v.b.dirty());  // 저장된 레이아웃은 그대로
    v.e.resetRun();
    CHECK(!v.e.askAreas(v.b.draft, v.e.match(v.b.draft)).empty());
    Env n;  // 두 레이아웃
    n.tpl(L"lg", 0), n.b.save(n.e);
    int first = n.b.draft.id;
    n.b.openBlank(), n.tpl(L"aoc", 1);
    CHECK(n.b.quickLayouts().size() == 2 && n.b.layoutOf(first)->areas.size() == 2);
}
static void storage() {
    Env v;
    v.tpl(L"lg", 4);
    v.e.assign(v.b.draft, v.A(L'A').id, K(1));
    v.A(L'A').slots[0].kw = L"키워드 \"따옴표\"\\", v.A(L'B').hotkey = {6, 'Q'};
    v.b.rename(L"업무 🖥"), v.b.save(v.e), v.b.saveAs(L"회의", v.e);
    CHECK(v.e.links.size() == 2 && v.b.presets.size() == 2);
    Settings s;
    s.hist = 25, s.closeExits = true, s.keys[kQuick] = {};
    std::string t = serialize(s, v.b);
    for (auto x : {L"보고서", L"매출"}) CHECK(t.find(utf8(x)) == std::string::npos);  // T17 창 제목 미저장
    CHECK(t.find("\"version\": 1") != std::string::npos);  // T24
    Settings s2;
    Book b2;
    CHECK(deserialize(t, s2, b2) == LoadResult::Ok);
    CHECK(s2.hist == 25 && s2.closeExits && !s2.keys[kQuick] && s2.keys[kApply] == Settings{}.keys[kApply]);
    CHECK(b2.presets.size() == 2 && b2.presets[0].name == L"업무 🖥" && b2.draft.name == L"회의" && !b2.dirty());
    auto& a = b2.presets[0].areas[0];
    CHECK(a.r == v.b.presets[0].areas[0].r && a.slots[0].kw == L"키워드 \"따옴표\"\\" && b2.presets[0].areas[1].hotkey == (Hotkey{6, 'Q'}));
    CHECK(b2.presets[0].mons.at(L"lg").work.h == 1400 && serialize(s2, b2) == t);
    Book keep = b2;
    CHECK(deserialize("{", s2, b2) == LoadResult::Broken && deserialize("", s2, b2) == LoadResult::Broken && deserialize("[1,2]", s2, b2) == LoadResult::Broken);
    CHECK(deserialize("{\"version\": 2}", s2, b2) == LoadResult::Newer && b2.presets.size() == keep.presets.size());
    CHECK(deserialize("{\"version\":1,\"layouts\":[{\"areas\":[{\"rect\":[0,0,0,5]},{\"letter\":\"A\",\"rect\":[0,0,500,500]},{\"letter\":\"A\",\"rect\":[1,1,500,500]}]}]}", s2, b2) == LoadResult::Ok);
    CHECK(b2.presets[0].areas.size() == 2 && b2.presets[0].areas[1].letter == L'B');
    for (size_t i = 0; i < t.size(); i += 7) { Settings x; Book y; CHECK(deserialize(t.substr(0, i), x, y) == LoadResult::Broken); }
    v.b.removeCurrent(), CHECK(v.b.presets.size() == 1 && v.b.draft.name == L"업무 🖥");
}
static void minimized() {
    Env v;
    v.tpl(L"lg", 0);
    auto& d = v.b.draft;
    v.e.assign(d, v.A(L'A').id, K(1)), v.e.assign(d, kMinTray, K(4)), v.e.assign(d, kMinTray, K(3));
    CHECK(d.mins.size() == 2 && !v.e.linkOf(d, K(4)).first && v.e.linkOf(d, K(4)).second && v.b.dirty());
    CHECK(v.e.assign(d, kMinTray, K(4)).find(L"이미 최소화 칸") == 0 && d.mins.size() == 2);
    const Rect r3 = v.os.at(3).rect, r5 = v.os.at(5).rect;
    v.os.at(3).state = WinState::Max, v.e.refresh();
    auto o = v.apply();
    CHECK(o.placed == 3 && o.minimized == 2 && !o.skipped && o.msg == L"창 1개를 배치하고 2개를 최소화했습니다.");
    CHECK(v.os.at(4).state == WinState::Min && v.os.at(3).state == WinState::Min && v.os.at(1).state == WinState::Normal);
    CHECK(v.os.at(5).state == WinState::Normal && v.os.at(5).rect == r5 && v.os.raised == std::vector<WinKey>{K(1)});  // 넣지 않은 창은 유지
    CHECK(!v.apply().changed && v.e.history.size() == 1);  // 이미 최소화한 창은 이력에 남기지 않음
    CHECK(v.e.restore().placed == 3 && v.os.at(4).state == WinState::Normal && v.os.at(3).state == WinState::Max && v.os.at(3).rect == r3);
    // 한 창은 한 곳에만 유지
    v.e.assign(d, v.A(L'B').id, K(4)), CHECK(d.mins.size() == 1 && v.link(L'B', 0) == 4);
    v.e.assign(d, kMinTray, K(4)), CHECK(d.mins.size() == 2 && v.A(L'B').slots.empty());
    v.e.assign(d, kMinTray, K(5), d.mins[1].id), CHECK(d.mins.size() == 2 && !v.e.linkOf(d, K(4)).second && v.e.linkOf(d, K(5)).second);
    v.e.remove(d, kMinTray, d.mins[1].id), CHECK(d.mins.size() == 1 && !v.e.linkOf(d, K(5)).second);
    // 최소화할 수 없는 창
    v.e.resetRun(), d.mins.clear(), v.e.refresh();
    v.e.assign(d, kMinTray, K(2)), v.e.assign(d, kMinTray, K(3)), v.e.assign(d, kMinTray, K(4)), v.e.assign(d, kMinTray, K(5));
    v.os.fails[2] = Fail::Elevated, v.os.fails[3] = Fail::Hung, v.os.at(4).state = WinState::Full, v.os.at(5).here = false, v.e.refresh();
    Layout only = d;
    only.areas.clear();
    o = v.e.apply(only, {}, {}, true);
    CHECK(!o.placed && o.skipped == 4 && !o.changed && o.notes[0].areas.empty() && o.notes[0].text.find(L"관리자 권한") != std::wstring::npos && v.os.at(4).state == WinState::Full);
    // 자동 연결: 하나면 연결하고 여러 개면 묻기
    Env n;
    auto& l = n.b.draft;
    l.mins = {makeSlot(L"chrome.exe", L"매출")};
    auto m = n.e.match(l);
    CHECK(m.sure.size() == 1 && m.sure[0].area == kMinTray && n.e.askAreas(l, m).empty() && n.b.quickLayouts().size() == 1);
    CHECK(n.apply(false).msg == L"창 1개를 최소화했습니다." && n.os.at(4).state == WinState::Min && n.os.at(5).state == WinState::Normal);
    n.e.resetRun(), n.e.restore(), l.mins = {makeSlot(L"chrome.exe")}, n.os.at(4).state = WinState::Normal, n.e.refresh();
    m = n.e.match(l);
    CHECK(m.vague.size() == 1 && n.e.askAreas(l, m) == std::vector<int>{kMinTray});
    o = n.apply(false);
    CHECK(!o.placed && o.notes.size() == 1 && o.notes[0].text.find(L"최소화할 ") != std::wstring::npos && n.os.at(4).state == WinState::Normal);
    {  // 최소화할 창 여러 개 고르기: 조건이 같은 자리는 한 목록, 모자란 자리는 추가
        Env c;
        auto& t = c.b.draft;
        t.mins = {makeSlot(L"explorer.exe"), makeSlot(L"chrome.exe"), makeSlot(L"explorer.exe"), makeSlot(L"explorer.exe", L"o")};
        c.os.at(1).title = L"foo", c.os.at(2).title = L"boo", c.e.refresh();
        const auto vague = c.e.match(t).vague;
        const auto ask = c.e.choices(t, vague);
        const std::vector<int> two{t.mins[0].id, t.mins[2].id};
        CHECK(vague.size() == 4 && ask.size() == 3 && ask[0].many() && ask[0].slots == two && ask[0].cand.size() == 3 && ask[2].kw == L"o" && ask[2].cand.size() == 2);
        const int s0 = t.mins[0].id, s1 = t.mins[1].id, s3 = t.mins[3].id;
        Layout keep = t;
        auto left = c.e.choose(t, vague, {{s0, {K(3)}}, {s1, {}}});  // 덜 고르면 남은 자리는 비워 둠
        CHECK(left.size() == 3 && t.same(keep) && c.e.linked(s0)->key == K(3) && c.e.linkOf(t, K(1)).second == nullptr);
        c.e.resetRun();
        left = c.e.choose(t, vague, {{s1, {K(4), K(5), K(99)}}, {s3, {K(1), K(2)}}, {s0, {K(3)}}});  // 닫힌 창은 제외
        CHECK(left.size() == 1 && t.mins.size() == 6 && t.mins[4].exe == L"chrome.exe" && t.mins[5].kw == L"o" && t.mins[5].autoLink && t.mins[4].id != t.mins[5].id);
        o = c.e.apply(t, {}, left, true);
        CHECK(o.minimized == 5 && o.skipped == 1 && c.os.at(1).state == WinState::Min && c.os.at(5).state == WinState::Min);
        c.e.restore(), CHECK(c.os.at(1).state == WinState::Normal && c.os.at(5).state == WinState::Normal);
        // 영역은 자리마다 하나씩 고르고 자리를 추가하지 않음
        Env a;
        a.tpl(L"lg", 0);
        auto& g = a.b.draft;
        g.areas[0].slots = {makeSlot(L"chrome.exe"), makeSlot(L"chrome.exe")};
        const auto av = a.e.match(g).vague;
        CHECK(a.e.choices(g, av).size() == 2 && !a.e.choices(g, av)[0].many());
        CHECK(a.e.choose(g, av, {{g.areas[0].slots[0].id, {K(4), K(5)}}}).size() == 1 && g.areas[0].slots.size() == 2 && !a.e.linkOf(g, K(5)).second);
    }
    // 분리한 창은 다시 자동 연결하지 않음
    n.e.link(l, kMinTray, l.mins[0].id, K(4)), n.e.unlink(l, kMinTray, l.mins[0].id), m = n.e.match(l);
    CHECK(m.sure.size() == 1 && m.sure[0].cand[0] == K(5));
    // 분리·비움 기록은 다른 레이아웃의 최소화 칸에 영향 없음
    Layout other;
    other.id = newId(), other.mins = {makeSlot(L"chrome.exe")};
    CHECK(n.e.match(other).vague.size() == 1);
    n.e.quickCommit(n.e.quickOpen(l, {})), n.e.resetRun();
    Layout none;
    none.id = newId(), n.e.quickCommit(n.e.quickOpen(none, {}));
    CHECK(n.e.askAreas(other, n.e.match(other)) == std::vector<int>{kMinTray});
    // 빠른 배치에서 고르기
    n.e.resetRun(), n.tpl(L"lg", 0), n.b.save(n.e);
    auto q = n.e.quickOpen(l, K(4));
    n.e.quickPut(q, kMinTray, K(4)), CHECK(!n.e.quickLink(q, K(4)).first && n.e.quickLink(q, K(4)).second && n.e.quickCount(q) == 1 && q.layout.mins.size() == 1 && q.sel != K(4));
    n.e.quickPut(q, kMinTray, K(1)), n.e.quickPut(q, q.layout.areas[0].id, K(4)), CHECK(q.layout.mins.size() == 2 && n.e.quickLink(q, K(4)).first);
    n.e.quickPut(q, kMinTray, K(4)), n.e.quickCommit(q);
    CHECK(!q.layout.same(l)), l.copyFrom(q.layout);
    CHECK(n.e.linked(l.mins[0].id) && n.e.linked(l.mins[1].id) && n.e.apply(l, {}, {}, false).minimized == 2 && n.os.at(1).state == WinState::Min && n.os.at(4).state == WinState::Min);
    // 저장, 복제, 다시 실행
    n.b.save(n.e), CHECK(!n.b.dirty());
    n.b.saveAs(L"사본", n.e), CHECK(n.b.draft.mins[0].id != n.b.presets[0].mins[0].id && n.e.linked(n.b.draft.mins[0].id));
    Settings s;
    Book b2;
    const std::string t = serialize(s, n.b);
    CHECK(deserialize(t, s, b2) == LoadResult::Ok && b2.draft.mins.size() == 2 && serialize(s, b2) == t && t.find("minimized") != std::string::npos && t.find(utf8(L"보고서")) == std::string::npos);
    int at = 0;
    Engine e{n.os};
    e.refresh();
    CHECK(restoreSession(sessionText(n.b, n.e, kMinTray), b2, e, at) && at == kMinTray && !b2.dirty() && e.winsOf(b2.draft.mins).size() == 2);
    b2.draft.mins.clear(), CHECK(b2.dirty()), b2.revert(), CHECK(b2.draft.mins.size() == 2);
    CHECK(deserialize("{\"version\":1,\"layouts\":[{\"minimized\":[{},{\"program\":\"a.exe\"}]},{\"minimized\":5}]}", s, b2) == LoadResult::Ok && b2.presets[0].mins.size() == 1 && b2.presets[1].mins.empty());
    CHECK(serialize(s, Env{}.b).find("minimized") == std::string::npos);  // 쓰지 않으면 저장 파일도 그대로
}
static void nicknames() {
    Env v;
    v.tpl(L"lg", 0), v.tpl(L"aoc", 1);
    auto& d = v.b.draft;
    v.e.setNick(d, L"lg", L"왼쪽");
    CHECK(v.e.mon(L"lg")->name == L"왼쪽" && v.e.mon(L"lg")->real == L"LG" && v.e.mon(L"aoc")->name == L"AOC" && v.e.where(*v.e.win(K(1))).find(L"왼쪽, ") == 0);
    v.e.refresh(), CHECK(v.e.mon(L"lg")->name == L"왼쪽" && v.e.mon(L"lg")->real == L"LG");
    // 다른 모니터와 같은 이름은 거절. 자기 이름과 빈 이름은 허용
    CHECK(!v.e.nickError(d, L"aoc", L"왼쪽").empty() && !v.e.nickError(d, L"lg", L"aoc").empty() && v.e.nickError(d, L"lg", L"왼쪽").empty() && v.e.nickError(d, L"lg", L"").empty() && v.e.nickError(d, L"aoc", L"왼쪽 위").empty());
    CHECK(!v.e.nickError(d, L"aoc", L"lg").empty());  // 닉네임을 쓰는 모니터의 원래 이름도 거절
    // 저장 파일에는 장치 이름과 닉네임을 따로 기록
    v.b.save(v.e);
    Settings s, s2;
    CHECK(serialize(s, v.b).find("monitorNames") == std::string::npos && serialize(s, v.b).find(utf8(L"왼쪽")) == std::string::npos);
    s.nicks = v.e.nicks;
    Book b2;
    const std::string t = serialize(s, v.b);
    CHECK(deserialize(t, s2, b2) == LoadResult::Ok && s2.nicks == s.nicks && serialize(s2, b2) == t && !v.b.dirty());
    // 분리된 모니터에도 적용하고, 지우면 장치 이름으로 복귀
    v.os.m.erase(v.os.m.begin()), v.e.refresh();
    CHECK(v.e.monInfo(d, L"lg").name == L"왼쪽" && !v.e.nickError(d, L"aoc", L"왼쪽").empty());
    CHECK(v.e.apply(d, {}, {}, true).notes[0].text.find(L"왼쪽 모니터") == 0);
    v.e.setNick(d, L"lg", L""), CHECK(v.e.monInfo(d, L"lg").name == L"LG" && v.e.nicks.empty());
    v.e.setNick(d, L"aoc", L"AOC"), CHECK(v.e.nicks.empty());
    CHECK(deserialize("{\"version\":1,\"settings\":{\"monitorNames\":[{},5,{\"id\":\"a\"},{\"id\":\"b\",\"name\":\"" + std::string(99, 'x') + "\"}]}}", s2, b2) == LoadResult::Ok && s2.nicks.size() == 1 && s2.nicks[L"b"].size() == kNickMax);
}
static void icons() {
    for (auto s : {L"💼", L"✏️", L"☕", L"1️⃣", L"👨‍👩‍👧", L"👍🏽", L"🇰🇷", L"🏴\U000E0067\U000E0062\U000E007F"}) CHECK(oneEmoji(s) == s && oneEmoji(L"  " + std::wstring(s) + L" ") == s);
    for (auto s : {L"", L" ", L"가", L"A", L"1", L"#", L"💼📊", L"💼a", L"a💼", L"🇰", L"\x200D", L"💼\x200D", L"\xD83D", L"\xFE0F"}) CHECK(oneEmoji(s).empty());
    CHECK(oneEmoji(std::wstring(40, L'☕')).empty());
    Env v;
    v.tpl(L"lg", 0);
    auto& b = v.b;
    b.setIcon(L"💼"), b.save(v.e);
    Settings s, s2;
    Book b2;
    const std::string t = serialize(s, b);
    CHECK(t.find(utf8(L"💼")) != std::string::npos && deserialize(t, s2, b2) == LoadResult::Ok && b2.draft.icon == L"💼" && b2.presets[0].icon == L"💼" && serialize(s2, b2) == t);
    // 저장한 레이아웃은 이름처럼 바로 바뀌고, 사본에도 이어짐
    b.setIcon(L"☕"), CHECK(!b.dirty() && b.current()->icon == L"☕");
    b.saveAs(L"사본", v.e), b.setIcon(L""), CHECK(b.presets[0].icon == L"☕" && b.presets[1].icon.empty() && serialize(s, b).find(utf8(L"☕")) != std::string::npos);
    b.load(b.presets[0].id), b.revert(), CHECK(b.draft.icon == L"☕");
    b.load(b.presets[1].id), b.removeCurrent(), CHECK(b.draft.icon == L"☕");
    b.setIcon(L""), CHECK(serialize(s, b).find("\"icon\"") == std::string::npos);
    CHECK(deserialize("{\"version\":1,\"layouts\":[{\"name\":\"a\",\"icon\":\"abc\"},{\"name\":\"b\",\"icon\":5}]}", s2, b2) == LoadResult::Ok && b2.presets.size() == 2 && b2.presets[0].icon.empty() && b2.presets[1].icon.empty());
}
static void paths() {
    CHECK(pathTail(L"C:\\a\\build\\Release", 2) == L"...build\\Release" && pathTail(L"C:\\a\\build\\Release\\", 1) == L"...Release");
    CHECK(pathTail(L"C:\\Users\\나", 2) == L"...Users\\나" && pathTail(L"C:\\Users", 2) == L"C:\\Users" && pathTail(L"C:\\", 2) == L"C:\\" && pathTail(L"C:\\", 1) == L"C:\\");
    CHECK(pathTail(L"\\\\srv\\share", 2) == L"\\\\srv\\share" && pathTail(L"\\\\srv\\share\\a", 2) == L"...share\\a" && pathTail(L"", 2).empty() && pathTail(L"\\", 1) == L"\\");
    Env v;
    v.os.at(1).path = L"C:\\a\\build\\Release", v.os.at(2).path = L"D:\\b\\build\\Release", v.os.at(3).path = L"C:\\a\\docs", v.e.refresh();
    auto f = [&](int k, int n) { return v.e.folder(*v.e.win(K(k)), n); };
    CHECK(f(1, 2) == L"...build\\Release (1)" && f(2, 2) == L"...build\\Release (2)" && f(2, 1) == L"...Release (2)" && f(3, 2) == L"...a\\docs");
}
static void dropSize() {
    Env v;
    const Monitor lg = *v.e.mon(L"lg");
    CHECK((v.e.sizeOn(*v.e.win(K(1)), lg) == Rect{0, 0, 1000, 680}));
    v.os.m[1].dpi = 144, v.e.refresh();
    CHECK((v.e.sizeOn(*v.e.win(K(1)), *v.e.mon(L"aoc")) == Rect{0, 0, 1500, 1020}) && (v.e.sizeOn(*v.e.win(K(2)), lg) == Rect{0, 0, 600, 467}));
    Env u;
    u.os.tells = true, u.os.minSize[1] = {1100, 300}, u.os.maxSize[1] = {1200, 500};
    CHECK((u.e.sizeOn(*u.e.win(K(1)), lg) == Rect{0, 0, 1100, 500}));
    u.os.at(4).state = WinState::Max, u.os.at(4).shown = lg.work, u.os.at(5).state = WinState::Min, u.e.refresh();
    CHECK((u.e.sizeOn(*u.e.win(K(4)), lg) == Rect{0, 0, 2560, 1400}) && (u.e.sizeOn(*u.e.win(K(5)), lg) == Rect{0, 0, 1000, 700}));
}
static void session() {
    auto pass = [](Env& v, int sel, Book& b, Engine& e, int& at) {
        Settings s;
        CHECK(deserialize(serialize(s, v.b), s, b) == LoadResult::Ok);
        at = 0;
        return restoreSession(sessionText(v.b, v.e, sel), b, e, at);
    };
    Env v;
    applyTemplate(v.b.draft, v.e.mons[0], templatesFor(v.e.mons[0])[0]);
    v.e.assign(v.b.draft, v.A(L'A').id, K(1)), v.e.assign(v.b.draft, v.A(L'A').id, K(4)), v.e.assign(v.b.draft, v.A(L'B').id, K(2));
    auto linked = [](Book& b, Engine& e, wchar_t c) { std::set<uint64_t> r; for (auto& a : b.draft.areas) if (a.letter == c) for (auto w : e.winsOf(a)) r.insert(w->key.hwnd); return r; };
    for (int step = 0; step < 3; ++step) {  // 저장 전, 저장 직후, 저장한 뒤 변경
        if (step == 1) v.b.rename(L"업무"), v.b.save(v.e);
        if (step == 2) v.A(L'B').r.w -= 100;
        Engine e{v.os};
        e.refresh();
        Book b;
        int at = 0;
        CHECK(pass(v, v.A(L'B').id, b, e, at));
        CHECK(b.dirty() == (step != 1) && b.presets.size() == (step ? 1u : 0u) && (b.current() != nullptr) == (step > 0) && b.draft.name == v.b.draft.name);
        CHECK(linked(b, e, L'A') == linked(v.b, v.e, L'A') && linked(b, e, L'B') == std::set<uint64_t>{2} && e.links.size() == 3);
        CHECK(b.draft.area(at) && b.draft.area(at)->letter == L'B' && b.draft.area(at)->r == v.A(L'B').r);
    }
    v.os.w.erase(v.os.w.begin());  // 다시 실행하는 사이 닫힌 창
    Engine e{v.os};
    e.refresh();
    Book b;
    int at = 0;
    CHECK(pass(v, 0, b, e, at) && !at && e.links.size() == 2);
    Book keep = b;
    for (auto t : {"", "{", "{}", "{\"layout\": \"{\"}"}) CHECK(!restoreSession(t, b, e, at) && b.draft.areas == keep.draft.areas);
}
int main() {
    SetConsoleOutputCP(CP_UTF8);
    geometry(), templatesKeepLinks(), applyRestore(), sizeLimits(), slotsRules(), matching(), desktopsAndStore(), monitors(), quick(), storage(), dropSize(), paths(), session(), minimized(), nicknames(), icons();
    return report("core");
}

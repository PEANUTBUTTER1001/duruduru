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
    std::map<uint64_t, std::pair<int, int>> minSize;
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
        auto& t = at(x.key.hwnd);
        t.rect = t.shown = n, t.state = WinState::Normal;
        return {Fail::None, n};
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
static void slotsRules() {
    Env v;
    v.tpl(L"lg", 0);
    int A = v.A(L'A').id, B = v.A(L'B').id;
    v.e.assign(v.b.draft, A, K(1)), v.e.assign(v.b.draft, A, K(4)), v.e.assign(v.b.draft, B, K(2));
    int s4 = v.A(L'A').slots[0].id;
    v.e.assign(v.b.draft, A, K(3), s4);  // T05 교체
    CHECK(v.link(L'A', 0) == 3 && v.link(L'A', 1) == 1 && v.A(L'A').slots[0].exe == L"explorer.exe");
    v.e.unlink(A, v.A(L'A').slots[0].id);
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
int main() {
    SetConsoleOutputCP(CP_UTF8);
    geometry(), templatesKeepLinks(), applyRestore(), slotsRules(), matching(), desktopsAndStore(), monitors(), quick(), storage();
    return report("core");
}

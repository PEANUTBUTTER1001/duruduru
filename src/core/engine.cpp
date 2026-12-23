#include "engine.h"

#include <cmath>

namespace dd {
using std::wstring;

static wstring programOf(const Engine& e, const wstring& exe) {
    if (isUnknown(exe)) return L"Windows 앱";
    for (auto& w : e.wins)
        if (w.exe == exe && !w.program.empty()) return w.program;
    auto n = exe.rfind(L'.');
    return n == wstring::npos ? exe : exe.substr(0, n);
}
static wstring size(const Rect& r) { return std::to_wstring(r.w) + L" × " + std::to_wstring(r.h); }

void Engine::refresh() {
    os.scan(wins, mons);
    for (auto& m : mons) m.real = m.name, nameMon(m);
    std::erase_if(links, [&](auto& p) { return !win(p.second); });
    std::erase_if(limits_, [&](auto& p) { return !win(p.first); });
    for (auto& [_, v] : released) std::erase_if(v, [&](WinKey k) { return !win(k); });
    std::erase_if(subs, [&](auto& p) { return on(p.first) || !on(p.second); });
}
const Window* Engine::win(WinKey k) const {
    for (auto& w : wins)
        if (w.key == k) return &w;
    return nullptr;
}
const Monitor* Engine::mon(const wstring& id) const {
    for (auto& m : mons)
        if (m.id == id) return &m;
    return nullptr;
}
const Monitor* Engine::primary() const {
    for (auto& m : mons)
        if (m.primary) return &m;
    return mons.empty() ? nullptr : &mons[0];
}
const Monitor* Engine::monAt(const Rect& r) const {
    for (auto& m : mons)
        if (m.full.has(r.x + r.w / 2., r.y + r.h / 2.)) return &m;
    return nullptr;
}
std::vector<const Window*> Engine::hereWins() const {
    std::vector<const Window*> v;
    for (auto& w : wins)
        if (w.here) v.push_back(&w);
    return v;
}
wstring Engine::label(const Window& w) const {
    std::vector<uint64_t> same;  // 앞뒤 순서가 바뀌어도 번호가 유지되도록 창 핸들 순서 사용
    for (auto& o : wins)
        if (o.here == w.here && o.exe == w.exe && o.title == w.title) same.push_back(o.key.hwnd);
    if (same.size() < 2) return w.title;
    std::sort(same.begin(), same.end());
    auto i = std::find(same.begin(), same.end(), w.key.hwnd) - same.begin();
    return w.title + L" (" + std::to_wstring(i + 1) + L")";
}
wstring Engine::folder(const Window& w, int n) const {
    std::vector<uint64_t> same;
    const wstring t = pathTail(w.path, 2);
    for (auto& o : wins)
        if (o.here == w.here && !o.path.empty() && pathTail(o.path, 2) == t) same.push_back(o.key.hwnd);
    std::sort(same.begin(), same.end());
    auto i = std::find(same.begin(), same.end(), w.key.hwnd) - same.begin();
    return pathTail(w.path, n) + (same.size() < 2 ? L"" : L" (" + std::to_wstring(i + 1) + L")");
}
wstring Engine::where(const Window& w) const {
    if (!w.here) return L"다른 데스크톱";
    const Monitor* m = monAt(w.shown);
    if (!m) m = primary();
    if (!m) return L"";
    if (w.state != WinState::Normal)
        return m->name + L", " + (w.state == WinState::Max ? L"최대화" : w.state == WinState::Min ? L"최소화" : L"전체 화면");
    double h = (w.shown.x + w.shown.w / 2. - m->full.x) / m->full.w, v = (w.shown.y + w.shown.h / 2. - m->full.y) / m->full.h;
    wstring p = h < .42 ? L"왼쪽" : h > .58 ? L"오른쪽" : L"", q = v < .42 ? L"위" : v > .58 ? L"아래" : L"";
    if (!p.empty() && !q.empty()) p += L" ";
    p += q;
    return m->name + L", " + (p.empty() ? L"가운데" : p);
}

const Window* Engine::linked(int slotId) const {
    auto i = links.find(slotId);
    return i == links.end() ? nullptr : win(i->second);
}
std::pair<const Area*, const Slot*> Engine::linkOf(const Layout& l, WinKey k) const {
    for (auto& a : l.areas)
        for (auto& s : a.slots) {
            auto i = links.find(s.id);
            if (i != links.end() && i->second == k) return {&a, &s};
        }
    for (auto& s : l.mins)
        if (auto i = links.find(s.id); i != links.end() && i->second == k) return {nullptr, &s};
    return {nullptr, nullptr};
}
std::vector<const Window*> Engine::winsOf(const std::vector<Slot>& slots) const {
    std::vector<const Window*> v;
    for (auto& s : slots)
        if (auto w = linked(s.id)) v.push_back(w);
    return v;
}
std::vector<wstring> Engine::missing(const Layout& l) const {
    std::vector<wstring> v;
    for (auto& a : l.areas)
        if (!on(a.mon) && std::find(v.begin(), v.end(), a.mon) == v.end()) v.push_back(a.mon);
    return v;
}
void Engine::nameMon(Monitor& m) const {
    if (m.real.empty()) m.real = m.name;
    auto i = nicks.find(m.id);
    m.name = i == nicks.end() ? m.real : i->second;
}
wstring Engine::nickError(const Layout& l, const wstring& id, const wstring& nick) const {
    if (nick.empty() || nick == monInfo(l, id).real) return L"";
    auto eq = [&](const wstring& s) { return s.size() == nick.size() && containsNoCase(s, nick); };
    auto same = [&](const Monitor& m) { return m.id != id && (eq(m.name) || eq(m.real)); };  // 원래 이름으로 되돌려도 겹치지 않게
    bool used = std::any_of(mons.begin(), mons.end(), same);
    for (auto& i : missing(l)) used |= same(monInfo(l, i));
    return used ? L"다른 모니터에서 쓰고 있는 이름입니다." : L"";
}
void Engine::setNick(const Layout& l, const wstring& id, const wstring& nick) {
    if (nick.empty() || nick == monInfo(l, id).real) nicks.erase(id);
    else nicks[id] = nick;
    for (auto& m : mons) nameMon(m);
}
Monitor Engine::monInfo(const Layout& l, const wstring& id) const {
    if (auto m = mon(id)) return *m;
    auto i = l.mons.find(id);
    Monitor m;
    if (i != l.mons.end()) m = i->second;
    else m.name = L"알 수 없는 모니터", m.full = m.work = {0, 0, 1920, 1080};
    m.id = id, nameMon(m);
    return m;
}
std::optional<Rect> Engine::target(const Layout& l, const Area& a) const {
    if (auto m = mon(a.mon)) {
        Rect r = a.r;
        fitArea(r, m->work);  // 해상도가 줄어든 경우에도 화면 밖으로 배치하지 않음
        return Rect{m->work.x + r.x, m->work.y + r.y, r.w, r.h};
    }
    auto s = subs.find(a.mon);
    const Monitor* n = s == subs.end() ? nullptr : mon(s->second);
    if (!n) return std::nullopt;
    Rect o = monInfo(l, a.mon).work;
    double f = std::min({1., (double)n->work.w / o.w, (double)n->work.h / o.h});
    auto R = [f](int v) { return (int)std::lround(v * f); };
    return Rect{n->work.x + R(a.r.x), n->work.y + R(a.r.y), R(a.r.r()) - R(a.r.x), R(a.r.b()) - R(a.r.y)};
}

// ---- 창의 최소 크기 ----
static SizeLimit scaled(SizeLimit m, unsigned dpi) {
    auto f = [&](int v) { return m.dpi == dpi || !m.dpi ? v : (int)std::lround((double)v * dpi / m.dpi); };
    return {f(m.w), f(m.h), f(m.maxW), f(m.maxH), dpi, m.failed, m.denied};
}
static bool hits(const Rect& a, const Rect& b) { return a.x < b.r() && b.x < a.r() && a.y < b.b() && b.y < a.b(); }

SizeLimit Engine::limit(const Window& w, unsigned dpi) const {
    return scaled(known(w).now, dpi);
}
Engine::Known& Engine::known(const Window& w) const {
    if (auto i = limits_.find(w.key); i != limits_.end()) return i->second;
    SizeLimit t = os.limits(w);
    return limits_[w.key] = {t, t, t.failed};
}
bool Engine::updateLimits() {
    bool changed = false;
    for (auto& [key, k] : limits_) {  // 막 실행한 앱은 나중에 제한을 정하기도 하므로 다시 확인
        const Window* w = win(key);
        if (!w || k.fails >= 5) continue;  // 계속 답하지 않는 창은 더 기다리지 않음
        SizeLimit t = os.limits(*w);
        k.fails = t.failed ? k.fails + 1 : 0;
        if (t.failed || t == k.told) continue;
        k.told = k.now = t, changed = true;
    }
    return changed;
}
Rect Engine::needed(const Layout& l, const Area& a, const std::vector<const Window*>& in) const {
    Rect r = a.r;
    const unsigned dpi = monInfo(l, a.mon).dpi;
    for (auto w : in) {
        SizeLimit m = limit(*w, dpi);
        r.w = std::max(r.w, m.w), r.h = std::max(r.h, m.h);
    }
    return r;
}
Rect Engine::filled(const Layout& l, const Area& a, const Window& w) const {
    SizeLimit m = limit(w, monInfo(l, a.mon).dpi);
    Rect r = a.r;
    if (m.maxW) r.w = std::min(r.w, std::max(m.maxW, m.w));
    if (m.maxH) r.h = std::min(r.h, std::max(m.maxH, m.h));
    return r;
}
Rect Engine::least(const Layout& l, const Area& a) const {
    Area t = a;
    t.r = {0, 0, kMinW, kMinH};
    Rect r = needed(l, t, winsOf(a)), w = monInfo(l, a.mon).work;
    return {0, 0, std::min(r.w, w.w), std::min(r.h, w.h)};
}
Rect Engine::sizeOn(const Window& w, const Monitor& m) const {
    const Rect& r = w.state == WinState::Max || w.state == WinState::Full ? w.shown : w.rect;
    const Monitor* from = monAt(r);
    const SizeLimit k = limit(w, m.dpi);
    auto f = [&](int v, int lo, int hi) {
        if (from && from->dpi && from->dpi != m.dpi) v = (int)std::lround((double)v * m.dpi / from->dpi);
        return std::max(hi ? std::min(v, hi) : v, lo);
    };
    return {0, 0, f(r.w, k.w, k.maxW), f(r.h, k.h, k.maxH)};
}
bool Engine::tooSmall(const Layout& l, const Area& a, const std::vector<const Window*>& in) const { return !(needed(l, a, in) == a.r); }
Rect Engine::grown(const Layout& l, const Area& a) const {
    Rect r = needed(l, a, winsOf(a));
    if (!(r == a.r)) fitArea(r, monInfo(l, a.mon).work);
    return r;
}
bool Engine::canGrow(const Layout& l, const Area& a) const {
    Rect r = grown(l, a);
    return r.w > a.r.w || r.h > a.r.h;
}
Engine::Grown Engine::grow(Layout& l, int areaId) const {
    Grown g;
    Area* a = l.area(areaId);
    if (!a || !canGrow(l, *a)) return g;
    const Rect o = a->r, n = a->r = grown(l, *a);
    for (auto& b : l.areas) {
        if (b.id == areaId || b.mon != a->mon || hits(b.r, o) || !hits(b.r, n)) continue;
        // 맞닿아 있던 영역은 겹친 만큼 줄임. 그 영역의 창도 들어가지 않게 되면 그대로 둠
        Rect best;
        auto tryCut = [&](Rect c, bool x) {
            Area t = b;
            t.r = c;
            if (x ? c.w < kMinW : c.h < kMinH) return;
            Rect q = needed(l, t, winsOf(b));
            if (x ? q.w > c.w : q.h > c.h) return;
            if ((int64_t)c.w * c.h > (int64_t)best.w * best.h) best = c;
        };
        if (b.r.x >= o.r()) tryCut({n.r(), b.r.y, b.r.r() - n.r(), b.r.h}, true);
        else if (b.r.r() <= o.x) tryCut({b.r.x, b.r.y, n.x - b.r.x, b.r.h}, true);
        if (b.r.y >= o.b()) tryCut({b.r.x, n.b(), b.r.w, b.r.b() - n.b()}, false);
        else if (b.r.b() <= o.y) tryCut({b.r.x, b.r.y, b.r.w, n.y - b.r.y}, false);
        if (best.w) b.r = best, g.cut.push_back(b.letter);
        else g.over.push_back(b.letter);
    }
    return g;
}
void Engine::learn(const Window& w, const Rect& want, const Rect& got, unsigned dpi) {
    SizeLimit& m = known(w).now;
    m = scaled(m, dpi);
    m.w = got.w > want.w ? got.w : std::min(m.w, got.w);
    m.h = got.h > want.h ? got.h : std::min(m.h, got.h);
    // 글자 칸에 맞춰 조금 작아지는 창(명령 프롬프트 등)은 크기 제한으로 보지 않음
    const int near = (int)(dpi / 2);
    auto top = [near](int max, int want, int got) { return want - got > near ? got : max < got ? 0 : max; };
    m.maxW = top(m.maxW, want.w, got.w), m.maxH = top(m.maxH, want.h, got.h);
}

bool Engine::isReleased(int areaId, WinKey k) const {
    auto i = released.find(areaId);
    return i != released.end() && std::find(i->second.begin(), i->second.end(), k) != i->second.end();
}
void Engine::link(const Layout& l, int areaId, int slotId, WinKey k) {
    links[slotId] = k;
    if (auto i = released.find(keyOf(l, areaId)); i != released.end()) std::erase(i->second, k);
}
wstring Engine::assign(Layout& l, int areaId, WinKey k, int slotId) {
    auto* to = l.slotsOf(areaId);
    const Window* w = win(k);
    if (!to || !w) return L"";
    const wstring name = areaId == kMinTray ? L"최소화 칸" : L"영역 " + wstring(1, l.area(areaId)->letter);
    auto [pa, ps] = linkOf(l, k);
    if (ps) {
        const int from = pa ? pa->id : kMinTray, sid = ps->id;
        if (from == areaId && (!slotId || sid == slotId)) return L"이미 " + name + L"에 있는 창입니다.";
        links.erase(sid);  // 이전 자리와 조건까지 제거
        std::erase_if(*l.slotsOf(from), [sid](const Slot& s) { return s.id == sid; });
        if (from != areaId) release(keyOf(l, from), k);
    }
    auto it = std::find_if(to->begin(), to->end(), [&](const Slot& s) { return slotId && s.id == slotId; });
    if (it != to->end()) {
        if (auto o = links.find(it->id); o != links.end()) release(keyOf(l, areaId), o->second);
        if (it->exe != w->exe) {
            if (isUnknown(it->exe) || isUnknown(w->exe)) it->autoLink = !isUnknown(w->exe);
            it->exe = w->exe, it->kw.clear();
        }
    } else {
        it = std::find_if(to->begin(), to->end(), [&](const Slot& s) { return !linked(s.id) && s.exe == w->exe && containsNoCase(w->title, s.kw); });
        if (it == to->end()) it = to->insert(areaId == kMinTray ? to->end() : to->begin(), makeSlot(w->exe));  // 영역의 새 창은 맨 앞
    }
    link(l, areaId, it->id, k);
    okEmpty.erase(keyOf(l, areaId));
    return L"‘" + label(*w) + L"’ 창을 " + name + L"에 넣었습니다.";
}
void Engine::unlink(const Layout& l, int areaId, int slotId) { unlinkKey(keyOf(l, areaId), slotId); }
void Engine::unlinkKey(int key, int slotId) {
    auto i = links.find(slotId);
    if (i == links.end()) return;
    release(key, i->second);
    links.erase(i);
}
void Engine::remove(Layout& l, int areaId, int slotId) {
    unlink(l, areaId, slotId);
    if (auto s = l.slotsOf(areaId)) std::erase_if(*s, [slotId](const Slot& x) { return x.id == slotId; });
}
void Engine::clearArea(const Area& a) {
    for (auto& s : a.slots) unlinkKey(a.id, s.id);
}
void Engine::setSub(const wstring& lost, const wstring& use) {
    if (use.empty()) subs.erase(lost);
    else subs[lost] = use;
}

MatchResult Engine::match(const Layout& l) const {
    std::set<WinKey> used;
    std::vector<MatchItem> emp;
    std::map<int, const Slot*> slots;
    for (int id : l.places())
        for (auto& s : *l.slotsOf(id)) {
            if (auto w = linked(s.id)) used.insert(w->key);
            else if ((id == kMinTray || target(l, *l.area(id))) && (s.autoLink || isUnknown(s.exe))) emp.push_back({id, s.id, {}}), slots[s.id] = &s;
        }
    std::map<WinKey, int> cnt;
    for (auto& e : emp)
        for (auto& w : wins)
            if (w.here && !used.contains(w.key) && w.exe == slots[e.slot]->exe && containsNoCase(w.title, slots[e.slot]->kw) && !isReleased(keyOf(l, e.area), w.key))
                e.cand.push_back(w.key), ++cnt[w.key];
    MatchResult r;
    for (auto& e : emp) {
        if (e.cand.empty()) continue;
        bool sure = !isUnknown(slots[e.slot]->exe) && e.cand.size() == 1 && cnt[e.cand[0]] == 1;
        (sure ? r.sure : r.vague).push_back(e);
    }
    return r;
}
std::vector<Choice> Engine::choices(const Layout& l, const std::vector<MatchItem>& vague) const {
    std::vector<Choice> v;
    for (auto& e : vague) {
        auto in = l.slotsOf(e.area);
        if (!in) continue;
        auto s = std::find_if(in->begin(), in->end(), [&](const Slot& x) { return x.id == e.slot; });
        if (s == in->end()) continue;
        auto same = std::find_if(v.begin(), v.end(), [&](const Choice& c) { return c.many() && e.area == c.area && c.exe == s->exe && c.kw == s->kw; });
        if (same != v.end()) same->slots.push_back(e.slot);
        else v.push_back({e.area, s->exe, s->kw, {e.slot}, e.cand});
    }
    return v;
}
std::vector<MatchItem> Engine::choose(Layout& l, const std::vector<MatchItem>& vague, const std::map<int, std::vector<WinKey>>& pick) {
    std::vector<MatchItem> left;
    for (auto& c : choices(l, vague)) {
        std::vector<WinKey> got;
        if (auto p = pick.find(c.slots[0]); p != pick.end())
            for (WinKey k : p->second)
                if (win(k)) got.push_back(k);
        for (size_t i = 0; i < c.slots.size(); ++i)
            if (i < got.size()) link(l, c.area, c.slots[i], got[i]);
            else left.push_back({c.area, c.slots[i], c.cand});
        for (size_t i = c.slots.size(); c.many() && i < got.size(); ++i) {
            Slot s = *std::find_if(l.mins.begin(), l.mins.end(), [&](const Slot& x) { return x.id == c.slots[0]; });
            s.id = newId(), l.mins.push_back(s), link(l, c.area, s.id, got[i]);
        }
    }
    return left;
}
std::vector<int> Engine::askAreas(const Layout& l, const MatchResult& m) const {
    std::vector<int> need, all;
    auto vague = [&](int id) { return std::any_of(m.vague.begin(), m.vague.end(), [&](auto& e) { return e.area == id; }); };
    bool any = !m.sure.empty() || !winsOf(l.mins).empty();
    for (auto& a : l.areas) {
        any |= !winsOf(a).empty();
        if (!target(l, a) || okEmpty.contains(a.id)) continue;
        all.push_back(a.id);
        if (a.slots.empty() || vague(a.id)) need.push_back(a.id);
    }
    if (vague(kMinTray) && !okEmpty.contains(keyOf(l, kMinTray))) need.push_back(kMinTray);
    return need.empty() && !any ? all : need;
}

void Engine::trimHistory() {
    if ((int)history.size() > histMax) history.erase(history.begin(), history.end() - histMax);
}
void Engine::resetRun() { links.clear(), released.clear(), okEmpty.clear(), subs.clear(), history.clear(); }

Outcome Engine::apply(const Layout& l, const std::vector<MatchItem>& sure, const std::vector<MatchItem>& vague, bool gui) {
    Outcome o;
    for (auto& e : sure)
        if (!e.cand.empty()) link(l, e.area, e.slot, e.cand[0]);
    for (auto& id : missing(l)) {
        Note n{true, {}, monInfo(l, id).name + L" 모니터가 연결되어 있지 않습니다. 대신 쓸 모니터를 지정하면 배치할 수 있습니다."};
        for (auto& a : l.areas)
            if (a.mon == id && !target(l, a)) n.areas.push_back(a.letter);
        if (!n.areas.empty()) o.notes.push_back(n);
    }
    for (auto& e : vague) {
        const Area* a = l.area(e.area);
        auto in = l.slotsOf(e.area);
        if (!in) continue;
        wstring exe;
        for (auto& s : *in)
            if (s.id == e.slot) exe = s.exe;
        wstring p = (a ? L"" : L"최소화할 ") + programOf(*this, exe);
        o.notes.push_back({true, a ? std::vector<wchar_t>{a->letter} : std::vector<wchar_t>{}, gui ? p + L" 창을 선택하지 않았습니다." : isUnknown(exe) ? L"어떤 앱인지 확인할 수 없는 창이라 직접 선택해야 합니다." : L"맞는 " + p + L" 창이 여러 개라 직접 선택해야 합니다."});
    }
    std::vector<Before> before;
    std::vector<WinKey> placed;
    int bigs = 0;
    for (auto& s : l.mins) {  // 최소화하면 다른 창이 앞으로 나올 수 있어 배치보다 먼저 처리
        const Window* w = linked(s.id);
        if (!w) continue;
        auto skip = [&](const wchar_t* t) { o.notes.push_back({true, {}, L"‘" + label(*w) + L"’ 창은 " + t}); };
        if (!w->here) { skip(L"다른 데스크톱에 있어 그대로 두었습니다."); continue; }
        if (w->state == WinState::Full) { skip(L"전체 화면이라 최소화하지 않았습니다."); continue; }
        if (w->state != WinState::Min) {
            Before b;
            if (!os.snapshot(*w, b)) { skip(L"이미 닫혀 건너뛰었습니다."); continue; }
            b.label = label(*w);
            if (Fail f = os.minimize(*w); f != Fail::None) {
                skip(f == Fail::Gone ? L"이미 닫혀 건너뛰었습니다."
                     : f == Fail::Elevated ? L"관리자 권한으로 실행 중이라 최소화할 수 없습니다. duruduru를 관리자 권한으로 실행하면 최소화할 수 있습니다."
                     : f == Fail::Hung ? L"응답하지 않아 최소화하지 않았습니다."
                                       : L"최소화할 수 없어 그대로 두었습니다.");
                continue;
            }
            before.push_back(b);
        }
        ++o.minimized;
    }
    for (auto& a : l.areas) {
        auto r = target(l, a);
        if (!r) continue;
        for (auto& s : a.slots) {
            const Window* w = linked(s.id);
            if (!w) continue;
            wstring name = L"‘" + label(*w) + L"’ 창은 ";
            auto skip = [&](const wchar_t* t) { o.notes.push_back({true, {a.letter}, name + t}); };
            if (!w->here) { skip(L"다른 데스크톱에 있어 그대로 두었습니다."); continue; }
            if (w->state == WinState::Full) { skip(L"전체 화면이라 그대로 두었습니다."); continue; }
            Before b;
            if (!os.snapshot(*w, b)) { skip(L"이미 닫혀 건너뛰었습니다."); continue; }
            b.label = label(*w);
            PlaceResult p = os.place(*w, *r);
            if (p.fail != Fail::None) {
                skip(p.fail == Fail::Gone ? L"이미 닫혀 건너뛰었습니다."
                     : p.fail == Fail::Elevated ? L"관리자 권한으로 실행 중이라 옮길 수 없습니다. duruduru를 관리자 권한으로 실행하면 배치할 수 있습니다."
                     : p.fail == Fail::Hung ? L"응답하지 않아 그대로 두었습니다."
                                            : L"크기나 위치를 바꿀 수 없어 그대로 두었습니다.");
                continue;
            }
            const Monitor* m = monAt(*r);
            const bool big = p.actual.w > r->w || p.actual.h > r->h;
            if (big && m) {  // 더 줄어들지 않는 창이 옆 모니터로 넘어가지 않게 화면 안쪽으로 이동
                Rect in = p.actual;
                in.x = std::max(m->work.x, std::min(in.x, m->work.r() - in.w)), in.y = std::max(m->work.y, std::min(in.y, m->work.b() - in.h));
                if (!(in == p.actual))
                    if (auto q = os.place(*w, in); q.fail == Fail::None) p = q;
            }
            learn(*w, *r, p.actual, m ? m->dpi : 96);
            if (big) o.notes.push_back({false, {a.letter}, name + L"더 작아지지 않아 영역보다 큰 " + size(p.actual) + L" 크기로 배치했습니다.", a.id, w->key}), ++bigs;
            else if (p.actual.w != r->w || p.actual.h != r->h) o.notes.push_back({false, {a.letter}, name + L"크기 제한이 있어 " + size(p.actual) + L" 크기로 배치했습니다."});
            if (b.state != WinState::Normal || !(b.rect == p.actual)) before.push_back(b);
            placed.push_back(w->key);
        }
    }
    os.raise(placed);
    if (!before.empty()) history.push_back(before), trimHistory();
    const int moved = (int)placed.size();
    o.placed = moved + o.minimized;
    o.changed = !before.empty();
    for (auto& n : o.notes) o.skipped += n.skip;
    o.msg = !o.placed ? L"배치한 창이 없습니다." : o.changed ? !o.minimized ? L"창 " + std::to_wstring(moved) + L"개를 배치했습니다."
            : !moved ? L"창 " + std::to_wstring(o.minimized) + L"개를 최소화했습니다."
                     : L"창 " + std::to_wstring(moved) + L"개를 배치하고 " + std::to_wstring(o.minimized) + L"개를 최소화했습니다."
        : L"이미 이 배치대로 놓여 있습니다.";
    if (bigs) o.msg += L" " + std::to_wstring(bigs) + L"개는 영역보다 큽니다.";
    if (o.skipped) o.msg += L" " + std::to_wstring(o.skipped) + L"건은 건너뛰었습니다.";
    refresh();
    return o;
}

Outcome Engine::restore() {
    Outcome o;
    if (history.empty()) {
        o.msg = L"복원할 배치가 없습니다.";
        return o;
    }
    auto h = history.back();
    history.pop_back();
    for (auto& b : h) {
        const Window* w = win(b.key);
        if (!w) continue;
        wstring name = L"‘" + b.label + L"’ 창";
        auto skip = [&](const wstring& t) { o.notes.push_back({true, {}, t}); };
        if (!w->here) { skip(name + L"은 다른 데스크톱에 있어 지금 위치에 두었습니다."); continue; }
        if (!monAt(b.rect)) { skip(name + L"이 있던 모니터가 연결되어 있지 않아 지금 위치에 두었습니다."); continue; }
        Fail f = os.restore(b);
        if (f == Fail::Gone) continue;
        if (f != Fail::None) { skip(name + L"의 위치를 되돌리지 못했습니다."); continue; }
        ++o.placed;
    }
    o.changed = o.placed > 0;
    o.skipped = (int)o.notes.size();
    o.msg = L"창 " + std::to_wstring(o.placed) + L"개를 이전 위치로 되돌렸습니다.";
    if (o.skipped) o.msg += L" " + std::to_wstring(o.skipped) + L"건은 건너뛰었습니다.";
    refresh();
    return o;
}

// ---- 빠른 배치 ----
Quick Engine::quickOpen(const Layout& src, WinKey active) const {
    Quick q;
    q.layout = src;
    MatchResult m = match(src);
    for (int id : src.places())
        for (auto& s : *src.slotsOf(id))
            if (auto w = linked(s.id)) q.links[s.id] = w->key;
    for (auto& e : m.sure) q.links[e.slot] = e.cand[0];
    q.need = askAreas(src, m);
    const Window* f = win(active);
    auto h = hereWins();
    q.sel = f && f->here && !quickLink(q, active).second ? active : quickNext(q);
    if (!q.sel && !h.empty()) q.sel = h[0]->key;
    return q;
}
std::pair<Area*, Slot*> Engine::quickLink(Quick& q, WinKey k) const {
    for (auto& a : q.layout.areas)
        for (auto& s : a.slots) {
            auto i = q.links.find(s.id);
            if (i != q.links.end() && i->second == k) return {&a, &s};
        }
    for (auto& s : q.layout.mins)
        if (auto i = q.links.find(s.id); i != q.links.end() && i->second == k) return {nullptr, &s};
    return {nullptr, nullptr};
}
WinKey Engine::quickNext(Quick& q) const {
    for (auto w : hereWins())
        if (!quickLink(q, w->key).second) return w->key;
    return {};
}
int Engine::quickTake(Quick& q, WinKey k) const {
    auto [a, s] = quickLink(q, k);
    if (!s) return 0;
    const int id = s->id, from = a ? a->id : kMinTray;
    q.links.erase(id);
    if (q.added.erase(id)) std::erase_if(*q.layout.slotsOf(from), [id](const Slot& x) { return x.id == id; });
    return from;
}
void Engine::quickPut(Quick& q, int areaId, WinKey k) const {
    auto* to = q.layout.slotsOf(areaId);
    const Window* w = win(k);
    if (!to || !w || quickTake(q, k) == areaId) return;  // 같은 영역을 다시 지정하면 할당 취소
    Slot *best = nullptr, *any = nullptr;
    for (auto& s : *to)
        if (!q.links.contains(s.id) && s.exe == w->exe) {
            if (!any) any = &s;
            if (!best && containsNoCase(w->title, s.kw)) best = &s;
        }
    if (!best) best = any;
    if (!best) {
        best = &*to->insert(to->begin(), makeSlot(w->exe));
        q.added.insert(best->id);
    }
    q.links[best->id] = k;
    WinKey n = quickNext(q);
    q.sel = n ? n : k;
}
int Engine::quickCount(const Quick& q) const {
    int n = 0;
    for (auto& [_, k] : q.links)
        if (auto w = win(k)) n += w->here;
    return n;
}
void Engine::quickCommit(const Quick& q) {
    for (int id : q.layout.places()) {
        auto& in = *q.layout.slotsOf(id);
        const int key = keyOf(q.layout, id);
        bool any = false;
        auto inArea = [&](WinKey k) {
            return std::any_of(in.begin(), in.end(), [&](const Slot& s) { auto i = q.links.find(s.id); return i != q.links.end() && i->second == k; });
        };
        for (auto& s : in) {
            auto old = links.find(s.id);
            auto now = q.links.find(s.id);
            if (old != links.end() && (now == q.links.end() || now->second != old->second)) {
                WinKey k = old->second;
                links.erase(old);
                if (!inArea(k)) release(key, k);
            }
            if (now != q.links.end()) link(q.layout, id, s.id, now->second), any = true;
        }
        if (any) okEmpty.erase(key);
        else okEmpty.insert(key);
    }
}

}  // namespace dd

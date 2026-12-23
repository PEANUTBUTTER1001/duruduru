#include "book.h"

#include "json.h"

namespace dd {
using std::wstring;

std::array<Hotkey, kCmdCount> Settings::defaults() { return {{{7, 'A'}, {7, 'Z'}, {7, 'D'}, {7, 'W'}}}; }  // 7 = Ctrl+Alt+Shift

Layout* Book::preset(int id) {
    for (auto& p : presets)
        if (p.id == id) return &p;
    return nullptr;
}
bool Book::dirty() {
    auto p = current();
    return !p ? !draft.empty() : !p->same(draft) || p->name != draft.name;
}
Layout* Book::layoutOf(int id) {
    if (id == draft.id) return &draft;
    if (auto i = temp.find(id); i != temp.end()) return &i->second;
    return preset(id);
}
std::vector<Layout*> Book::quickLayouts() {
    std::vector<Layout*> v;
    if (!current() && !draft.empty()) v.push_back(&draft);
    for (auto& p : presets)
        if (auto l = layoutOf(p.id); !l->empty()) v.push_back(l);
    return v;
}
wstring Book::blankName() const {
    for (int n = 1;; ++n) {
        wstring s = L"새 레이아웃 " + std::to_wstring(n);
        if (std::none_of(presets.begin(), presets.end(), [&](auto& p) { return p.name == s; })) return s;
    }
}
void Book::openBlank() {
    draft = {};
    draft.id = newId();
    draft.name = blankName();
}
void Book::load(int id) {
    auto p = preset(id);
    if (!p) return;
    Layout l = *p;
    if (auto i = temp.find(id); i != temp.end()) l.copyFrom(i->second), temp.erase(i);
    draft = l;
}
void Book::rememberMonitors(Layout& l, const Engine& e) const {
    std::map<wstring, Monitor> m;
    for (auto& a : l.areas) m[a.mon] = e.monInfo(l, a.mon);
    l.mons = std::move(m);
}
void Book::save(const Engine& e) {
    rememberMonitors(draft, e);
    if (auto p = current()) *p = draft;
    else presets.push_back(draft);
}
void Book::revert() {
    if (auto p = current()) draft = *p;
}
void Book::saveAs(const wstring& name, Engine& e) {
    Layout l = draft;
    l.id = newId(), l.name = name, l.hotkey = {};
    for (auto& a : l.areas) a.id = newId(), a.hotkey = {};
    for (int id : l.places()) {
        for (auto& s : *l.slotsOf(id)) {
            int old = s.id;
            s.id = newId();
            if (auto i = e.links.find(old); i != e.links.end()) e.links[s.id] = WinKey(i->second);
        }
    }
    rememberMonitors(l, e);
    presets.push_back(l);
    draft = l;
}
void Book::removeCurrent() {
    int id = draft.id;
    temp.erase(id);
    std::erase_if(presets, [id](auto& p) { return p.id == id; });
    if (presets.empty()) openBlank();
    else load(presets[0].id);
}
void Book::rename(const wstring& name) {
    draft.name = name;
    if (auto p = current()) p->name = name;
}
void Book::setIcon(const wstring& emoji) {
    draft.icon = emoji;
    if (auto p = current()) p->icon = emoji;
}

// ---- 저장 형식 ----
static Json key(const Hotkey& k) {
    Json j = Json::obj();
    j.set("mods", (int)k.mods), j.set("vk", (int)k.vk);
    return j;
}
static Hotkey key(const Json& j) { return {(unsigned)j["mods"].num() & 15u, (unsigned)j["vk"].num() & 255u}; }
static Json rect(const Rect& r) {
    Json j = Json::arr();
    for (int v : {r.x, r.y, r.w, r.h}) j.a.push_back(v);
    return j;
}
static Json slots(const std::vector<Slot>& v) {  // 창 제목·경로·연결은 저장하지 않음
    Json ss = Json::arr();
    for (auto& x : v) {
        Json js = Json::obj();
        js.set("program", utf8(x.exe)), js.set("keyword", utf8(x.kw)), js.set("auto", x.autoLink);
        ss.a.push_back(js);
    }
    return ss;
}
static std::vector<Slot> slots(const Json& j) {
    std::vector<Slot> v;
    for (auto& js : j.a) {
        Slot x = makeSlot(wide(js["program"].s), wide(js["keyword"].s));
        x.autoLink = js["auto"].boolean(true) && !isUnknown(x.exe);
        if (!x.exe.empty()) v.push_back(x);
    }
    return v;
}
static bool rect(const Json& j, Rect& r) {
    if (j.a.size() != 4) return false;
    r = {j.a[0].num(), j.a[1].num(), j.a[2].num(), j.a[3].num()};
    return r.w > 0 && r.h > 0;
}

std::string serialize(const Settings& s, const Book& b) {
    static const char* names[] = {"apply", "restore", "open", "quick"};
    Json root = Json::obj(), set = Json::obj(), keys = Json::obj(), ls = Json::arr();
    for (int i = 0; i < kCmdCount; ++i) keys.set(names[i], key(s.keys[i]));
    set.set("hotkeys", keys);
    set.set("closeExits", s.closeExits), set.set("history", s.hist), set.set("trayTold", s.trayTold);
    set.set("listWidth", s.listW), set.set("areaWidth", s.areaW);
    if (!s.nicks.empty()) {
        Json ns = Json::arr();
        for (auto& [id, n] : s.nicks) {
            Json jn = Json::obj();
            jn.set("id", utf8(id)), jn.set("name", utf8(n));
            ns.a.push_back(jn);
        }
        set.set("monitorNames", ns);
    }
    int cur = -1;
    for (auto& l : b.presets) {
        if (l.id == b.draft.id) cur = (int)ls.a.size();
        Json jl = Json::obj(), ms = Json::arr(), as = Json::arr();
        jl.set("name", utf8(l.name)), jl.set("hotkey", key(l.hotkey));
        if (!l.icon.empty()) jl.set("icon", utf8(l.icon));
        for (auto& [id, m] : l.mons) {
            Json jm = Json::obj();
            jm.set("id", utf8(id)), jm.set("name", utf8(m.real.empty() ? m.name : m.real)), jm.set("full", rect(m.full)), jm.set("work", rect(m.work)), jm.set("dpi", (int)m.dpi);
            ms.a.push_back(jm);
        }
        for (auto& a : l.areas) {
            Json ja = Json::obj();
            ja.set("letter", std::string(1, (char)a.letter)), ja.set("monitor", utf8(a.mon)), ja.set("rect", rect(a.r)), ja.set("hotkey", key(a.hotkey));
            ja.set("windows", slots(a.slots));
            as.a.push_back(ja);
        }
        jl.set("monitors", ms), jl.set("areas", as);
        if (!l.mins.empty()) jl.set("minimized", slots(l.mins));
        ls.a.push_back(jl);
    }
    root.set("version", kFormatVersion), root.set("settings", set), root.set("current", cur), root.set("layouts", ls);
    return root.dump() + "\n";
}

// 이전 형식을 한 단계씩 현재 형식으로 바꾸는 곳. 현재는 첫 형식뿐
static bool migrate(Json&, int from) { return from == kFormatVersion; }

LoadResult deserialize(const std::string& text, Settings& s, Book& b) {
    Json j;
    if (!Json::parse(text, j) || j.type != Json::Obj) return LoadResult::Broken;
    int v = j["version"].num();
    if (v > kFormatVersion) return LoadResult::Newer;
    if (v < 1 || !migrate(j, v)) return LoadResult::Broken;
    Settings ns;
    const Json &set = j["settings"], &keys = set["hotkeys"];
    static const char* names[] = {"apply", "restore", "open", "quick"};
    for (int i = 0; i < kCmdCount; ++i)
        if (keys[names[i]].type == Json::Obj) ns.keys[i] = key(keys[names[i]]);
    ns.closeExits = set["closeExits"].boolean(), ns.hist = std::clamp(set["history"].num(10), 1, 50), ns.trayTold = set["trayTold"].boolean();
    ns.listW = std::clamp(set["listWidth"].num(ns.listW), 100, 2000), ns.areaW = std::clamp(set["areaWidth"].num(ns.areaW), 100, 2000);
    for (auto& jn : set["monitorNames"].a)
        if (const wstring id = wide(jn["id"].s), n = wide(jn["name"].s).substr(0, kNickMax); !id.empty() && !n.empty()) ns.nicks[id] = n;
    Book nb;
    for (auto& jl : j["layouts"].a) {
        Layout l;
        l.id = newId(), l.name = wide(jl["name"].s), l.hotkey = key(jl["hotkey"]), l.icon = oneEmoji(wide(jl["icon"].s));
        if (l.name.empty()) l.name = nb.blankName();
        for (auto& jm : jl["monitors"].a) {
            Monitor m;
            m.id = wide(jm["id"].s), m.name = wide(jm["name"].s), m.dpi = (unsigned)std::clamp(jm["dpi"].num(96), 48, 960);
            if (rect(jm["full"], m.full) && rect(jm["work"], m.work)) l.mons[m.id] = m;
        }
        for (auto& ja : jl["areas"].a) {
            Area a;
            a.id = newId(), a.mon = wide(ja["monitor"].s), a.hotkey = key(ja["hotkey"]);
            const std::string& c = ja["letter"].s;
            a.letter = c.size() == 1 && c[0] >= 'A' && c[0] <= 'Z' ? (wchar_t)c[0] : 0;
            if (!a.letter || std::any_of(l.areas.begin(), l.areas.end(), [&](auto& o) { return o.letter == a.letter; })) a.letter = freeLetter(l);
            if (!a.letter || !rect(ja["rect"], a.r)) continue;
            a.slots = slots(ja["windows"]);
            l.areas.push_back(a);
        }
        l.mins = slots(jl["minimized"]);
        nb.presets.push_back(l);
    }
    int cur = j["current"].num(-1);
    if (!nb.presets.empty()) nb.load(nb.presets[cur >= 0 && cur < (int)nb.presets.size() ? cur : 0].id);
    else nb.openBlank();
    s = ns, b = nb;
    return LoadResult::Ok;
}

std::string sessionText(const Book& b, const Engine& e, int sel) {
    Book one;
    b.rememberMonitors(one.draft = b.draft, e);
    one.presets = {one.draft};
    Json j = Json::obj(), ls = Json::arr();
    int cur = -1, at = -1;
    for (size_t i = 0; i < b.presets.size(); ++i) if (b.presets[i].id == b.draft.id) cur = (int)i;
    const auto ids = b.draft.places();  // 맨 끝은 최소화 칸
    for (size_t i = 0; i < ids.size(); ++i) {
        auto& in = *b.draft.slotsOf(ids[i]);
        if (ids[i] == sel) at = (int)i;
        for (size_t k = 0; k < in.size(); ++k)
            if (auto l = e.links.find(in[k].id); l != e.links.end()) {
                Json x = Json::obj();
                x.set("area", (int)i), x.set("slot", (int)k), x.set("window", std::to_string(l->second.hwnd)), x.set("process", std::to_string(l->second.pid));
                ls.a.push_back(x);
            }
    }
    j.set("layout", serialize({}, one)), j.set("count", (int)b.presets.size()), j.set("current", cur), j.set("selected", at), j.set("links", ls);
    return j.dump();
}
bool restoreSession(const std::string& text, Book& b, Engine& e, int& sel) {
    Json j;
    Settings s;
    Book one;
    if (!Json::parse(text, j) || deserialize(j["layout"].s, s, one) != LoadResult::Ok || one.presets.size() != 1) return false;
    Layout l = one.presets[0];
    const int n = (int)b.presets.size(), cur = j["current"].num(-1);
    if (j["count"].num(-1) == n && cur >= 0 && cur < n) {  // 저장한 레이아웃과 번호를 맞춰 변경 여부를 그대로 판단
        const Layout& p = b.presets[cur];
        l.id = p.id;
        for (size_t k = 0; k < std::min(l.mins.size(), p.mins.size()); ++k) l.mins[k].id = p.mins[k].id;
        for (auto& a : l.areas)
            for (auto& o : p.areas) {
                if (o.letter != a.letter) continue;
                a.id = o.id;
                for (size_t k = 0; k < std::min(a.slots.size(), o.slots.size()); ++k) a.slots[k].id = o.slots[k].id;
            }
    }
    b.draft = l;
    const auto ids = l.places();
    auto placeAt = [&](int i) { return i >= 0 && i < (int)ids.size() ? ids[i] : 0; };
    for (auto& x : j["links"].a) {
        auto in = l.slotsOf(placeAt(x["area"].num(-1)));
        const int k = x["slot"].num(-1);
        const WinKey w{std::strtoull(x["window"].s.c_str(), nullptr, 10), (uint32_t)std::strtoul(x["process"].s.c_str(), nullptr, 10)};
        if (in && k >= 0 && k < (int)in->size() && e.win(w)) e.links[(*in)[k].id] = w;
    }
    if (int id = placeAt(j["selected"].num(-1))) sel = id;
    return true;
}

}  // namespace dd

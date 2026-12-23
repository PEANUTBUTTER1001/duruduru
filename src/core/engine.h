// 창 연결, 자동 매칭, 적용, 복원 규칙. 실제 창 조작은 Platform에 위임
#pragma once
#include <functional>

#include "model.h"

namespace dd {

enum class WinState { Normal, Max, Min, Full };

struct WinKey {
    uint64_t hwnd = 0;
    uint32_t pid = 0;
    auto operator<=>(const WinKey&) const = default;
    explicit operator bool() const { return hwnd != 0; }
};

struct Window {
    WinKey key;
    std::wstring exe, program, title, path, exePath, appId;
    WinState state = WinState::Normal;
    Rect rect;   // 일반 상태의 보이는 테두리
    Rect shown;  // 지금 화면에 보이는 위치
    bool topmost = false;
    bool here = true;  // 현재 가상 데스크톱에 있음
    bool operator==(const Window&) const = default;
};

enum class Fail { None, Gone, Elevated, Hung, Other };

struct Before {
    WinKey key;
    std::wstring label;
    Rect rect;
    WinState state = WinState::Normal;
    std::array<int, 16> raw{};  // Platform 전용 원본 위치 정보
};

struct PlaceResult {
    Fail fail = Fail::None;
    Rect actual;
};

struct SizeLimit {  // 창이 허용하는 크기. 0은 제한이 없거나 알 수 없음
    int w = 0, h = 0, maxW = 0, maxH = 0;
    unsigned dpi = 96;
    bool failed = false, denied = false;  // 창이 답하지 않음, 관리자 권한이라 물을 수 없음
    bool operator==(const SizeLimit&) const = default;
};

struct Platform {
    virtual ~Platform() = default;
    virtual void scan(std::vector<Window>& wins, std::vector<Monitor>& mons) = 0;  // wins는 앞에 있는 창부터
    virtual bool snapshot(const Window& w, Before& out) = 0;
    virtual PlaceResult place(const Window& w, const Rect& visible) = 0;
    virtual Fail minimize(const Window& w) = 0;
    virtual SizeLimit limits(const Window& w) = 0;
    virtual void raise(const std::vector<WinKey>& frontFirst) = 0;
    virtual Fail restore(const Before& b) = 0;
};

struct Note {
    bool skip = false;
    std::vector<wchar_t> areas;
    std::wstring text;
    int area = 0;  // 창이 영역보다 크게 배치된 경우의 영역과 창
    WinKey big;
};

struct Outcome {
    int placed = 0, skipped = 0, minimized = 0;  // placed는 최소화한 창 포함
    bool changed = false;
    std::wstring msg;
    std::vector<Note> notes;
};

struct MatchItem {
    int area = 0, slot = 0;
    std::vector<WinKey> cand;
};
struct MatchResult {
    std::vector<MatchItem> sure, vague;
};
struct Choice {  // 사용자가 창을 고를 목록 하나. 최소화 칸에서 조건이 같은 자리는 하나로 묶고 여러 창을 받음
    int area = 0;
    std::wstring exe, kw;
    std::vector<int> slots;
    std::vector<WinKey> cand;
    bool many() const { return area == kMinTray; }
};

struct Quick {
    Layout layout;
    bool empty = false;  // 만든 레이아웃이 없음
    std::map<int, WinKey> links;
    std::set<int> added;
    std::vector<int> need;
    WinKey sel;
};

class Engine {
public:
    explicit Engine(Platform& p) : os(p) {}

    Platform& os;
    std::vector<Window> wins;
    std::vector<Monitor> mons;
    std::map<int, WinKey> links;                  // 자리 → 창
    std::map<int, std::vector<WinKey>> released;  // 영역에서 사용자가 분리한 창
    std::set<int> okEmpty;                        // 일부러 비운 영역
    std::map<std::wstring, std::wstring> subs;    // 분리된 모니터 → 대체 모니터
    std::vector<std::vector<Before>> history;
    int histMax = 10;
    std::map<std::wstring, std::wstring> nicks;   // 모니터 → 사용자가 지정한 이름

    void refresh();
    const Window* win(WinKey k) const;
    const Monitor* mon(const std::wstring& id) const;
    bool on(const std::wstring& id) const { return mon(id) != nullptr; }
    const Monitor* primary() const;
    const Monitor* monAt(const Rect& r) const;
    std::wstring label(const Window& w) const;
    std::wstring folder(const Window& w, int n) const;  // 탐색기 창의 이름으로 쓰는 경로 끝부분. 같은 이름이 있으면 번호 추가
    std::wstring where(const Window& w) const;
    std::vector<const Window*> hereWins() const;

    const Window* linked(int slotId) const;
    std::pair<const Area*, const Slot*> linkOf(const Layout& l, WinKey k) const;  // 최소화 칸의 창은 영역 없이 자리만 반환
    std::vector<const Window*> winsOf(const std::vector<Slot>& slots) const;
    std::vector<const Window*> winsOf(const Area& a) const { return winsOf(a.slots); }
    std::vector<std::wstring> missing(const Layout& l) const;
    std::optional<Rect> target(const Layout& l, const Area& a) const;
    // 창의 최소 크기
    Rect needed(const Layout& l, const Area& a, const std::vector<const Window*>& in) const;  // 창이 모두 들어가는 영역 크기
    Rect filled(const Layout& l, const Area& a, const Window& w) const;  // 창이 영역 안에서 실제로 차지하는 크기
    Rect least(const Layout& l, const Area& a) const;  // 줄일 수 있는 가장 작은 영역 크기
    bool tooSmall(const Layout& l, const Area& a, const std::vector<const Window*>& in) const;
    Rect sizeOn(const Window& w, const Monitor& m) const;  // 창의 지금 크기를 그 모니터의 배율로 환산. 위치는 0
    bool denied(const Window& w) const { return known(w).told.denied; }
    bool updateLimits();  // 크기 제한이 바뀐 창이 있으면 true
    bool canGrow(const Layout& l, const Area& a) const;
    struct Grown { std::vector<wchar_t> cut, over; };  // 함께 줄인 영역, 겹치게 된 영역
    Grown grow(Layout& l, int areaId) const;
    void nameMon(Monitor& m) const;  // 닉네임을 반영해 표시할 이름 결정
    std::wstring nickError(const Layout& l, const std::wstring& id, const std::wstring& nick) const;  // 쓸 수 있으면 빈 문자열
    void setNick(const Layout& l, const std::wstring& id, const std::wstring& nick);  // 비우면 장치 이름으로 복귀
    Monitor monInfo(const Layout& l, const std::wstring& id) const;  // 연결되지 않았으면 마지막 정보

    std::wstring assign(Layout& l, int areaId, WinKey k, int slotId = 0);
    void unlink(const Layout& l, int areaId, int slotId);
    void remove(Layout& l, int areaId, int slotId);  // 자리까지 제거
    void clearArea(const Area& a);
    void setSub(const std::wstring& lost, const std::wstring& use);

    MatchResult match(const Layout& l) const;
    std::vector<Choice> choices(const Layout& l, const std::vector<MatchItem>& vague) const;
    // 고른 창을 연결하고 비워 둔 자리를 돌려줌. pick의 키는 목록의 첫 자리. 최소화 칸은 자리보다 많이 고르면 자리를 추가
    std::vector<MatchItem> choose(Layout& l, const std::vector<MatchItem>& vague, const std::map<int, std::vector<WinKey>>& pick);
    std::vector<int> askAreas(const Layout& l, const MatchResult& m) const;
    Outcome apply(const Layout& l, const std::vector<MatchItem>& sure, const std::vector<MatchItem>& vague, bool gui);
    Outcome restore();
    void link(const Layout& l, int areaId, int slotId, WinKey k);
    void trimHistory();
    void resetRun();

    // 빠른 배치
    Quick quickOpen(const Layout& src, WinKey active) const;
    std::pair<Area*, Slot*> quickLink(Quick& q, WinKey k) const;
    WinKey quickNext(Quick& q) const;
    int quickTake(Quick& q, WinKey k) const;  // 들어 있던 영역. 없으면 0
    void quickPut(Quick& q, int areaId, WinKey k) const;
    int quickCount(const Quick& q) const;
    void quickCommit(const Quick& q);  // 연결만 확정, 배치는 apply

private:
    struct Known {
        SizeLimit told, now;  // 창이 알려 준 크기, 배치 결과까지 반영한 크기
        int fails = 0;
    };
    mutable std::map<WinKey, Known> limits_;
    Known& known(const Window& w) const;
    SizeLimit limit(const Window& w, unsigned dpi) const;
    Rect grown(const Layout& l, const Area& a) const;
    void learn(const Window& w, const Rect& want, const Rect& got, unsigned dpi);
    // released와 okEmpty의 키. 최소화 칸은 레이아웃마다 따로 기록
    static int keyOf(const Layout& l, int areaId) { return areaId == kMinTray ? -l.id : areaId; }
    void unlinkKey(int key, int slotId);
    void release(int areaId, WinKey k) { released[areaId].push_back(k); }
    bool isReleased(int areaId, WinKey k) const;
};

}  // namespace dd

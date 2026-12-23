// 화면과 Windows API에 의존하지 않는 자료 구조와 계산 규칙
#pragma once
#include <algorithm>
#include <array>
#include <compare>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace dd {

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    int r() const { return x + w; }
    int b() const { return y + h; }
    bool operator==(const Rect&) const = default;
    bool has(double px, double py) const { return px >= x && px < r() && py >= y && py < b(); }
};

constexpr int kMinW = 160, kMinH = 120;
constexpr int kMaxAreas = 26;
constexpr int kMinTray = -1;  // 영역 번호 자리에 쓰는 '최소화 칸'의 번호. 실제 영역은 1부터
// 공용 창 틀 안의 실제 앱을 확인하지 못한 스토어 앱
inline const std::wstring kUnknownApp = L"ApplicationFrameHost.exe";

struct Hotkey {
    unsigned mods = 0, vk = 0;  // mods는 RegisterHotKey의 MOD_* 값
    explicit operator bool() const { return vk != 0; }
    bool operator==(const Hotkey&) const = default;
};

struct Monitor {
    std::wstring id, name;
    Rect full, work;  // 가상 화면 좌표, 실제 픽셀
    unsigned dpi = 96;
    bool primary = false;
    std::wstring real;  // 장치 이름. name은 닉네임이 있으면 닉네임
    bool operator==(const Monitor&) const = default;
};

struct Slot {
    int id = 0;
    std::wstring exe, kw;
    bool autoLink = true;
    bool operator==(const Slot&) const = default;
};

struct Area {
    int id = 0;
    wchar_t letter = L'A';
    std::wstring mon;
    Rect r;  // 모니터 작업 영역의 왼쪽 위 기준
    std::vector<Slot> slots;
    Hotkey hotkey;
    bool operator==(const Area&) const = default;
};

struct Layout {
    int id = 0;
    std::wstring name;
    std::wstring icon;                      // 사용자가 고른 이모지. 비어 있으면 배치 그림
    Hotkey hotkey;
    std::vector<Area> areas;                // 앞쪽이 화면에서 앞
    std::vector<Slot> mins;                 // 적용할 때 최소화할 창
    std::map<std::wstring, Monitor> mons;   // 마지막으로 확인한 모니터 정보
    Area* area(int areaId);
    const Area* area(int areaId) const { return const_cast<Layout*>(this)->area(areaId); }
    std::vector<Slot>* slotsOf(int areaId);  // 영역이나 최소화 칸의 자리. 없으면 nullptr
    const std::vector<Slot>* slotsOf(int areaId) const { return const_cast<Layout*>(this)->slotsOf(areaId); }
    std::vector<int> places() const;         // 모든 영역과 최소화 칸의 번호
    bool empty() const { return areas.empty() && mins.empty(); }
    bool same(const Layout& o) const { return areas == o.areas && mins == o.mins; }
    void copyFrom(const Layout& o) { areas = o.areas, mins = o.mins; }
};

int newId();
bool isUnknown(const std::wstring& exe);
Slot makeSlot(const std::wstring& exe, const std::wstring& kw = L"");
wchar_t freeLetter(const Layout& l);  // 없으면 0
std::wstring objParticle(wchar_t letter);  // 영역 글자 뒤의 '을/를'
std::wstring pathTail(const std::wstring& path, int n);  // 경로의 마지막 폴더 n개. 앞을 줄였으면 ...으로 시작
std::wstring oneEmoji(const std::wstring& text);  // 앞뒤 공백을 뺀 이모지 하나. 이모지 하나가 아니면 빈 문자열
bool containsNoCase(const std::wstring& text, const std::wstring& part);

// 영역 계산
void fitArea(Rect& r, const Rect& work);
struct Ratio { const wchar_t* label; double f; };
extern const std::array<Ratio, 6> kRatios;
int ratioPx(const Rect& work, bool width, double f);
void setRatio(Rect& r, const Rect& work, bool width, double f);

// 기본 배치
struct Template {
    const wchar_t* name;
    std::vector<std::array<double, 4>> cells;  // x, y, w, h 비율
};
const std::vector<Template>& templatesFor(const Monitor& m);
void applyTemplate(Layout& l, const Monitor& m, const Template& t);

}  // namespace dd

// 앱 전체의 상태와 명령. 편집 창, 빠른 배치, 트레이, 단축키가 같은 명령을 사용
#pragma once
#include <memory>

#include "../core/book.h"
#include "../win/platform.h"
#include "surface.h"

namespace dd {

struct Snap {  // 편집 되돌리기용 상태
    int layout = 0, sel = 0;
    std::vector<Area> areas;
    std::vector<Slot> mins;
    std::map<int, WinKey> links;
};
struct Snack {
    std::wstring text;
    bool notes = false, undo = false;
    std::optional<Snap> back;
};
struct Dialog {
    enum Type { None, Settings, Confirm, Name, AddNum, Pick, Match, Notes, Help, Icon } type = None;
    std::wstring title, body, value, err, hint;
    struct B { std::wstring text; Btn kind; Fn run; };
    std::vector<B> btns;
    std::function<void(const std::wstring&)> ok;
    std::function<std::wstring(const std::wstring&)> check;  // 이름 입력 검사. 있으면 빈 이름도 허용
    int max = 40;
    int tab = 0, license = 0;  // license: 전문을 표시 중인 오픈소스 번호
    // 수치로 추가
    std::wstring mon;
    std::array<std::wstring, 4> num;
    // 창 선택
    int area = 0, slot = 0;
    bool replace = false;
    WinKey win;
    MatchResult match;
    std::map<int, std::vector<WinKey>> pick;  // 고르기 목록의 첫 자리 → 고른 창
};
enum class Boot { Off, On, Blocked };  // Blocked: 등록했지만 Windows 설정에서 꺼 둠
struct KeyDef {
    std::wstring id, label;
    Hotkey key;
    Fn run;
    bool failed = false;
};

struct NavTab { const char* glyph; const wchar_t* text; };  // 설정과 도움말의 왼쪽 목록

class Editor;
class QuickWnd;

class App {
public:
    WinPlatform os;
    Engine engine{os};
    Book book;
    Settings set;

    // 편집 화면 상태
    std::wstring view = L"all", query, fieldMsg;
    int sel = 0, cond = 0;
    bool freeOnly = false, draw = false, learned = false;
    std::optional<Snack> snack;
    std::vector<Note> notes;
    std::wstring notesMsg;
    Dialog dlg;
    std::wstring capId, capErr;  // 단축키 입력 중인 항목

    bool start(bool toTray, bool takeover);  // takeover: 실행 중인 duruduru가 끝나기를 기다렸다가 이어받음
    bool canElevate() const;
    void elevate();  // 관리자 권한으로 다시 실행
    void showEditor();
    void hideEditor();
    void closeEditor();
    void quit();
    bool canEndSession(LPARAM why);  // Windows 종료·로그오프를 허용하면 true. 저장하지 않은 변경이 있으면 먼저 확인
    void refresh();
    void redraw();
    LRESULT control(HWND h, UINT m, WPARAM w, LPARAM l);

    Layout& draft() { return book.draft; }
    Area* area(int id) { return book.draft.area(id); }
    std::vector<std::wstring> viewable();
    std::wstring renameMon(const std::wstring& id, const std::wstring& nick);  // 바꾸지 못하면 이유
    void askMonName(const std::wstring& id);
    void askIcon();
    void setIcon(const std::wstring& emoji);  // 비우면 배치 그림
    Rect workOf(const std::wstring& mon) { return engine.monInfo(book.draft, mon).work; }
    std::wstring programName(const std::wstring& exe) const;
    const Window* sample(const std::wstring& exe) const;
    std::wstring guide();

    // 명령
    void say(const std::wstring& t, bool result = false, std::optional<Snap> back = {});
    void applyGui();
    void applyHot(int layout);
    void applyPreset(int layout);
    void finishApply(const Layout& l, const std::vector<MatchItem>& sure, const std::vector<MatchItem>& vague, bool gui);
    void restore(bool gui);
    void save();
    void guard(Fn next);
    void loadPreset(int id);
    bool asking() const;  // 답이 필요한 대화 상자가 열려 있음
    bool answerFirst();   // 답이 필요한 대화 상자를 먼저 표시하면 true. 안내용 대화 상자는 닫음
    void newLayout();
    void assign(int area, WinKey w, int slot = 0);
    void assignActive(int area);
    int addArea(const std::wstring& mon, Rect r);  // 만들지 못하면 0
    void addWindow(const std::wstring& mon, Rect r, WinKey w);  // 창을 넣은 새 영역
    void deleteArea(int id);
    void removeSlot(int area, int slot);  // 영역이나 최소화 칸에서 빼기. 자리까지 제거
    std::wstring placeName(int area);  // '영역 A' 또는 '최소화 칸'
    void resetWindows();  // 보고 있는 모니터의 영역에서 넣은 프로그램을 모두 비움. 전체 보기에서는 최소화 칸도 비움
    bool hasWindows();
    void useTemplate(const std::wstring& mon, int i);
    void undoEdit(const Snap& s);
    void fitToWindows(const std::vector<int>& areas);
    void setRatioOf(int area, bool width, double f);
    void showNotes();
    void openHelp(int tab = 0);
    void openSettings(int tab = 0);
    void toggleQuick();
    void openQuick(int layout = 0);

    std::vector<KeyDef> keys();
    void setKey(const std::wstring& id, Hotkey k);
    bool keyFailed(const std::wstring& id) const { return failed_.contains(id); }
    void startCapture(const std::wstring& id);
    void stopCapture();
    void captured(Hotkey k);
    void updateKeys(bool warn);
    void toast(const std::wstring& head, const std::wstring& body, const std::wstring& btn = L"", Fn run = nullptr);
    bool persist();
    Boot autoStart() const;
    void setAutoStart(bool on);
    std::vector<MenuItem> layoutMenu(bool tray);

    HWND ctl = nullptr;
    std::unique_ptr<Editor> editor;
    std::unique_ptr<QuickWnd> quick;

private:
    void loadFile();
    void tray(DWORD op);
    void trayMenu(POINT p);
    void clearView();
    std::wstring dir_;
    bool readOnly_ = false, exiting_ = false, elevating_ = false, firstRun_ = false;
    std::set<WinKey> toldBig_;  // 영역보다 크다고 이미 알린 창
    std::set<std::wstring> failed_;
    std::map<int, std::wstring> keyIds_;  // 등록 번호 → 항목
    std::vector<std::pair<std::wstring, Hotkey>> keySig_;
    HHOOK hook_ = nullptr;
    UINT taskbarMsg_ = 0;
};
extern App* g_app;
std::wstring keyText(Hotkey k);
std::vector<std::wstring> keyParts(Hotkey k);

// ---- 여러 화면에서 함께 쓰는 그림 ----
struct MapView {  // 모니터 좌표를 화면 좌표로 변환
    std::vector<std::wstring> ids;
    std::map<std::wstring, Monitor> mons;  // 그림에 표시할 위치. 연결되지 않은 모니터는 겹치지 않게 옮겨 놓음
    Rect load(const Layout& l);            // ids의 모니터를 불러오고 전체 범위를 반환
    Rect work(const std::wstring& id) const;
    float s = 1, ox = 0, oy = 0;
    R at(const Rect& r) const { return {(r.x - ox) * s, (r.y - oy) * s, r.w * s, r.h * s}; }
    Pt from(Pt p) const { return {p.x / s + ox, p.y / s + oy}; }
};
void drawLocator(Surface& u, const Window& w, R r, bool onDark = false);
void drawLayout(Surface& u, const Layout& l, R r, bool icon = true);  // icon: 지정한 이모지가 있으면 그림 대신 표시
void drawMonitor(Surface& u, const MapView& v, const Monitor& m, bool on, bool showSize);
struct TileOpt { Rect min; bool size = false, gone = false, need = false, drop = false, hover = false; std::wstring empty; };
void drawTile(Surface& u, const Area& a, const std::vector<const Window*>& ws, R r, const TileOpt& o);
void drawWinIcon(Surface& u, const Window& w, R r);
void drawKeys(Surface& u, Hotkey k, R r, bool left);
void drawMinTag(Surface& u, R r);  // 영역 글자 자리에 쓰는 최소화 표시
constexpr wchar_t kMinTag = L'-';

class Editor : public Surface {
public:
    bool open();
    void show();
    void frontAfterApply();

protected:
    void build() override;
    bool onKey(UINT vk) override;
    LRESULT onMessage(UINT m, WPARAM w, LPARAM l) override;

private:
    void topBar(R r);
    void divider(const wchar_t* id, float x, bool left, float listW, float areaW);
    void windowList(R r);
    void plan(R r);
    void canvas(R r);
    void minTray(R r);
    void areaPanel(R r);
    void detail(R r, float& y, Area& a);
    void minDetail(R r, float& y);
    void slotCards(int area, const std::wstring& title, float x, float& y, float w);
    void snackBar(R body, bool tpls);
    int areaAt(Pt p) const;  // 그림에서 이 위치의 영역. 없으면 0
    void areaMenu(int id, R at);
    float sizeBar(const Area& a, R r, bool draw);  // 창이 영역보다 큰 경우의 안내. 높이 반환
    void dialog(R all);
    void settings(R d);
    void help(R d);
    void iconPicker(float x, float y, float w);
    void sideTabs(R d, const std::vector<NavTab>& tabs, bool lastBelow = false);  // lastBelow: 마지막 항목을 맨 아래에 배치
    float about(float x, float y, float w);
    float keyRow(const KeyDef& k, float x, float y, float w);
    float keyBox(const std::wstring& id, Hotkey k, R r, bool left = false);
    float pickRow(const std::wstring& id, const Window& w, R r, bool on, bool off, Fn pick, wchar_t tagLetter, bool many = false);
    void downOnCanvas(Pt p);
    void moveArea(int id, Rect o, std::wstring mon, Pt from, Pt p, bool free);
    void sizeArea(int id, int dir, Rect o, Pt from, Pt p, bool free);
    float snap(float v, const std::vector<int>& c, float th, bool x, const std::wstring& mon);
    void dragWindow(WinKey w, Pt p);
    void snapMove(Rect& r, const std::wstring& mon, int id, bool free);
    std::optional<std::pair<std::wstring, Rect>> dropSpot(WinKey k, Pt p, bool free);  // 빈 곳에 놓을 때 만들 영역
    void dropWindow(WinKey w, int area, Pt p);
    void slotMenu(int area, int slot, R at);

    MapView cv_;
    R canvas_, caption_;
    std::vector<float> gx_, gy_;  // 맞춤 안내선(모니터 좌표)
    std::optional<std::pair<std::wstring, Rect>> drawing_;
    std::wstring ghost_, sizing_;  // sizing_: 끌고 있는 칸 경계
    std::vector<std::pair<int, R>> drops_;
    int drop_ = 0, lift_ = 0;  // lift_: 끌어 옮기는 동안 맨 앞에 그리는 영역
    bool freeze_ = false, limit_ = false;  // limit_: 창의 최소 크기까지 줄인 상태
};

class QuickWnd : public Surface {
public:
    void open(int layout, WinKey active, HWND prev);
    void close(bool restoreFocus);

protected:
    void build() override;
    bool onKey(UINT vk) override;
    LRESULT onMessage(UINT m, WPARAM w, LPARAM l) override;

private:
    void commit();
    Quick q_;
    HWND prev_ = nullptr;
    std::vector<std::pair<int, R>> drops_;
    int drop_ = 0;
    std::wstring ghost_;
    bool follow_ = false;
};

}  // namespace dd

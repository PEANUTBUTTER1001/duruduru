// 레이아웃 모음, 설정, 저장 형식
#pragma once
#include "engine.h"

namespace dd {

enum Cmd { kApply, kRestore, kOpen, kQuick, kCmdCount };

struct Settings {
    std::array<Hotkey, kCmdCount> keys = defaults();
    bool closeExits = false;  // 닫기 버튼으로 종료
    int hist = 10;
    bool trayTold = false;    // 트레이 상주 안내를 이미 표시함
    int listW = 276, areaW = 316;  // 편집 화면의 '열린 창'과 '영역' 칸 너비
    std::map<std::wstring, std::wstring> nicks;  // 모니터 닉네임
    static std::array<Hotkey, kCmdCount> defaults();
};

class Book {
public:
    std::vector<Layout> presets;
    Layout draft;                  // 편집 중인 레이아웃
    std::map<int, Layout> temp;    // 빠른 배치에서 바꾼 내용. 실행 중에만 유지

    Book() { openBlank(); }
    Layout* preset(int id);
    Layout* current() { return preset(draft.id); }
    bool dirty();
    Layout* layoutOf(int id);
    std::vector<Layout*> quickLayouts();
    std::wstring blankName() const;
    void openBlank();
    void load(int id);
    void save(const Engine& e);
    void revert();
    void saveAs(const std::wstring& name, Engine& e);
    void removeCurrent();
    void rename(const std::wstring& name);
    void setIcon(const std::wstring& emoji);  // 비우면 배치 그림
    void rememberMonitors(Layout& l, const Engine& e) const;
};

constexpr int kFormatVersion = 1, kNickMax = 30;
enum class LoadResult { Ok, Broken, Newer };
std::string serialize(const Settings& s, const Book& b);
LoadResult deserialize(const std::string& text, Settings& s, Book& b);
// 다시 실행할 때 편집 중인 레이아웃과 넣은 창을 이어 주는 임시 정보. b는 저장 파일을 읽은 상태
std::string sessionText(const Book& b, const Engine& e, int sel);
bool restoreSession(const std::string& text, Book& b, Engine& e, int& sel);

}  // namespace dd

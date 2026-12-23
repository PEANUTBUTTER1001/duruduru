// 화면 하나(창)의 그리기, 클릭 영역, 키보드 이동, 글자 입력, 스크롤을 처리하는 공통 바탕
#pragma once
#include <functional>
#include <vector>

#include "gfx.h"

namespace dd {

using Fn = std::function<void()>;
class Surface;

struct MenuItem {
    std::wstring text;
    const char* glyph = nullptr;
    Fn run;
    bool check = false, danger = false, off = false, sep = false, head = false;
    std::function<void(Surface&, R)> thumb;
};
inline MenuItem menuLine() { MenuItem m; m.sep = true; return m; }
inline MenuItem menuHead(std::wstring t) { MenuItem m; m.text = std::move(t), m.head = true; return m; }

struct Field {
    std::wstring label, suffix, hint;
    bool number = false, off = false;
    std::function<void(const std::wstring&)> commit, change;
    Fn enter;
    const char* glyph = nullptr;
    int max = 80;
};
enum class Btn { Normal, Primary, Danger, Flat, Mini, Link, OnBrand, OnBrandActive };

class Surface {
public:
    virtual ~Surface();
    bool create(const wchar_t* cls, const wchar_t* title, DWORD style, DWORD ex, HWND owner, bool shadow);
    HWND hwnd() const { return h_; }
    bool visible() const { return h_ && IsWindowVisible(h_); }
    void redraw() { if (h_) InvalidateRect(h_, nullptr, FALSE); }
    void freeGraphics();
    float scale() const { return dpi_ / 96.f; }
    R client() const;

    // ---- 그리기 ----
    void fill(R r, Color c, float rad = 0);
    void frame(R r, Color c, float w = 1, float rad = 0, bool dash = false);
    void line(Pt a, Pt b, Color c, float w = 1);
    void dot(Pt c, float rad, Color f);
    void text(const std::wstring& s, R r, Font f, Color c, int flags = 0);
    D2D1_SIZE_F measure(const std::wstring& s, Font f, float maxW = 10000);
    float width(const std::wstring& s, Font f) { return std::ceil(measure(s, f).width) + 1; }
    void glyph(const char* name, float x, float y, float size, Color c);
    void logo(float x, float y, float size);
    void emoji(const std::wstring& s, R r, float size);  // 가운데에 색이 있는 그림으로 표시
    void appIcon(const std::wstring& path, const std::wstring& appId, R r);
    void pushClip(R r);
    void popClip();

    // ---- 부품 ----
    bool hot(R r) const;
    struct HitOpt {
        std::wstring tip;
        LPCWSTR cursor = nullptr;
        bool focus = true;
        std::function<void(Pt)> down;  // 누르는 즉시 실행. 끌기에 사용
        std::function<bool(UINT)> key;
        float ring = 6;
        bool noRing = false;
    };
    void hit(const std::wstring& id, R r, Fn click, HitOpt o = {});
    void button(const std::wstring& id, R r, const std::wstring& label, Btn kind, Fn click, bool on = true, const char* g = nullptr, const std::wstring& tip = L"");
    void iconBtn(const std::wstring& id, R r, const char* g, const std::wstring& tip, Fn click, bool on = true, Color c = {0, 0});
    void seg(const std::wstring& id, R r, const std::vector<std::wstring>& names, int sel, std::function<void(int)> pick, bool brand = false, Font f = {12.5f, 400});
    void field(const std::wstring& id, R r, const std::wstring& value, const Field& f);
    void combo(const std::wstring& id, R r, const std::wstring& value, std::function<std::vector<MenuItem>()> items, bool warn = false);
    void toggle(const std::wstring& id, R r, bool on, std::function<void(bool)> set);
    void radio(R r, bool on);
    void tag(wchar_t letter, R r, float size = 12);
    float kbd(const std::wstring& t, float x, float y);  // 그린 너비를 돌려줌
    float scroll(const std::wstring& id, R r);           // 시작. 스크롤된 만큼을 돌려줌
    void endScroll(float contentH);
    void ensure(const std::wstring& id, float y, float h);  // 스크롤 안의 위치가 보이도록 맞춤

    void focus(const std::wstring& id) { focus_ = id, redraw(); }
    const std::wstring& focused() const { return focus_; }
    void showFocus(bool v) { ringOn_ = v; }
    void closeEdit(bool commit);
    void startDrag(std::function<void(Pt, bool alt)> move, std::function<void(Pt, bool cancel)> end);
    bool dragging() const { return (bool)dragMove_; }
    Pt mouse() const { return mouse_; }
    std::wstring idAt(Pt p) const { auto h = at(p); return h ? h->id : L""; }
    void menu(R anchor, std::vector<MenuItem> items, float minW = 0);
    POINT toScreen(Pt p) const;

    bool modal = false;  // 대화 상자가 떠 있는 동안 뒤쪽 화면의 입력 차단

protected:
    virtual void build() = 0;
    virtual bool onKey(UINT) { return false; }
    virtual LRESULT onMessage(UINT m, WPARAM w, LPARAM l);
    LRESULT base(UINT m, WPARAM w, LPARAM l);
    void paint();
    HWND h_ = nullptr;
    float dpi_ = 96;

private:
    struct Hit { std::wstring id, scroll; R r, full; Fn click; HitOpt o; bool edit = false; };
    struct Scroll { float pos = 0, max = 0; R r; };
    struct Edit { HWND h = nullptr; std::wstring id; Field f; bool seen = false; HFONT font = nullptr; } edit_;
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK editProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    ID2D1SolidColorBrush* brush(Color c);
    const Hit* at(Pt p) const;
    void openEdit(const std::wstring& id, R r, const std::wstring& value, const Field& f);
    void tab(bool back);
    void setTip(const std::wstring& t, R r);
    void wheel(float d);
    std::wstring editText() const;

    Com<ID2D1DCRenderTarget> rt_;
    Com<ID2D1SolidColorBrush> brush_;
    Com<ID2D1StrokeStyle> round_, dash_;
    std::map<IWICBitmapSource*, Com<ID2D1Bitmap>> bmps_;
    std::vector<Hit> hits_;
    std::vector<R> clips_;
    std::map<std::wstring, Scroll> scrolls_;
    std::wstring focus_, down_, scroll_, tip_, wantEdit_;
    std::function<void(Pt, bool)> dragMove_, dragEnd_;
    Pt mouse_{-1, -1};
    bool ringOn_ = false, tracking_ = false, inPaint_ = false;
    HWND tipWnd_ = nullptr;
    HBRUSH editBrush_ = nullptr;
#ifdef DD_TEST_HOOKS
    std::vector<std::wstring> texts_;
    void dump();
#endif
};

// 메뉴와 선택 상자의 목록
class MenuWnd : public Surface {
public:
    static void open(HWND owner, RECT anchor, std::vector<MenuItem> items, float minW);
    static void close();
    static bool isOpen();

protected:
    void build() override;
    bool onKey(UINT vk) override;
    LRESULT onMessage(UINT m, WPARAM w, LPARAM l) override;

private:
    void pick(size_t i);
    std::vector<MenuItem> items_;
    int cur_ = -1;
    HWND owner_ = nullptr;
};

}  // namespace dd

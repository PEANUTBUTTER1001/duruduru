// 도움말. 처음 실행할 때 한 번 열리고, 이후에는 위쪽 버튼·F1·트레이 메뉴로 다시 열 수 있음
#include <algorithm>
#include <cmath>

#include "app.h"

namespace dd {
using std::wstring;
using std::to_wstring;

namespace {
struct Item {
    wstring title, body;
    Hotkey key{};       // 지정된 단축키가 있으면 표시
    wstring keys = L"";  // 바꿀 수 없는 키
};
struct Page {
    NavTab tab;
    std::vector<Item> items;
};

// 한글은 글자마다 줄이 바뀔 수 있어, 띄어쓰기에서만 바뀌도록 글자를 묶음
wstring words(const wstring& s) {
    wstring r;
    for (size_t i = 0; i < s.size(); ++i) {
        r += s[i];
        if (i + 1 < s.size() && s[i] != L' ' && s[i + 1] != L' ') r += L'\x2060';
    }
    return r;
}

// 시작하기 그림. 0 영역 만들기, 1 창 넣기, 2 적용
void drawStep(Surface& u, int step, R r) {
    u.fill(r, T.brand, 6);
    auto cell = [&](R c, wchar_t letter, bool full) {
        const Color k = areaColor(letter);
        u.fill(c, full ? k : mix(k, T.brand3, .48f), 4);
        u.text(wstring(1, letter), {c.x + 6, c.y + 2, 16, 18}, {12, 700}, T.white);
    };
    auto window = [&](R c) {
        u.fill(c, Color{0xf4f7f6}, 3), u.fill({c.x, c.y, c.w, 7}, Color{0xa9c8c8}, 3);
        for (int i = 0; i < 2; ++i) u.fill({c.x + 5, c.y + 13 + i * 6.f, c.w - 10 - i * 8.f, 2}, Color{0xa9c8c8});
    };
    if (step == 0) {
        const R a{r.x + 10, r.y + 10, 58, r.h - 20}, b{a.r() + 4, a.y, r.r() - 14 - a.r(), a.h};
        cell(a, L'A', false), cell(b, L'B', false);
        u.frame(b, T.white, 1.5f, 4, true);
    } else if (step == 1) {
        const R l{r.x + 8, r.y + 8, 40, r.h - 16}, a{l.r() + 14, r.y + 10, r.r() - l.r() - 24, r.h - 20};
        u.fill(l, Color{0xf4f7f6}, 4);
        for (int i = 0; i < 4; ++i) u.fill({l.x + 5, l.y + 8 + i * 13.f, 30, 6}, i == 1 ? T.cta : Color{0xc9d6d4}, 2);
        cell(a, L'A', false);
        window({a.x + 14, a.y + 22, a.w - 22, a.h - 28});
        const float y = l.y + 24;
        u.line({l.r() - 3, y}, {a.x + 10, y + 12}, T.cta, 2), u.dot({a.x + 11, y + 12}, 3.5f, T.cta);
    } else {
        const R a{r.x + 10, r.y + 10, 58, r.h - 20}, b{a.r() + 4, a.y, r.r() - 14 - a.r(), a.h};
        cell(a, L'A', true), cell(b, L'B', true);
        window(a.in(3)), window(b.in(3));
        u.dot({r.r() - 12, r.b() - 12}, 10, T.cta), u.glyph("ck", r.r() - 20, r.b() - 20, 16, T.onCta);
    }
}

std::vector<Page> pages() {
    const auto& k = g_app->set.keys;
    return {
        {{"flag", L"시작하기"}, {}},
        {{"tpl", L"영역 만들기"}, {
            {L"새 영역 그리기", L"배치 계획에서 모니터의 빈 곳을 드래그하세요. 다른 영역 위에 겹쳐 그리려면 ‘그리기’를 먼저 누르세요."},
            {L"옮기기와 크기 바꾸기", L"영역을 끌면 옮겨지고, 선택한 영역의 테두리에 있는 점을 끌면 크기가 바뀝니다. Alt를 누른 채 끌면 다른 영역이나 화면 끝에 달라붙지 않습니다."},
            {L"정확한 크기로 맞추기", L"영역을 선택하고 오른쪽 칸에 픽셀이나 화면 비율을 입력하세요. 방향키로 1픽셀, Shift+방향키로 10픽셀씩 옮길 수도 있습니다."},
            {L"겹친 영역의 앞뒤 순서", L"오른쪽 ‘영역’ 목록에서 위에 있을수록 앞에 보입니다. 목록의 화살표로 순서를 바꾸세요."},
            {L"빼기, 비우기, 삭제", L"영역을 마우스 오른쪽 버튼으로 누르세요. 프로그램 하나만 빼려면 이름을 고르거나 ‘열린 창’ 목록의 ×를 누르세요. 열려 있는 창은 그대로 있습니다."}}},
        {{"app", L"창 넣기"}, {
            {L"끌어서 넣기", L"왼쪽 ‘열린 창’에서 창을 끌어 영역 위에 놓으세요. 빈 곳에 놓으면 그 창의 지금 크기로 새 영역이 만들어집니다."},
            {L"한 영역에 창 여러 개 넣기", L"이미 창이 있는 영역에 놓으면 함께 넣을지, 있던 창과 바꿀지 고를 수 있습니다."},
            {L"적용할 때 최소화하기", L"화면에서 치워 둘 창은 배치 계획 아래의 ‘최소화’ 칸에 놓으세요."},
            {L"프로그램을 다시 열었을 때", L"저장한 레이아웃은 넣었던 프로그램을 기억합니다. 해당하는 창이 하나면 자동으로 연결하고, 여러 개면 적용할 때 어느 창인지 묻습니다."}}},
        {{"ck", L"적용과 저장"}, {
            {L"배치 적용", L"‘적용’을 누르면 넣어 둔 창이 한 번에 자리로 이동합니다. 다른 프로그램을 쓰는 중에도 단축키로 적용할 수 있습니다.", k[kApply]},
            {L"이전 위치로 되돌리기", L"‘복원’을 누르면 창이 적용하기 전 위치로 돌아갑니다. duruduru를 종료하면 되돌릴 기록이 사라집니다.", k[kRestore]},
            {L"레이아웃 저장", L"왼쪽 위의 ‘저장’을 누르면 지금 배치를 보관합니다. 레이아웃 이름을 누르면 업무용, 게임용처럼 여러 개를 만들고 바꿔 쓸 수 있습니다. 이름 옆 그림을 누르면 원하는 이모지로 바꿀 수 있습니다.", {}, L"Ctrl+S"},
            {L"레이아웃마다 단축키 지정", L"설정의 ‘레이아웃 단축키’에서 지정하면 편집 화면을 열지 않고 바로 적용할 수 있습니다."}}},
        {{"pop", L"빠른 배치"}, {
            {L"빠른 배치 열기", L"지금 열려 있는 창을 골라 저장한 레이아웃에 바로 배치하는 작은 창입니다. 어느 프로그램을 쓰고 있든 단축키로 열 수 있습니다.", k[kQuick]},
            {L"마우스로 배치하기", L"왼쪽에서 창을 고르고 오른쪽에서 영역을 누르세요. 필요한 만큼 반복한 뒤 아래쪽 배치 버튼을 누르면 됩니다."},
            {L"키보드로 배치하기", L"위아래 방향키로 창을 고르고 영역의 글자를 누르세요. 최소화할 창은 - 키를 누르고, Enter로 배치합니다."}}},
        {{"help", L"문제 해결"}, {
            {L"창이 움직이지 않아요", L"관리자 권한으로 실행한 프로그램은 duruduru도 관리자 권한일 때만 옮길 수 있습니다. 해당 영역을 선택하면 표시되는 안내에서 다시 실행하세요."},
            {L"창이 영역보다 크게 배치돼요", L"프로그램마다 더 줄일 수 없는 최소 크기가 있습니다. 배치 계획 위쪽 안내에서 영역을 창 크기에 맞추세요."},
            {L"단축키가 동작하지 않아요", L"다른 프로그램이 같은 키를 쓰고 있을 수 있습니다. 설정의 ‘단축키’에서 다른 키로 바꾸세요."},
            {L"모니터 연결이 끊겼어요", L"배치 계획 위쪽에서 대신 쓸 모니터를 고르면 그 화면에 배치합니다. 모니터를 다시 연결하면 원래 자리에 배치할 수 있습니다."},
            {L"창을 닫았는데 계속 실행돼요", L"단축키를 쓸 수 있도록 작업 표시줄 오른쪽 아이콘으로 남아 있습니다. 완전히 끝내려면 아이콘을 마우스 오른쪽 버튼으로 눌러 ‘종료’를 고르세요."}}}};
}
}  // namespace

void Editor::help(R b) {
    App& A = *g_app;
    const auto ps = pages();
    const int cur = std::clamp(A.dlg.tab, 0, (int)ps.size() - 1);
    std::vector<NavTab> tabs;
    for (auto& p : ps) tabs.push_back(p.tab);
    sideTabs(b, tabs);
    const float top = b.y + 54, bot = b.b() - 62;
    R box{b.x + 173, top, b.w - 175, bot - top};
    float x = b.x + 194, w = b.w - 216, y0 = top - scroll(L"help" + to_wstring(cur), box), y = y0;
    if (!cur) {
        static const struct { const wchar_t *t, *d; } steps[] = {
            {L"1. 자리 만들기", L"배치 계획 아래에서 기본 배치를 고르거나, 모니터 위를 드래그해 창을 놓을 자리를 만드세요. 이 자리를 ‘영역’이라고 합니다."},
            {L"2. 창 넣기", L"왼쪽 ‘열린 창’에서 원하는 창을 끌어 영역 위에 놓으세요. 창 옆의 ‘넣기’를 눌러도 됩니다."},
            {L"3. 적용하기", L"오른쪽 아래 ‘적용’을 누르면 창이 한 번에 이동합니다. ‘저장’해 두면 다음에도 같은 배치를 쓸 수 있습니다."}};
        const wstring lead = words(L"창을 놓을 자리를 정해 두면, 버튼이나 단축키 한 번으로 모든 창이 제자리를 찾아갑니다.");
        const float lh = measure(lead, fBody, w).height;
        text(lead, {x, y + 4, w, lh}, fBody, T.ink2, kWrap | kTop), y += lh + 18;
        for (int i = 0; i < 3; ++i) {
            const wstring d = words(steps[i].d);
            const float tx = x + 148, tw = w - 148, th = measure(d, fBody, tw).height, h = std::max(80.f, th + 28);
            drawStep(*this, i, {x, y, 130, 80});
            text(steps[i].t, {tx, y + 2, tw, 20}, fHead, T.ink);
            text(d, {tx, y + 27, tw, th}, fBody, T.ink2, kWrap | kTop);
            y += h + 14;
        }
        const wstring tip = words(L"‘적용’을 누르기 전에는 실제 창이 움직이지 않습니다. 적용한 뒤에도 ‘복원’으로 되돌릴 수 있으니 편하게 시도해 보세요.");
        const float th = measure(tip, fBody, w).height;
        line({x, y}, {x + w, y}, T.line), text(tip, {x, y + 14, w, th}, fBody, T.ink2, kWrap | kTop), y += th + 26;
    }
    for (size_t i = 0; i < ps[cur].items.size(); ++i) {
        const Item& it = ps[cur].items[i];
        if (i) line({x, y}, {x + w, y}, T.line);
        const wstring k = it.key.vk ? keyText(it.key) : it.keys;
        const float kw = k.empty() ? 0 : std::max(22.f, width(k, {11.5f, 600}) + 12);
        if (kw) kbd(k, x + w - kw, y + 11);
        text(it.title, {x, y + 12, w - kw - 12, 20}, fBold, T.ink);
        const wstring d = words(it.body);
        const float th = measure(d, fBody, w).height;
        text(d, {x, y + 38, w, th}, fBody, T.ink2, kWrap | kTop), y += th + 52;
    }
    endScroll(y - y0);
    const wchar_t* done = cur ? L"닫기" : L"시작하기";
    const float bw = width(done, fBold) + 36;
    button(L"d:done", {b.r() - 22 - bw, b.b() - 48, bw, 32}, done, Btn::Primary, [] { g_app->dlg = {}; });
}

}  // namespace dd

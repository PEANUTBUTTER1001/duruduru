// Direct2D·DirectWrite 그리기와 화면 색상
#pragma once
#include <windows.h>

#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <map>
#include <string>

#include "../core/engine.h"

namespace dd {
template <class T>
using Com = Microsoft::WRL::ComPtr<T>;

struct Pt { float x = 0, y = 0; };
struct R {
    float x = 0, y = 0, w = 0, h = 0;
    float r() const { return x + w; }
    float b() const { return y + h; }
    bool has(Pt p) const { return p.x >= x && p.x < r() && p.y >= y && p.y < b(); }
    R in(float d) const { return {x + d, y + d, w - 2 * d, h - 2 * d}; }
    R clip(const R& o) const;
};

struct Color {
    unsigned rgb = 0;
    float a = 1;
    Color alpha(float v) const { return {rgb, a * v}; }
};
Color mix(Color a, Color b, float t);  // t만큼 a

struct Theme {
    bool dark = false;
    Color ink, ink2, ink3, panel, panel2, hover, press, line, line2, field, brand, brand2, brand3, warn, warnInk, danger, focus, on, loc, snackBtn;
    Color onBrand{0xf1f7f6}, onBrand2{0xa9c8c8}, cta{0xff8347}, cta2{0xff9763}, onCta{0x2a0f02}, white{0xffffff}, black{0x000000};
    static Theme load();  // Windows의 앱 색상 모드에 맞춤
};
extern Theme T;
Color areaColor(wchar_t letter);

struct Font {
    float size = 13;
    int weight = 400;
    bool operator<(const Font& o) const { return size != o.size ? size < o.size : weight < o.weight; }
};
inline constexpr Font fBody{13, 400}, fBold{13, 600}, fSmall{12, 400}, fSmallB{12, 600}, fHead{14, 600}, fTitle{18, 600};

enum TextFlag { kLeft = 0, kCenter = 1, kRight = 2, kWrap = 4, kTop = 8 };

struct Factories {
    Com<ID2D1Factory> d2d;
    Com<IDWriteFactory> dw;
    Com<IWICImagingFactory> wic;
    static Factories& get();
    IDWriteTextFormat* format(Font f);
    ID2D1PathGeometry* path(const char* svg);  // 16×16 안의 선 그림
    // 프로그램 아이콘. 찾지 못하면 nullptr
    IWICBitmapSource* appIcon(const std::wstring& path, const std::wstring& appId);
    IWICBitmapSource* logo(int pixels);
    void trim();  // 창을 숨길 때 그림 자원 해제

private:
    std::map<Font, Com<IDWriteTextFormat>> formats_;
    std::map<std::string, Com<ID2D1PathGeometry>> paths_;
    std::map<std::wstring, Com<IWICBitmapSource>> icons_;
};
const char* glyphPath(const char* name);
bool isWin11();

}  // namespace dd

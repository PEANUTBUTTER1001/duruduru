// 실제 Windows 창과 모니터를 다루는 Platform 구현
#pragma once
#include <windows.h>

#include <functional>
#include <unordered_map>

#include "../core/engine.h"

struct IVirtualDesktopManager;

namespace dd {

class WinPlatform : public Platform {
public:
    WinPlatform();
    ~WinPlatform();
    void scan(std::vector<Window>& wins, std::vector<Monitor>& mons) override;
    bool snapshot(const Window& w, Before& out) override;
    PlaceResult place(const Window& w, const Rect& visible) override;
    Fail minimize(const Window& w) override;
    SizeLimit limits(const Window& w) override;
    void raise(const std::vector<WinKey>& frontFirst) override;
    Fail restore(const Before& b) override;

    // 이 조건을 만족하는 창만 다룸. 자동 검증에서 사용자의 창을 건드리지 않기 위한 용도
    std::function<bool(HWND)> only;
    std::function<bool(HWND)> locked;  // 관리자 권한 창으로 볼 창. 자동 검증용

private:
    struct AppInfo { std::wstring exe, path, program; };
    std::unordered_map<DWORD, AppInfo> procs_;           // 프로세스별 실행 파일 정보
    std::map<WinKey, std::pair<AppInfo, std::wstring>> store_;  // 스토어 앱은 최소화하면 실제 앱을 찾을 수 없어 기억
    IVirtualDesktopManager* desks_ = nullptr;

    AppInfo process(DWORD pid);
    bool describe(HWND h, Window& w);
};

HWND handle(WinKey k);
bool alive(WinKey k);
Rect visibleRect(HWND h);
std::vector<Monitor> listMonitors();
std::wstring appUserModelId(HWND h);

}  // namespace dd

#include <windows.h>

#include <objbase.h>
#include <shellapi.h>
#include <shobjidl.h>

#include "app.h"

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR args, int) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return 1;
#ifndef DD_TEST_HOOKS
    // 시작 메뉴 바로가기와 같은 ID로 작업 표시줄에 연결한다.
    SetCurrentProcessExplicitAppUserModelID(L"PeanutButter1001.Duruduru");
#endif
    {
        auto app = std::make_unique<dd::App>();
        if (app->start(wcsstr(args, L"--tray") != nullptr, wcsstr(args, L"--takeover") != nullptr)) {
            MSG m;
            while (GetMessageW(&m, nullptr, 0, 0) > 0) {
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
        }
        app->editor.reset(), app->quick.reset();
        dd::g_app = nullptr;
    }
    ExitProcess(0);  // 정적 COM 자원 해제 순서와 무관하게 종료
}

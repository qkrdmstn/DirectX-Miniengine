// 측정 로그 DISPLAY 줄의 주사율을 읽는다. 엔진 공용 헤더(pch.h)는 NOGDI를 정의해 DEVMODE를 가리므로,
// GDI가 필요한 이 조회는 windows.h를 직접 include하는 이 파일로 분리했다.
#include <windows.h>

namespace GameCore { extern HWND g_hWnd; }

namespace Viewer
{
    namespace CutPerf
    {
        // 창이 있는 모니터의 현재 주사율(Hz)을 읽는다. 알 수 없으면 0이다.
        unsigned RefreshHz()
        {
            // 창이 놓인 모니터의 장치 이름을 얻는다.
            MONITORINFOEXW monitor = {};
            monitor.cbSize = sizeof(monitor);
            const HMONITOR handle = MonitorFromWindow(GameCore::g_hWnd, MONITOR_DEFAULTTONEAREST);
            if (!handle || !GetMonitorInfoW(handle, &monitor)) return 0;

            // 그 장치의 현재 표시 모드에서 주사율을 읽는다. 0과 1은 기본값 표시라 모르는 값으로 본다.
            DEVMODEW mode = {};
            mode.dmSize = sizeof(mode);
            if (!EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &mode)) return 0;
            return mode.dmDisplayFrequency > 1 ? mode.dmDisplayFrequency : 0;
        }
    }
}
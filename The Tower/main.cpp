#include "stdafx.h"
#include "GameFramework.h"
#include "Input.h"

static GameFramework g_framework;

// 창 모드: 크기 조절은 막고 Alt+Enter로만 전체 화면 전환
static const DWORD kWindowedStyle = WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX;
static bool g_fullscreen = false;
static RECT g_windowedRect{};       // 전체 화면 전 창 위치와 크기

// 테두리 없는 전체 화면 전환. 창 스타일을 바꾸고 모니터 크기로 늘린다.
static void ToggleFullscreen(HWND hWnd)
{
    if (!g_fullscreen)
    {
        GetWindowRect(hWnd, &g_windowedRect);

        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfo(MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST), &mi);
        const RECT& m = mi.rcMonitor;

        SetWindowLongPtr(hWnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(hWnd, HWND_TOP, m.left, m.top, m.right - m.left, m.bottom - m.top,
                     SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    }
    else
    {
        const RECT& r = g_windowedRect;
        SetWindowLongPtr(hWnd, GWL_STYLE, kWindowedStyle | WS_VISIBLE);
        SetWindowPos(hWnd, HWND_NOTOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    }
    g_fullscreen = !g_fullscreen;
    // SetWindowPos가 WM_SIZE를 보내므로 버퍼 크기 변경은 거기서 처리된다.
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    // 모든 메시지를 먼저 Input에 보여 준다. (키, 마우스 상태 기록. 메시지를 먹지는 않음)
    Input::OnMessage(hWnd, msg, wParam, lParam);

    switch (msg)
    {
    case WM_ACTIVATE:
        // 다른 창으로 전환하면 게임 시간을 멈춘다. (포커스 처리를 위해 기본 처리도 하도록 break)
        g_framework.OnActivate(LOWORD(wParam) != WA_INACTIVE);
        break;

    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) DestroyWindow(hWnd);
        return 0;

    case WM_SYSKEYDOWN:
        // lParam 29번 비트 = Alt 눌림, 30번 비트 = 키를 누르고 있어서 반복된 입력
        if (wParam == VK_RETURN && (lParam & (1 << 29)) && !(lParam & (1 << 30)))
        {
            ToggleFullscreen(hWnd);
            return 0;
        }
        break;      // Alt+F4 등은 기본 처리

    case WM_SYSCHAR:
        if (wParam == VK_RETURN) return 0;   // Alt+Enter 때 나는 '띵' 소리 막기
        break;

    // 마우스 메시지는 위의 Input::OnMessage가 처리하므로 여기서 따로 받지 않는다.

    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED)
            g_framework.RequestResize(LOWORD(lParam), HIWORD(lParam));
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hWnd, msg, wParam, lParam);
}

int WINAPI wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int nCmdShow)
{
    const wchar_t* className = L"TheTowerWindow";

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInstance;
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = className;
    RegisterClassExW(&wc);

    const UINT width  = 1280;
    const UINT height = 720;

    const DWORD style = kWindowedStyle;
    RECT rc{ 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
    AdjustWindowRect(&rc, style, FALSE);   // 클라이언트 영역이 정확히 1280x720이 되도록

    HWND hWnd = CreateWindowExW(
        0, className, L"THE TOWER", style,
        CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, hInstance, nullptr);
    if (!hWnd) return -1;

    ShowWindow(hWnd, nCmdShow);

    MSG msg{};
    try
    {
        g_framework.Initialize(hWnd, width, height);

        // 메시지가 없을 때마다 한 프레임씩 진행하는 게임 루프
        while (msg.message != WM_QUIT)
        {
            if (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&msg);
                DispatchMessage(&msg);
            }
            else
            {
                g_framework.FrameAdvance();
            }
        }
    }
    catch (const std::exception& e)
    {
        MessageBoxA(nullptr, e.what(), "Error", MB_ICONERROR);
    }

    g_framework.Shutdown();
    return static_cast<int>(msg.wParam);
}

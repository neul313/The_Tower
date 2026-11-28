#include "Input.h"

#include <windowsx.h>   // GET_X_LPARAM, GET_Y_LPARAM

bool  Input::s_down[kKeyCount]     = {};
bool  Input::s_pressed[kKeyCount]  = {};
bool  Input::s_released[kKeyCount] = {};
POINT Input::s_mousePos            = {};
bool  Input::s_hasMousePos         = false;
float Input::s_mouseDeltaX         = 0.0f;
float Input::s_mouseDeltaY         = 0.0f;
float Input::s_wheel               = 0.0f;

// ---------------------------------------------------------------------------
// 키 하나의 상태 변경
//   Pressed/Released는 메시지가 올 때 바로 기록한다.
//   이전 프레임 Down과 비교하는 방식은 두 프레임 사이에 눌렀다 떼면(빠른 연타) 놓친다.
// ---------------------------------------------------------------------------
void Input::SetKey(int vk, bool down)
{
    if (vk < 0 || vk >= kKeyCount) return;

    if (down && !s_down[vk]) s_pressed[vk]  = true;     // 키를 누르고 있으면 WM_KEYDOWN이 반복되는데,
    if (!down && s_down[vk]) s_released[vk] = true;     // 이미 눌린 상태면 Pressed를 다시 켜지 않는다.
    s_down[vk] = down;
}

void Input::ReleaseAll()
{
    for (int vk = 0; vk < kKeyCount; ++vk)
        SetKey(vk, false);
}

void Input::ReleaseMouseButtons()
{
    SetKey(VK_LBUTTON, false);
    SetKey(VK_RBUTTON, false);
    SetKey(VK_MBUTTON, false);
}

// ---------------------------------------------------------------------------
// WndProc 맨 앞에서 모든 메시지를 넘겨받는다. (메시지를 먹지는 않는다)
// ---------------------------------------------------------------------------
void Input::OnMessage(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    // Alt를 누른 상태의 키, F10은 WM_SYSKEY 로 온다.
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        SetKey(static_cast<int>(wParam), true);
        break;

    case WM_KEYUP:
    case WM_SYSKEYUP:
        SetKey(static_cast<int>(wParam), false);
        break;

    // 마우스 버튼: 누르는 순간 위치를 새로 잡아서, 드래그 시작 때 이동량이 튀지 않게 한다.
    // 버튼을 누르는 동안 캡처해서 창 밖으로 나가도 메시지를 받는다.
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    {
        const int vk = (msg == WM_LBUTTONDOWN) ? VK_LBUTTON
                     : (msg == WM_RBUTTONDOWN) ? VK_RBUTTON : VK_MBUTTON;
        SetKey(vk, true);
        s_mousePos    = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        s_hasMousePos = true;
        SetCapture(hWnd);
        break;
    }

    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
    {
        const int vk = (msg == WM_LBUTTONUP) ? VK_LBUTTON
                     : (msg == WM_RBUTTONUP) ? VK_RBUTTON : VK_MBUTTON;
        SetKey(vk, false);
        // 다른 버튼이 아직 눌려 있으면 캡처를 유지한다.
        if (!s_down[VK_LBUTTON] && !s_down[VK_RBUTTON] && !s_down[VK_MBUTTON])
            ReleaseCapture();
        break;
    }

    case WM_MOUSEMOVE:
    {
        const POINT pos{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (s_hasMousePos)
        {
            // 한 프레임에 WM_MOUSEMOVE가 여러 번 올 수 있으니 더해 둔다.
            s_mouseDeltaX += static_cast<float>(pos.x - s_mousePos.x);
            s_mouseDeltaY += static_cast<float>(pos.y - s_mousePos.y);
        }
        s_mousePos    = pos;
        s_hasMousePos = true;
        break;
    }

    case WM_MOUSEWHEEL:
        // 휠 한 칸 = WHEEL_DELTA(120)
        s_wheel += static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA;
        break;

    // 드래그 중에 Alt+Tab 등으로 캡처를 빼앗기면 버튼 뗌 메시지가 안 온다.
    // 그대로 두면 계속 누르고 있는 상태로 남으므로 직접 뗀다.
    case WM_CAPTURECHANGED:
        if (reinterpret_cast<HWND>(lParam) != hWnd)
            ReleaseMouseButtons();
        break;

    // 포커스를 잃은 동안 뗀 키는 메시지가 안 온다. (W를 누른 채 Alt+Tab -> 계속 걷는 문제)
    case WM_KILLFOCUS:
        ReleaseAll();
        break;
    }
}

void Input::EndFrame()
{
    for (int vk = 0; vk < kKeyCount; ++vk)
    {
        s_pressed[vk]  = false;
        s_released[vk] = false;
    }
    s_mouseDeltaX = 0.0f;
    s_mouseDeltaY = 0.0f;
    s_wheel       = 0.0f;
}

bool Input::IsKeyDown(int vk)
{
    return vk >= 0 && vk < kKeyCount && s_down[vk];
}

bool Input::IsKeyPressed(int vk)
{
    return vk >= 0 && vk < kKeyCount && s_pressed[vk];
}

bool Input::IsKeyReleased(int vk)
{
    return vk >= 0 && vk < kKeyCount && s_released[vk];
}

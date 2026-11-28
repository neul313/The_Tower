#pragma once
#include "stdafx.h"

// =======================================================================================
// 키보드, 마우스 상태를 한곳에 모아 둔다. 어디서든 Input::IsKeyDown('W')처럼 쓴다.
//
//   IsKeyDown     : 누르고 있는 동안 계속 true       (이동, 카메라 회전)
//   IsKeyPressed  : 누른 그 프레임에만 true          (공격, 점프, 회피, 메뉴)
//   IsKeyReleased : 뗀 그 프레임에만 true            (차지 공격 발사 등)
//
// 키 코드는 Windows 가상 키 코드를 그대로 쓴다.
//   글자, 숫자: 'W', 'A', '1' (반드시 대문자)
//   특수 키   : VK_SPACE, VK_SHIFT, VK_ESCAPE ...
//   마우스    : VK_LBUTTON, VK_RBUTTON, VK_MBUTTON (키와 같은 방식으로 확인)
//
// 사용 순서
//   1) WndProc 맨 앞에서 Input::OnMessage(...)  -> 메시지로 상태 기록
//   2) 프레임 중에 IsKeyDown 등으로 읽기
//   3) 프레임 끝에서 Input::EndFrame()          -> 이번 프레임 전용 값 초기화
// =======================================================================================

class Input
{
public:
    static void OnMessage(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static void EndFrame();

    static bool IsKeyDown(int vk);
    static bool IsKeyPressed(int vk);
    static bool IsKeyReleased(int vk);

    static POINT GetMousePos()   { return s_mousePos; }    // 클라이언트 영역 기준 픽셀
    static float GetMouseDeltaX() { return s_mouseDeltaX; } // 이번 프레임에 움직인 픽셀
    static float GetMouseDeltaY() { return s_mouseDeltaY; }
    static float GetWheel()      { return s_wheel; }       // 이번 프레임 휠 칸 수 (위로 +)

private:
    static void SetKey(int vk, bool down);
    static void ReleaseAll();           // 포커스를 잃으면 전부 뗀 것으로 처리
    static void ReleaseMouseButtons();

    static constexpr int kKeyCount = 256;

    static bool  s_down[kKeyCount];      // 지금 눌려 있는가
    static bool  s_pressed[kKeyCount];   // 이번 프레임에 눌렸는가
    static bool  s_released[kKeyCount];  // 이번 프레임에 떼졌는가

    static POINT s_mousePos;
    static bool  s_hasMousePos;          // 첫 WM_MOUSEMOVE 전에는 이동량을 계산하지 않는다
    static float s_mouseDeltaX;
    static float s_mouseDeltaY;
    static float s_wheel;
};

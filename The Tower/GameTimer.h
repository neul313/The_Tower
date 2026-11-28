#pragma once
#include "stdafx.h"

// 프레임 사이에 흐른 시간(deltaTime)과 FPS를 잰다.
//   매 프레임 맨 처음에 Tick()을 한 번 부르고, DeltaTime()을 Update(dt)에 넘긴다.
//   이동, 쿨타임, 애니메이션은 전부 "속도 x dt"로 계산해야
//   60FPS든 144FPS든 같은 속도로 움직인다.
class GameTimer
{
public:
    void Reset();           // 게임 시작 때 한 번
    void Tick();            // 매 프레임 맨 처음에 한 번

    void Stop();            // 창이 비활성일 때 등. 멈춘 동안 dt = 0
    void Start();

    float DeltaTime() const { return m_deltaTime; }   // 초 단위
    float TotalTime() const { return m_totalTime; }   // 멈춘 시간은 빼고 흐른 시간(초)
    bool  IsStopped() const { return m_stopped; }

    // FPS는 1초마다 다시 계산한다. 이번 Tick에서 새로 계산됐으면 FpsUpdated()가 true.
    float FPS() const         { return m_fps; }
    float FrameTimeMs() const { return m_frameTimeMs; }
    bool  FpsUpdated() const  { return m_fpsUpdated; }

private:
    using Clock = std::chrono::steady_clock;

    // 창을 드래그하거나 중단점에 걸리면 한 프레임이 몇 초가 될 수 있다.
    // 그대로 쓰면 캐릭터가 벽을 뚫고 순간이동하므로 최대값을 둔다.
    static constexpr float kMaxDeltaTime = 0.1f;

    Clock::time_point m_prevTime{};
    float m_deltaTime = 0.0f;
    float m_totalTime = 0.0f;
    bool  m_stopped   = false;

    // FPS 계산용
    UINT  m_fpsFrameCount = 0;
    float m_fpsElapsed    = 0.0f;
    float m_fps           = 0.0f;
    float m_frameTimeMs   = 0.0f;
    bool  m_fpsUpdated    = false;
};

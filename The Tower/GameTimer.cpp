#include "GameTimer.h"

#include <algorithm>

void GameTimer::Reset()
{
    m_prevTime      = Clock::now();
    m_deltaTime     = 0.0f;
    m_totalTime     = 0.0f;
    m_fpsFrameCount = 0;
    m_fpsElapsed    = 0.0f;
    m_fpsUpdated    = false;
}

void GameTimer::Tick()
{
    const Clock::time_point now = Clock::now();
    const float rawDelta = std::chrono::duration<float>(now - m_prevTime).count();
    m_prevTime = now;

    // FPS는 멈춤 여부와 상관없이 실제로 그린 프레임 수로 잰다.
    m_fpsUpdated = false;
    ++m_fpsFrameCount;
    m_fpsElapsed += rawDelta;
    if (m_fpsElapsed >= 1.0f)
    {
        m_fps         = static_cast<float>(m_fpsFrameCount) / m_fpsElapsed;
        m_frameTimeMs = 1000.0f * m_fpsElapsed / static_cast<float>(m_fpsFrameCount);
        m_fpsFrameCount = 0;
        m_fpsElapsed    = 0.0f;
        m_fpsUpdated    = true;
    }

    if (m_stopped)
    {
        m_deltaTime = 0.0f;     // 게임 시간은 흐르지 않는다
        return;
    }

    m_deltaTime  = (std::min)(rawDelta, kMaxDeltaTime);
    m_totalTime += m_deltaTime;
}

void GameTimer::Stop()
{
    m_stopped = true;
}

void GameTimer::Start()
{
    // Tick이 매 프레임 m_prevTime을 갱신하므로, 다시 시작할 때 따로 맞출 필요는 없다.
    m_stopped = false;
}

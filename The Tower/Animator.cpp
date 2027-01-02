#include "Animator.h"
#include "Skeleton.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

// ===========================================================================
// 01.02 자세 섞기: out = from과 out을 a(0~1) 비율로 섞은 것
//   뼈 로컬 행렬을 크기/회전/위치로 분해해서 각각 섞은 뒤 다시 합친다.
//   행렬 원소를 그대로 섞으면 회전 중간에 크기가 줄어드는(찌그러지는) 문제가 생긴다.
// ===========================================================================
static void BlendLocals(const std::vector<XMFLOAT4X4>& from, std::vector<XMFLOAT4X4>& inout, float a)
{
    const size_t count = (std::min)(from.size(), inout.size());
    for (size_t i = 0; i < count; ++i)
    {
        XMVECTOR s0, r0, t0, s1, r1, t1;
        XMMatrixDecompose(&s0, &r0, &t0, XMLoadFloat4x4(&from[i]));
        XMMatrixDecompose(&s1, &r1, &t1, XMLoadFloat4x4(&inout[i]));

        const XMVECTOR S = XMVectorLerp(s0, s1, a);
        const XMVECTOR R = XMQuaternionSlerp(r0, r1, a);    // 회전은 구면 보간
        const XMVECTOR T = XMVectorLerp(t0, t1, a);

        XMStoreFloat4x4(&inout[i], XMMatrixScalingFromVector(S) * XMMatrixRotationQuaternion(R) * XMMatrixTranslationFromVector(T));
    }
}

// ---------------------------------------------------------------------------
// 설정
// ---------------------------------------------------------------------------
void Animator::SetSkeleton(const Skeleton* skeleton)
{
    if (m_skeleton == skeleton) return;     // 같으면 재생 중인 상태를 그대로 둔다

    m_skeleton = skeleton;
    m_clip = -1;
    m_time = 0.0f;
    m_once = -1;
    m_onceTime = 0.0f;
    m_onceSpeed = 1.0f;
    m_blendDuration = 0.0f;
    m_lastLocals.clear();       // 뼈 구조가 바뀌면 예전 자세는 쓸 수 없다
}

bool Animator::HasClips() const
{
    return m_skeleton && !m_skeleton->animations.empty();
}

// 01.02 지금 화면에 나온 자세(지난 프레임)를 출발 자세로 저장하고 섞기 시작
void Animator::StartBlend(float duration)
{
    // 아직 한 번도 그린 적이 없으면(첫 클립) 섞을 자세가 없다 -> 바로 시작
    if (duration <= 0.0f || m_lastLocals.empty())
    {
        m_blendDuration = 0.0f;
        return;
    }
    m_fromLocals = m_lastLocals;     // 섞는 도중에 또 바뀌어도 "지금 보이는 자세"에서 출발하니 튀지 않는다
    m_blendElapsed = 0.0f;
    m_blendDuration = duration;
}

// ---------------------------------------------------------------------------
// 반복 동작
// ---------------------------------------------------------------------------
bool Animator::PlayIndex(int index)
{
    if (!HasClips()) return false;
    if (index < 0 || index >= static_cast<int>(m_skeleton->animations.size())) return false;

    if (index != m_clip)        // 다른 클립일 때만 처음부터. 같은 클립이면 이어서 재생
    {
        // 01.02 화면에 보이는 동작이 바뀔 때만 섞는다.
        //   1회 동작 중이면 반복 동작은 안 보이므로 그냥 바꿔 두고, 1회 동작이 끝날 때 섞는다.
        const bool visibleChange = (m_once < 0) && (m_clip >= 0);

        m_clip = index;
        m_time = 0.0f;
        if (visibleChange) StartBlend(blendTime);
    }
    return true;
}

bool Animator::Play(const std::string& name)
{
    if (!HasClips()) return false;
    return PlayIndex(m_skeleton->FindAnimation(name));
}

bool Animator::PlayAny(std::initializer_list<const char*> names)
{
    for (const char* name : names)
        if (Play(name)) return true;
    return PlayIndex(0);        // 하나도 없으면 0번 클립이라도
}

// ---------------------------------------------------------------------------
// 1회 동작
// ---------------------------------------------------------------------------
bool Animator::PlayOnce(const std::string& name)
{
    if (!HasClips()) return false;
    const int index = m_skeleton->FindAnimation(name);
    if (index < 0) return false;

    m_once = index;
    m_onceTime = 0.0f;
    m_onceSpeed = 1.0f;
    StartBlend(onceBlendIn);    // 01.02 짧게 섞으며 시작 (입력에 바로 반응하도록)
    return true;
}

bool Animator::PlayOnceFor(const std::string& name, float seconds)
{
    if (!PlayOnce(name)) return false;

    const float duration = m_skeleton->animations[m_once].duration;
    if (seconds > 0.0f && duration > 0.0f)
        m_onceSpeed = duration / seconds;   // 1.4초 클립을 0.6초에 -> 2.33배
    return true;
}

float Animator::GetOnceDuration() const
{
    if (!HasClips() || m_once < 0) return 0.0f;
    return m_skeleton->animations[m_once].duration;
}

float Animator::GetOnceProgress() const
{
    const float duration = GetOnceDuration();
    return (duration > 0.0f) ? (std::min)(m_onceTime / duration, 1.0f) : 0.0f;
}

std::string Animator::GetCurrentName() const
{
    if (!HasClips()) return {};
    const int shown = (m_once >= 0) ? m_once : m_clip;
    return (shown >= 0) ? m_skeleton->animations[shown].name : std::string();
}

// ---------------------------------------------------------------------------
// 재생
// ---------------------------------------------------------------------------
void Animator::Update(float dt, std::vector<XMFLOAT4X4>& outPalette)
{
    if (!HasClips()) return;

    // --- 1) 이번 프레임에 보여 줄 클립과 시간 정하기 ---
    int   shown = -1;
    float time = 0.0f;

    if (m_once >= 0)
    {
        m_onceTime += dt * speed * m_onceSpeed;
        if (m_onceTime < m_skeleton->animations[m_once].duration)
        {
            shown = m_once;
            time = m_onceTime;
        }
        else
        {
            m_once = -1;                // 1회 동작 끝 -> 반복 동작으로 (멈춰 있던 곳부터 이어서)
            StartBlend(blendTime);      // 01.02 1회 동작의 마지막 자세에서 부드럽게 돌아간다
        }
    }

    if (shown < 0)
    {
        if (m_clip < 0) return;

        const AnimationClip& clip = m_skeleton->animations[m_clip];
        m_time += dt * speed;
        if (clip.duration > 0.0f)
        {
            m_time = std::fmod(m_time, clip.duration);
            if (m_time < 0.0f) m_time += clip.duration;     // speed가 음수(역재생)일 때
        }
        shown = m_clip;
        time = m_time;
    }

    // --- 2) 목표 자세: 기본 자세 -> 키프레임 보간으로 덮어쓰기 ---
    m_skeleton->GetBindLocals(m_locals);
    m_skeleton->animations[shown].Sample(time, m_locals);

    // --- 3) 01.02 블렌딩: 저장해 둔 자세에서 목표 자세로 서서히 ---
    if (m_blendDuration > 0.0f)
    {
        m_blendElapsed += dt;
        float a = (std::min)(m_blendElapsed / m_blendDuration, 1.0f);
        a = a * a * (3.0f - 2.0f * a);      // smoothstep: 천천히 시작해서 천천히 끝남

        BlendLocals(m_fromLocals, m_locals, a);

        if (m_blendElapsed >= m_blendDuration)
            m_blendDuration = 0.0f;         // 다 섞었음
    }

    // --- 4) 뼈 최종 행렬 + 이번 자세 기억 (다음 전환 때 출발 자세) ---
    m_skeleton->ComputePalette(m_locals, outPalette);
    m_lastLocals = m_locals;
}
#include "Player.h"
#include "Camera.h"
#include "Input.h"
#include "Skeleton.h"

#include <cmath>

using namespace DirectX;

// 01.02 애니메이션 코드 분리함.

// 01.02 Roll 클립이 없을 때 쓰는 구르기 시간(초)
static constexpr float kDefaultRollTime = 0.6f;


// ---------------------------------------------------------------------------
// 01.02 이동 도우미
// ---------------------------------------------------------------------------
XMFLOAT3 Player::InputDirection(float moveForward, float moveRight) const
{
    const XMFLOAT3 f = m_camera->GetForwardXZ();
    const XMFLOAT3 r = m_camera->GetRightXZ();
    XMVECTOR dir = XMVectorAdd(XMVectorScale(XMLoadFloat3(&f), moveForward),
        XMVectorScale(XMLoadFloat3(&r), moveRight));
    dir = XMVector3Normalize(dir);      // 대각선이 더 빨라지지 않게 길이 1로

    XMFLOAT3 out;
    XMStoreFloat3(&out, dir);
    return out;
}

XMFLOAT3 Player::FacingDirection() const
{
    // rotation.y = atan2(x, z) + modelYawOffset 으로 정했으므로 반대로 풀면 바라보는 방향
    const float yaw = transform.rotation.y - modelYawOffset;
    return XMFLOAT3(std::sin(yaw), 0.0f, std::cos(yaw));
}

void Player::MoveAndFace(const XMFLOAT3& dir, float distance)
{
    // 위치 += 방향 x 거리  (거리 = 속도 x dt -> FPS와 상관없이 1초에 같은 거리)
    transform.position.x += dir.x * distance;
    transform.position.z += dir.z * distance;

    // 움직이는 방향을 바라보게 한다.
    //   RotationY(θ)는 +Z를 (sinθ, 0, cosθ)로 돌리므로 θ = atan2(x, z)면 +Z가 dir을 향한다.
    transform.rotation.y = std::atan2(dir.x, dir.z) + modelYawOffset;
}

void Player::StartRoll(const XMFLOAT3& dir)
{
    m_rollDir = dir;
    m_rollTimer = rollDuration;             // 01.02 클립 길이와 상관없이 정해진 시간만 구른다

    // 애니메이션도 rollDuration 안에 끝나게 빠르게 재생. 클립이 없으면 이동만 한다.
    m_animator.PlayOnceFor("Roll", rollDuration);
}


// ---------------------------------------------------------------------------
// 매 프레임
// ---------------------------------------------------------------------------
void Player::Update(float dt)
{
    // SetSkeleton은 매 프레임 불러도 된다. 뼈 구조가 같으면 아무 일도 안 한다.
    // (skeleton은 생성 후 SetupCharacter에서 들어오므로 생성자가 아니라 여기서 연결)
    m_animator.SetSkeleton(skeleton);

    float moveForward = 0.0f, moveRight = 0.0f;
    if (Input::IsKeyDown('W')) moveForward += 1.0f;
    if (Input::IsKeyDown('S')) moveForward -= 1.0f;
    if (Input::IsKeyDown('D')) moveRight   += 1.0f;
    if (Input::IsKeyDown('A')) moveRight   -= 1.0f;

    const bool moving  = (moveForward != 0.0f || moveRight != 0.0f);
    const bool running = moving && Input::IsKeyDown(VK_CONTROL);      // 01.02 달리기: Ctrl

    // --- 01.02 구르기 시작: Shift를 누른 순간 한 번 (구르는 중에는 다시 시작하지 않음) ---
    if (m_rollTimer <= 0.0f && Input::IsKeyPressed(VK_SHIFT))
        StartRoll(moving ? InputDirection(moveForward, moveRight) : FacingDirection());

    // --- 01.02 구르는 중: 입력 무시, 정해진 방향으로 이동 ---
    if (m_rollTimer > 0.0f)
    {
        m_rollTimer -= dt;
        MoveAndFace(m_rollDir, (rollDistance / rollDuration) * dt);
        m_animator.Update(dt, bonePalette);
        return;
    }

    // --- 반복 동작: 무엇을 할지만 정하고 재생은 Animator에게 ---
    if (running)     m_animator.PlayAny({ "Run", "Walk", "Idle" });
    else if (moving) m_animator.PlayAny({ "Walk", "Idle" });
    else             m_animator.PlayAny({ "Idle" });
    m_animator.Update(dt, bonePalette);     // 멈춰 있을 때도 대기 동작이 나오도록 return보다 먼저

    if (!moving) return;

    const float speed = running ? moveSpeed * runMultiplier : moveSpeed;
    MoveAndFace(InputDirection(moveForward, moveRight), speed * dt);
}
#pragma once
#include "GameObject.h"
#include "Animator.h"       // 01.02

class Camera;

// 플레이어: WASD로 카메라가 보는 방향 기준 이동, Shift로 달리기.
// 전투, 체력 같은 건 나중에 여기(또는 ~!서의소 님!~ 쪽 컴포넌트)에 붙인다.
// 잘부탁합니당.
// 12.26 이동 상태(대기/걷기/달리기)에 맞는 애니메이션을 재생한다.

class Player : public GameObject
{
public:
    explicit Player(const Camera* camera) : m_camera(camera) {}

    void Update(float dt) override;

    float moveSpeed = 3.0f;     // 초당 유닛
    float runMultiplier = 2.0f;     // Ctrl을 누르면 몇 배
    float rollDuration = 0.65f;     // 01.02 구르기에 걸리는 시간(초). 애니메이션도 이 시간에 맞춰 빨라진다
    float rollDistance = 3.5f;     // 01.02 구르기 한 번에 이동하는 거리

    // 모델이 처음에 바라보는 방향 보정. 이동할 때 뒤로 걸으면 XM_PI로 바꾼다.
    float modelYawOffset = 0.0f;

private:
    // 1.2 기존 코드를 Animator로 옮김
    // 1.2 이동 도우미
    DirectX::XMFLOAT3 InputDirection(float moveForward, float moveRight) const;   // 입력 -> 카메라 기준 방향 (길이 1)
    DirectX::XMFLOAT3 FacingDirection() const;                                     // 지금 바라보는 방향 (길이 1)
    void MoveAndFace(const DirectX::XMFLOAT3& dir, float distance);                // dir로 이동하고 그쪽을 바라봄
    void StartRoll(const DirectX::XMFLOAT3& dir);

    const Camera* m_camera = nullptr;

    Animator m_animator;            // 01.02 애니메이션 재생 (몬스터도 같은 클래스를 쓴다)

    // 01.02 구르기 상태
    float             m_rollTimer = 0.0f;               // 남은 구르기 시간(초). 0보다 크면 구르는 중
    DirectX::XMFLOAT3 m_rollDir{ 0.0f, 0.0f, 1.0f };    // 구르는 방향

};

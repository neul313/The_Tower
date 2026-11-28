#pragma once
#include "GameObject.h"

class Camera;

// 플레이어: WASD로 카메라가 보는 방향 기준 이동, Shift로 달리기.
// 전투, 체력 같은 건 나중에 여기(또는 서의소 님 쪽 컴포넌트)에 붙인다.
class Player : public GameObject
{
public:
    explicit Player(const Camera* camera) : m_camera(camera) {}

    void Update(float dt) override;

    float moveSpeed     = 4.5f;     // 초당 유닛
    float runMultiplier = 2.0f;     // Shift를 누르면 몇 배

    // 모델이 처음에 바라보는 방향 보정. 이동할 때 뒤로 걸으면 XM_PI로 바꾼다.
    float modelYawOffset = 0.0f;

private:
    const Camera* m_camera = nullptr;
};

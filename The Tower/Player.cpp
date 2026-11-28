#include "Player.h"
#include "Camera.h"
#include "Input.h"

#include <cmath>

using namespace DirectX;

void Player::Update(float dt)
{
    float moveForward = 0.0f, moveRight = 0.0f;
    if (Input::IsKeyDown('W')) moveForward += 1.0f;
    if (Input::IsKeyDown('S')) moveForward -= 1.0f;
    if (Input::IsKeyDown('D')) moveRight   += 1.0f;
    if (Input::IsKeyDown('A')) moveRight   -= 1.0f;

    if (moveForward == 0.0f && moveRight == 0.0f) return;

    // 카메라가 보는 방향 기준으로 이동 방향을 정한다.
    const XMFLOAT3 f = m_camera->GetForwardXZ();
    const XMFLOAT3 r = m_camera->GetRightXZ();
    XMVECTOR dir = XMVectorAdd(XMVectorScale(XMLoadFloat3(&f), moveForward),
                               XMVectorScale(XMLoadFloat3(&r), moveRight));
    dir = XMVector3Normalize(dir);      // 대각선이 더 빨라지지 않게 길이 1로

    float speed = moveSpeed;
    if (Input::IsKeyDown(VK_SHIFT)) speed *= runMultiplier;

    // 위치 += 방향 x 속도 x dt  -> FPS와 상관없이 1초에 같은 거리
    XMVECTOR pos = XMLoadFloat3(&transform.position);
    pos = XMVectorAdd(pos, XMVectorScale(dir, speed * dt));
    XMStoreFloat3(&transform.position, pos);

    // 움직이는 방향을 바라보게 한다.
    //   RotationY(θ)는 +Z를 (sinθ, 0, cosθ)로 돌리므로 θ = atan2(x, z)면 +Z가 dir을 향한다.
    //   지금은 바로 돌아간다. 나중에 부드럽게 돌리려면 현재 각도에서 목표 각도로 보간한다.
    XMFLOAT3 d;
    XMStoreFloat3(&d, dir);
    transform.rotation.y = std::atan2(d.x, d.z) + modelYawOffset;
}

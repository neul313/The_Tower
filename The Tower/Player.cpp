#include "Player.h"
#include "Camera.h"
#include "Input.h"
#include "Skeleton.h"

#include <cmath>

using namespace DirectX;

void Player::UpdateBoneTest(float dt)
{
    if (!skeleton) return;

    if (!Input::IsKeyDown('K'))
    {
        if (m_testing) bonePalette = skeleton->bindPalette;     // 떼면 기본 자세로
        m_testing = false;
        return;
    }

    if (m_testNode == -2)
    {
        m_testNode = skeleton->FindNode("Spine");
        if (m_testNode < 0) m_testNode = skeleton->FindNode("spine");
        OutputDebugStringA(m_testNode >= 0
            ? ("[BoneTest] bending node: " + skeleton->nodes[m_testNode].name + "\n").c_str()
            : "[BoneTest] no node named Spine (check the hierarchy in the output window)\n");
    }
    if (m_testNode < 0) return;

    m_testing   = true;
    m_testTime += dt;

    // 기본 자세 로컬 변환을 복사한 뒤, 척추 하나만 "기본 자세 위에 회전을 더한다".
    // 회전을 왼쪽에 곱하면 그 뼈 자신의 축 기준으로 돈다. (행 벡터: 먼저 돌리고, 그다음 원래 자리로)
    skeleton->GetBindLocals(m_testLocals);
    const float angle = std::sin(m_testTime * 3.0f) * 0.6f;    // 약 ±34도
    const XMMATRIX bent = XMMatrixRotationX(angle) * XMLoadFloat4x4(&m_testLocals[m_testNode]);
    XMStoreFloat4x4(&m_testLocals[m_testNode], bent);

    skeleton->ComputePalette(m_testLocals, bonePalette);
}

void Player::Update(float dt)
{
    UpdateBoneTest(dt);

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

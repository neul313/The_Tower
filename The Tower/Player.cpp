#include "Player.h"
#include "Camera.h"
#include "Input.h"
#include "Skeleton.h"

#include <cmath>

using namespace DirectX;

// 12.26 본격적인 애니메이션 시작, 테스트 종료

//void Player::UpdateBoneTest(float dt)
//{
//    if (!skeleton) return;
//
//    if (!Input::IsKeyDown('K'))
//    {
//        if (m_testing) bonePalette = skeleton->bindPalette;     // 떼면 기본 자세로
//        m_testing = false;
//        return;
//    }
//
//    if (m_testNode == -2)
//    {
//        m_testNode = skeleton->FindNode("Spine");
//        if (m_testNode < 0) m_testNode = skeleton->FindNode("spine");
//        OutputDebugStringA(m_testNode >= 0
//            ? ("[BoneTest] bending node: " + skeleton->nodes[m_testNode].name + "\n").c_str()
//            : "[BoneTest] no node named Spine (check the hierarchy in the output window)\n");
//    }
//    if (m_testNode < 0) return;
//
//    m_testing   = true;
//    m_testTime += dt;
//
//    // 기본 자세 로컬 변환을 복사한 뒤, 척추 하나만 "기본 자세 위에 회전을 더한다".
//    // 회전을 왼쪽에 곱하면 그 뼈 자신의 축 기준으로 돈다. (행 벡터: 먼저 돌리고, 그다음 원래 자리로)
//    skeleton->GetBindLocals(m_testLocals);
//    const float angle = std::sin(m_testTime * 3.0f) * 0.6f;    // 약 ±34도
//    const XMMATRIX bent = XMMatrixRotationX(angle) * XMLoadFloat4x4(&m_testLocals[m_testNode]);
//    XMStoreFloat4x4(&m_testLocals[m_testNode], bent);
//
//    skeleton->ComputePalette(m_testLocals, bonePalette);
//}

// 12.26 상태에 맞는 클립 번호. 그 클립이 없으면 비슷한 것으로 대신한다.
//   달리기 없음 -> 걷기, 걷기 없음 -> 대기, 대기도 없음 -> 0번 클립
int Player::FindClipFor(MoveState state) const
{
    if (!skeleton || skeleton->animations.empty()) return -1;

    int index = -1;
    if (state == MoveState::Run)                index = skeleton->FindAnimation("Run");
    if (index < 0 && state != MoveState::Idle)  index = skeleton->FindAnimation("Walk");
    if (index < 0)                              index = skeleton->FindAnimation("Idle");
    if (index < 0)                              index = 0;
    return index;
}

// 12.26 애니메이션 재생: 기본 자세 -> 클립으로 덮어쓰기 -> 뼈 최종 행렬
// 제발 잘됏으면
void Player::UpdateAnimation(float dt, MoveState state)
{
    const int want = FindClipFor(state);
    if (want < 0) return;               // 애니메이션이 하나도 없으면 기본 자세(bonePalette) 그대로

    if (want != m_animIndex)
    {
        m_animIndex = want;
        m_animTime = 0.0f;             // 클립이 바뀌면 처음부터 (부드러운 전환은 다음 단계에서 블렌딩으로)
    }

    const AnimationClip& clip = skeleton->animations[m_animIndex];
    m_animTime += dt;
    if (clip.duration > 0.0f)
        m_animTime = std::fmod(m_animTime, clip.duration);     // 끝나면 처음으로 (반복 재생)

    skeleton->GetBindLocals(m_animLocals);                // 1) 기본 자세에서 시작
    clip.Sample(m_animTime, m_animLocals);                // 2) 키프레임 보간으로 덮어쓰기
    skeleton->ComputePalette(m_animLocals, bonePalette);  // 3) 뼈 최종 행렬 (프레임워크가 GPU로 올린다)
}


void Player::Update(float dt)
{
    float moveForward = 0.0f, moveRight = 0.0f;
    if (Input::IsKeyDown('W')) moveForward += 1.0f;
    if (Input::IsKeyDown('S')) moveForward -= 1.0f;
    if (Input::IsKeyDown('D')) moveRight += 1.0f;
    if (Input::IsKeyDown('A')) moveRight -= 1.0f;

    // 12.26 이동 상태 결정 -> 애니메이션. 멈춰 있을 때도 대기 동작이 나오도록 return보다 먼저 부른다.
    const bool moving = (moveForward != 0.0f || moveRight != 0.0f);
    const bool running = moving && Input::IsKeyDown(VK_SHIFT);
    UpdateAnimation(dt, running ? MoveState::Run : (moving ? MoveState::Walk : MoveState::Idle));

    if (!moving) return;

    // 카메라가 보는 방향 기준으로 이동 방향을 정한다.
    const XMFLOAT3 f = m_camera->GetForwardXZ();
    const XMFLOAT3 r = m_camera->GetRightXZ();
    XMVECTOR dir = XMVectorAdd(XMVectorScale(XMLoadFloat3(&f), moveForward),
        XMVectorScale(XMLoadFloat3(&r), moveRight));
    dir = XMVector3Normalize(dir);      // 대각선이 더 빨라지지 않게 길이 1로

    const float speed = running ? moveSpeed * runMultiplier : moveSpeed;

    // 위치 += 방향 x 속도 x dt  -> FPS와 상관없이 1초에 같은 거리
    XMVECTOR pos = XMLoadFloat3(&transform.position);
    pos = XMVectorAdd(pos, XMVectorScale(dir, speed * dt));
    XMStoreFloat3(&transform.position, pos);

    // 움직이는 방향을 바라보게 한다.
    //   RotationY(θ)는 +Z를 (sinθ, 0, cosθ)로 돌리므로 θ = atan2(x, z)면 +Z가 dir을 향한다.
    XMFLOAT3 d;
    XMStoreFloat3(&d, dir);
    transform.rotation.y = std::atan2(d.x, d.z) + modelYawOffset;
}

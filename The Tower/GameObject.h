#pragma once
#include "stdafx.h"
#include <vector>

class Mesh;
class Skeleton;

// 위치, 회전, 크기. 이 셋으로 월드 행렬을 만든다.
struct Transform
{
    DirectX::XMFLOAT3 position{ 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT3 rotation{ 0.0f, 0.0f, 0.0f };   // 라디안. x = pitch, y = yaw(좌우), z = roll
    DirectX::XMFLOAT3 scale   { 1.0f, 1.0f, 1.0f };

    // 월드 = 크기 x 회전 x 이동 (DirectX는 행 벡터라 왼쪽부터 먼저 적용된다)
    //   순서가 바뀌면(이동 x 회전) 물체가 제자리가 아니라 원점을 중심으로 공전한다.
    DirectX::XMMATRIX GetWorld() const
    {
        using namespace DirectX;
        return XMMatrixScaling(scale.x, scale.y, scale.z)
             * XMMatrixRotationRollPitchYaw(rotation.x, rotation.y, rotation.z)
             * XMMatrixTranslation(position.x, position.y, position.z);
    }
};

// 게임 안의 모든 물체(플레이어, 몬스터, 투사체, 벽, 아이템...)의 기반 클래스.
//   - 움직임, AI 같은 로직은 상속받아 Update(dt)에 쓴다.
//   - 그리기는 프레임워크가 한다. 오브젝트는 "무엇을(mesh, texture) 어디에(transform)"만 가진다.
class GameObject
{
public:
    virtual ~GameObject() = default;

    // 매 프레임 한 번. dt = 지난 프레임부터 흐른 시간(초)
    virtual void Update(float dt) { (void)dt; }

    // 삭제 예약. 바로 지우지 않고, 이번 프레임 Update가 모두 끝난 뒤 Scene이 지운다.
    //   (Update 도중에 지우면 다른 오브젝트가 들고 있던 포인터가 그 자리에서 깨진다)
    //   Destroy한 오브젝트의 포인터는 이번 프레임까지만 쓸 수 있다. 들고 있던 포인터는 목록에서 빼 둘 것.
    void Destroy()          { m_destroyed = true; }
    bool IsDestroyed() const { return m_destroyed; }

    Transform   transform;
    const Mesh* mesh         = nullptr;    // nullptr이면 그리지 않는다 (트리거 영역 등)
    UINT        textureIndex = 0;          // SRV 힙 칸 번호. 0 = 흰색 (정점 색 그대로)
    bool        visible      = true;

    // 스킨 메시일 때만: 뼈 구조와, 이번 프레임의 뼈 최종 행렬(팔레트).
    // 애니메이션이 매 프레임 bonePalette를 다시 계산하고, 프레임워크가 GPU로 올린다.
    const Skeleton*                  skeleton = nullptr;
    std::vector<DirectX::XMFLOAT4X4> bonePalette;

private:
    bool m_destroyed = false;
};

// 테스트용: 제자리에서 계속 도는 물체. Update를 오버라이드하는 가장 간단한 예.
class Spinner : public GameObject
{
public:
    float spinSpeed = 1.0f;     // 초당 회전 각도(라디안). 약 57도/초

    void Update(float dt) override
    {
        transform.rotation.y += spinSpeed * dt;
    }
};

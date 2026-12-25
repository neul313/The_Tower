#pragma once
#include "GameObject.h"
#include <vector>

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

    float moveSpeed     = 3.0f;     // 초당 유닛
    float runMultiplier = 2.0f;     // Shift를 누르면 몇 배

    // 모델이 처음에 바라보는 방향 보정. 이동할 때 뒤로 걸으면 XM_PI로 바꾼다.
    float modelYawOffset = 0.0f;

private:
    // 뼈 연결 확인용 테스트: K를 누르고 있으면 척추 뼈를 앞뒤로 흔든다.
    // 척추 위(가슴, 팔, 머리)가 같이 흔들리고 다리는 가만히 있으면 계층이 제대로 읽힌 것.
    // 애니메이션 시스템이 생기면 지운다.
   
    // 12.26 본격적인 애니메이션 준비 -> 테스트 삭제
    //void UpdateBoneTest(float dt);

    //const Camera* m_camera = nullptr;

    //int   m_testNode = -2;      // 흔들 노드 번호. -2 = 아직 안 찾음, -1 = 못 찾음
    //float m_testTime = 0.0f;
    //bool  m_testing  = false;
    //std::vector<DirectX::XMFLOAT4X4> m_testLocals;

    // 12.26 이동 상태
    enum class MoveState { Idle, Walk, Run };

    void UpdateAnimation(float dt, MoveState state);   // 12.26 상태에 맞는 클립을 골라 재생
    int  FindClipFor(MoveState state) const;           // 12.26 상태 -> 클립 번호 (없으면 비슷한 것)

    const Camera* m_camera = nullptr;

    // 12.26 애니메이션 재생 상태
    int   m_animIndex = -1;         // 지금 재생 중인 클립 번호 (skeleton->animations). -1 = 없음
    float m_animTime = 0.0f;       // 그 클립 안의 시간(초)
    std::vector<DirectX::XMFLOAT4X4> m_animLocals;     // 매 프레임 쓰는 뼈 로컬 변환 (재할당 줄이려고 멤버로)

};

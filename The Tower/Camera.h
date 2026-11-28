#pragma once
#include "stdafx.h"

// 3인칭 궤도(orbit) 카메라.
// 목표 지점(target, 나중에는 플레이어 위치)을 중심으로
//   yaw   = 좌우 회전 각도 (라디안, 0이면 목표의 -Z 쪽 = 뒤에서 +Z 방향을 본다)
//   pitch = 위아래 각도 (라디안, +면 위에서 내려다본다)
//   distance = 목표와의 거리
// 이 세 값으로 카메라 위치를 계산한다. (구면 좌표)

class Camera
{
public:
    // 투영 설정. 화면 비율은 창 크기가 바뀔 때마다 SetAspect로 갱신한다.
    void SetLens(float fovY, float aspect, float nearZ, float farZ);
    void SetAspect(float aspect) { m_aspect = aspect; }

    // 카메라가 바라볼 중심. 나중에 매 프레임 플레이어 위치를 넣으면 따라다닌다.
    void SetTarget(const DirectX::XMFLOAT3& target) { m_target = target; }
    // 중심에서 위로 얼마나 올려서 볼지 (발 대신 가슴, 머리 쪽을 보게)
    void SetTargetHeight(float height) { m_targetHeight = height; }

    void Rotate(float deltaYaw, float deltaPitch);  // 마우스 드래그
    void Zoom(float deltaDistance);                 // 마우스 휠

    // 위 값들로 뷰, 투영 행렬을 다시 계산한다. 그리기 전에 매 프레임 호출.
    void UpdateMatrices();

    DirectX::XMMATRIX GetView() const     { return DirectX::XMLoadFloat4x4(&m_view); }
    DirectX::XMMATRIX GetProj() const     { return DirectX::XMLoadFloat4x4(&m_proj); }
    DirectX::XMFLOAT3 GetPosition() const { return m_position; }

    // 바닥(XZ 평면) 기준 카메라 앞, 오른쪽 방향 (길이 1).
    // 나중에 WASD 이동을 "카메라가 보는 방향 기준"으로 만들 때 쓴다.
    DirectX::XMFLOAT3 GetForwardXZ() const;
    DirectX::XMFLOAT3 GetRightXZ() const;

private:
    DirectX::XMFLOAT3 m_target{ 0.0f, 0.0f, 0.0f };
    float m_targetHeight = 0.0f;

    float m_yaw      = 0.0f;
    float m_pitch    = 0.35f;   // 약 20도 위에서
    float m_distance = 5.0f;

    // 각도, 거리 제한
    float m_minPitch = -0.2f;   // 살짝 아래에서 올려다보는 정도까지만
    float m_maxPitch =  1.3f;   // 거의 머리 위(약 75도)까지
    float m_minDistance = 2.0f;
    float m_maxDistance = 20.0f;

    float m_fovY   = DirectX::XM_PIDIV4;
    float m_aspect = 16.0f / 9.0f;
    float m_nearZ  = 0.1f;
    float m_farZ   = 100.0f;

    DirectX::XMFLOAT3   m_position{};
    DirectX::XMFLOAT4X4 m_view{};
    DirectX::XMFLOAT4X4 m_proj{};
};

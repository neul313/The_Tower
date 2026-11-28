#include "Camera.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

void Camera::SetLens(float fovY, float aspect, float nearZ, float farZ)
{
    m_fovY   = fovY;
    m_aspect = aspect;
    m_nearZ  = nearZ;
    m_farZ   = farZ;
}

void Camera::Rotate(float deltaYaw, float deltaPitch)
{
    m_yaw += deltaYaw;
    // 한 바퀴(2pi)를 넘어가면 다시 0~2pi 안으로 (값이 계속 커지는 것 방지)
    // fmod는 음수를 넣으면 음수가 나오므로(-0.5 -> -0.5) 2pi를 더해 양수로 맞춘다.
    m_yaw = std::fmod(m_yaw, XM_2PI);
    if (m_yaw < 0.0f) m_yaw += XM_2PI;

    // 위아래는 제한을 둔다. 90도를 넘으면 화면이 뒤집힌다.
    m_pitch = std::clamp(m_pitch + deltaPitch, m_minPitch, m_maxPitch);
}

void Camera::Zoom(float deltaDistance)
{
    m_distance = std::clamp(m_distance + deltaDistance, m_minDistance, m_maxDistance);
}

void Camera::UpdateMatrices()
{
    // 구면 좌표 -> 목표 기준 카메라 위치
    // 수평 거리 = distance * cos(pitch)
    // 높이      = distance * sin(pitch)
    // yaw = 0일 때 카메라가 목표의 -Z 쪽(뒤)에 있도록 z에 -를 붙인다.
    const float horizontal = m_distance * std::cos(m_pitch);
    const XMFLOAT3 offset(
        horizontal * std::sin(m_yaw),
        m_distance * std::sin(m_pitch),
        -horizontal * std::cos(m_yaw));

    const XMFLOAT3 lookAt(m_target.x, m_target.y + m_targetHeight, m_target.z);
    m_position = XMFLOAT3(lookAt.x + offset.x, lookAt.y + offset.y, lookAt.z + offset.z);

    const XMVECTOR eye = XMLoadFloat3(&m_position);
    const XMVECTOR at  = XMLoadFloat3(&lookAt);
    const XMVECTOR up  = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);

    XMStoreFloat4x4(&m_view, XMMatrixLookAtLH(eye, at, up));
    XMStoreFloat4x4(&m_proj, XMMatrixPerspectiveFovLH(m_fovY, m_aspect, m_nearZ, m_farZ));
}

XMFLOAT3 Camera::GetForwardXZ() const
{
    // 카메라 -> 목표 방향을 바닥에 눕힌 것. yaw만으로 정해진다.
    return XMFLOAT3(-std::sin(m_yaw), 0.0f, std::cos(m_yaw));
}

XMFLOAT3 Camera::GetRightXZ() const
{
    // 앞 방향을 위에서 봤을 때 시계 방향으로 90도 돌린 것
    return XMFLOAT3(std::cos(m_yaw), 0.0f, std::sin(m_yaw));
}

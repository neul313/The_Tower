#pragma once
#include "stdafx.h"
#include <vector>

// 정점 하나: 위치 + 색 + 텍스처 좌표.
// 입력 레이아웃(GameFramework.cpp)과 셰이더 VSInput이 이 순서, 이 바이트 오프셋과 맞아야 한다.
struct Vertex
{
    DirectX::XMFLOAT3 position;   // 오프셋 0  (12바이트)
    DirectX::XMFLOAT4 color;      // 오프셋 12 (16바이트)
    DirectX::XMFLOAT2 uv;         // 오프셋 28 (8바이트)
};

// GPU에 올리기 전, CPU 메모리에 있는 메시 데이터
struct MeshData
{
    std::vector<Vertex>   vertices;
    std::vector<uint32_t> indices;  // 모델은 정점이 65535개를 넘을 수 있어서 32비트

    // 베이스 컬러 텍스처의 파일 이름만 (예: "Color.jpg"). 없으면 빈 문자열.
    // FBX 안에는 만든 사람 컴퓨터의 절대 경로가 들어 있어서 파일 이름만 꺼내 쓴다.
    std::string diffuseTexture;
};

// Assimp로 FBX(또는 OBJ 등)를 읽어 메시 하나로 합친다. 실패하면 예외.
// 지금은 정적 메시만: 노드 변환을 정점에 미리 적용하고 애니메이션은 무시한다. 아직 애니메이션 안배웠으니까~
MeshData LoadModel(const std::string& path);

// 한 변이 2인 색깔 큐브 (모델 파일이 없을 때 대신 사용)
MeshData CreateCube();

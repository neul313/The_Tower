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
//struct MeshData
//{
//    std::vector<Vertex>   vertices;
//    std::vector<uint32_t> indices;  // 모델은 정점이 65535개를 넘을 수 있어서 32비트
//
//    // 베이스 컬러 텍스처의 파일 이름만 (예: "Color.jpg"). 없으면 빈 문자열.
//    // FBX 안에는 만든 사람 컴퓨터의 절대 경로가 들어 있어서 파일 이름만 꺼내 쓴다.
//    std::string diffuseTexture;
//
//    // 정점 위치의 최소/최대 (로딩 후, 정규화했으면 정규화한 뒤의 값)
//    // 배경처럼 크기를 그대로 쓰는 모델을 바닥 높이에 맞출 때 쓴다.
//    DirectX::XMFLOAT3 boundsMin{ 0.0f, 0.0f, 0.0f };
//    DirectX::XMFLOAT3 boundsMax{ 0.0f, 0.0f, 0.0f };
//};

// 12.19추가
// 메시 안의 한 파츠. 인덱스 버퍼의 [indexStart, indexStart + indexCount) 범위를 텍스처 하나로 그린다.
struct SubMesh
{
    std::string name;               // 파츠 이름 (FBX 노드 이름: UpperBody, Shoes ...)
    uint32_t    indexStart = 0;
    uint32_t    indexCount = 0;
    std::string texture;            // 베이스 컬러 파일 이름. 비어 있으면 텍스처 없음
};

//12.25 수정 메시 데이터 
struct MeshData
{
    std::vector<Vertex>   vertices;
    std::vector<uint32_t> indices;
    std::string diffuseTexture;
    std::vector<SubMesh>  subMeshes;    // [추가] 재질별 인덱스 범위와 텍스처
    DirectX::XMFLOAT3 boundsMin{ 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT3 boundsMax{ 0.0f, 0.0f, 0.0f };
};


// Assimp로 FBX(또는 OBJ 등)를 읽어 메시 하나로 합친다. 실패하면 예외.
// 지금은 정적 메시만: 노드 변환을 정점에 미리 적용하고 애니메이션은 무시한다.
//   normalize     : true면 원점 중심, 가장 긴 변 2로 크기를 맞춘다 (캐릭터 확인용).
//                   배경은 false로 원래 크기를 쓰고 transform.scale로 맞춘다.
//   textureFolder : FBX가 가리키는 텍스처 파일이 실제로 이 폴더에 있을 때만 텍스처 모드로 읽는다.
//                   없으면 정점 색을 법선 방향 색으로 칠해서 모양이라도 보이게 한다.
MeshData LoadModel(const std::string& path, bool normalize = true,
                   const std::string& textureFolder = "Assets/");

// 재질에서 베이스 컬러 텍스처의 파일 이름만 찾는다. 없으면 빈 문자열. (Skeleton.cpp도 쓴다)
struct aiScene;

// 12.25추가
std::string FindDiffuseTextureName(const aiScene* scene);
std::string MaterialTextureName(const aiScene* scene, unsigned int materialIndex);   // [추가]
void PrintMaterials(const aiScene* scene, const std::string& path);


std::string FindDiffuseTextureName(const aiScene* scene);

// 12.19 추가 재질 정보
void PrintMaterials(const aiScene* scene, const std::string& path);

// 한 변이 2인 색깔 큐브 (모델 파일이 없을 때 대신 사용)
MeshData CreateCube();


#pragma once
#include "stdafx.h"
#include <string>
#include <vector>
#include "ModelLoader.h"    // SubMesh

// ===========================================================================
// 스켈레탈 애니메이션 1단계: 뼈 계층 읽기
//
//   노드(node) : FBX 안의 모든 변환 단위. 뼈, 메시가 붙은 노드, 빈 노드(Armature 등)가 모두 노드다.
//                부모-자식 트리로 연결되어 있고, 부모가 움직이면 자식도 따라 움직인다.
//   뼈(bone)   : 노드 중 "정점이 붙어 있는" 것. 뼈마다 오프셋 행렬이 있다.
//   팔레트     : 뼈마다 하나씩 있는 최종 행렬 배열. GPU 정점 셰이더가 이걸로 정점을 옮긴다.
//
//   최종 행렬(뼈 b) = 오프셋[b] x 루트까지의 변환[b의 노드] x 루트 보정
//     - 오프셋     : 기본 자세(T포즈)의 정점을 "그 뼈 기준 좌표"로 되돌리는 행렬
//     - 루트까지   : 지금 자세에서 그 뼈가 모델 전체 기준으로 어디 있는지 (부모부터 차례로 곱함)
//     - 루트 보정  : 루트 노드 변환의 역행렬 + 크기 맞추기(정규화)
//   기본 자세를 넣으면 오프셋 x 루트까지 = 단위 행렬이 되어, 모델이 원래 모양 그대로 나온다.
//
//   행렬 규칙: DirectXMath(행 벡터)라서 왼쪽부터 먼저 적용된다. Assimp 행렬은 전치해서 읽는다.
// ===========================================================================

// 스킨 메시용 정점. 입력 레이아웃(GameFramework.cpp)과 셰이더 VSSkinnedInput이 이 순서와 맞아야 한다.
struct SkinnedVertex
{
    DirectX::XMFLOAT3 position;         // 오프셋  0 (12바이트)
    DirectX::XMFLOAT4 color;            // 오프셋 12 (16바이트)
    DirectX::XMFLOAT2 uv;               // 오프셋 28 ( 8바이트)
    uint8_t           boneIndices[4];   // 오프셋 36 ( 4바이트) 이 정점을 움직이는 뼈 번호 최대 4개
    float             boneWeights[4];   // 오프셋 40 (16바이트) 각 뼈의 영향 정도. 합 = 1
};
static_assert(sizeof(SkinnedVertex) == 56, "SkinnedVertex layout must match the input layout");

struct SkeletonNode
{
    std::string        name;
    int                parent = -1;     // 부모 노드 번호. 루트는 -1. 항상 자기보다 앞 번호다 (앞에서부터 계산 가능)
    DirectX::XMFLOAT4X4 bindLocal;      // 부모 기준 기본 자세 변환 (파일에 저장된 값)
    bool               isBone = false;  // 정점이 붙어 있는 노드인가 (계층 출력용)
};

class Skeleton
{
public:
    static constexpr UINT kMaxBones = 128;      // 셰이더 gBones 배열 크기와 같아야 한다

    std::vector<SkeletonNode>        nodes;         // 부모가 항상 앞에 오는 순서
    std::vector<DirectX::XMFLOAT4X4> boneOffsets;   // 뼈마다 오프셋 행렬
    std::vector<int>                 boneNodes;     // 뼈 번호 -> 노드 번호
    DirectX::XMFLOAT4X4              rootFix;       // 루트 보정 (루트 역행렬 x 크기 맞추기)
    std::vector<DirectX::XMFLOAT4X4> bindPalette;   // 기본 자세일 때의 팔레트 (미리 계산)

    UINT BoneCount() const { return static_cast<UINT>(boneOffsets.size()); }

    // 이름에 part가 들어간 첫 노드 번호. 없으면 -1. (예: "Spine" -> "mixamorig:Spine")
    int FindNode(const std::string& part) const;

    // 모든 노드의 기본 자세 로컬 변환을 out에 복사한다. 애니메이션은 이걸 바꿔서 넣는다.
    void GetBindLocals(std::vector<DirectX::XMFLOAT4X4>& out) const;

    // 노드별 로컬 변환(locals) -> 뼈별 최종 행렬(outPalette). 매 프레임 애니메이션이 부를 함수.
    void ComputePalette(const std::vector<DirectX::XMFLOAT4X4>& locals,
                        std::vector<DirectX::XMFLOAT4X4>& outPalette) const;

    // 출력 창에 계층을 들여쓰기 트리로 찍는다. 정점이 붙은 뼈는 [bone n]으로 표시.
    void PrintHierarchy() const;
};

struct SkinnedMeshData
{
    std::vector<SkinnedVertex> vertices;
    std::vector<uint32_t>      indices;
    std::string                diffuseTexture;
    std::vector<SubMesh>       subMeshes;       // [12.19 추가] 파츠별 인덱스 범위와 텍스처
    Skeleton                   skeleton;
};

// 뼈 정보까지 포함해서 모델을 읽는다. 실패하면 예외.
//   normalize : true면 기본 자세 기준으로 원점 중심, 가장 긴 변 2로 맞춘다. (정점은 그대로 두고 루트 보정에 넣는다)
//   뼈가 없는 메시(소품 등)는 자기 노드에 통째로 붙여서, 노드가 움직이면 같이 움직이게 한다.
//SkinnedMeshData LoadSkinnedModel(const std::string& path, bool normalize = true,
//                                 const std::string& textureFolder = "Assets/");

// 12,19 변경. 
SkinnedMeshData LoadSkinnedModel(const std::string& path, bool normalize = true,
    const std::string& textureFolder = "Assets/",
    const std::string& textureOverride = "");
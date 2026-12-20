#pragma once
#include "stdafx.h"
#include "ModelLoader.h"
#include "Skeleton.h"

// 12.19 추가 GPU 쪽 파츠: 인덱스 범위 + 텍스처 칸
struct GpuSubMesh
{
    UINT indexStart = 0;
    UINT indexCount = 0;
    int  textureSlot = -1;      // -1이면 GameObject::textureIndex를 쓴다 (큐브, 배경 등)
};


// GPU에 올라간 메시 하나 (정점 버퍼 + 인덱스 버퍼).
// 원래 GameFramework 멤버였던 m_vertexBuffer, m_indexBuffer ... 를 클래스로 묶었다.
// 같은 Mesh를 여러 GameObject가 가리키면 버퍼 하나로 여러 번 그린다. (몬스터 10마리 = 메시 1개)
//
// [주의] Mesh를 해제(delete, unique_ptr reset 등)하기 전에 반드시 WaitForGpu()를 먼저 부를 것.
//   프레임 리소스 때문에 GPU는 CPU보다 최대 2프레임 늦게 따라온다.
//   CPU에서 이미 안 쓰는 메시라도 GPU는 아직 그 정점 버퍼로 그리는 중일 수 있다.
//   예) 층이 바뀔 때 그 층 전용 메시를 내리는 경우
//   (텍스처도 똑같다. GameObject는 CPU 데이터라서 Destroy()는 그냥 써도 된다)
class Mesh
{
public:
    // 명령 리스트가 열린 상태에서 호출. 실행이 끝나면 ReleaseUploadBuffers()로 업로드 버퍼를 놓는다.
    void Create(ID3D12Device* device, ID3D12GraphicsCommandList* commandList, const MeshData& data);
    // 스킨 메시(뼈가 있는 정점). 그릴 때 스킨 전용 PSO와 뼈 팔레트가 필요하다.
    void CreateSkinned(ID3D12Device* device, ID3D12GraphicsCommandList* commandList, const SkinnedMeshData& data);
    void ReleaseUploadBuffers();

    // 정점/인덱스 버퍼를 연결하고 그린다. (루트 시그니처, PSO, 상수 버퍼는 미리 설정돼 있어야 함)
    void Draw(ID3D12GraphicsCommandList* commandList) const;

    UINT GetIndexCount() const { return m_indexCount; }
    bool IsSkinned() const     { return m_skinned; }

    // 12. 19 추가 - 메시 첵스쳐 읽기위해서 
    void Bind(ID3D12GraphicsCommandList* commandList) const;                  // 정점/인덱스 버퍼 연결
    void DrawSubMesh(ID3D12GraphicsCommandList* commandList, size_t i) const;  // 파츠 하나 그리기

    size_t            GetSubMeshCount() const { return m_subMeshes.size(); }
    const GpuSubMesh& GetSubMesh(size_t i) const { return m_subMeshes[i]; }
    void SetSubMeshTexture(size_t i, int slot) { if (i < m_subMeshes.size()) m_subMeshes[i].textureSlot = slot; }

private:
    // 정점 형식과 상관없는 공통 부분: 버퍼 두 개를 만들고 뷰를 채운다.
    void CreateBuffers(ID3D12Device* device, ID3D12GraphicsCommandList* commandList,
                       const void* vertexData, UINT vertexBytes, UINT vertexStride,
                       const std::vector<uint32_t>& indices);

    ComPtr<ID3D12Resource>   m_vertexBuffer;
    ComPtr<ID3D12Resource>   m_indexBuffer;
    ComPtr<ID3D12Resource>   m_vertexUpload;
    ComPtr<ID3D12Resource>   m_indexUpload;
    D3D12_VERTEX_BUFFER_VIEW m_vertexBufferView{};
    D3D12_INDEX_BUFFER_VIEW  m_indexBufferView{};
    UINT m_indexCount = 0;
    bool m_skinned    = false;
    // 12. 19 추가
    std::vector<GpuSubMesh> m_subMeshes;
};

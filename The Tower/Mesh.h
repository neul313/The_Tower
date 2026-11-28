#pragma once
#include "stdafx.h"
#include "ModelLoader.h"

// GPU에 올라간 메시 하나 (정점 버퍼 + 인덱스 버퍼).
// 원래 GameFramework 멤버였던 m_vertexBuffer, m_indexBuffer ... 를 클래스로 묶었다.
// 같은 Mesh를 여러 GameObject가 가리키면 버퍼 하나로 여러 번 그린다. (몬스터 10마리 = 메시 1개)

// ---------------------------------------------------------------------------
// !! 주의할 점 !!
//  프레임 리소스(3벌) 때문에 CPU는 GPU보다 최대 2프레임 앞서 간다. (수직동기화와는 무관)
//  CPU에서 안 쓰게 된 메시, 텍스처라도 GPU는 아직 그리는 중일 수 있으므로
//  해제하기 전에 반드시 WaitForGpu()를 먼저 부른다.
//  예) 층이 바뀔 때 그 층 전용 리소스를 내리는 경우
// ----------------------------------------------------------------------------


class Mesh
{
public:
    // 명령 리스트가 열린 상태에서 호출. 실행이 끝나면 ReleaseUploadBuffers()로 업로드 버퍼를 놓는다.
    void Create(ID3D12Device* device, ID3D12GraphicsCommandList* commandList, const MeshData& data);
    void ReleaseUploadBuffers();

    // 정점/인덱스 버퍼를 연결하고 그린다. (루트 시그니처, PSO, 상수 버퍼는 미리 설정돼 있어야 함)
    void Draw(ID3D12GraphicsCommandList* commandList) const;

    UINT GetIndexCount() const { return m_indexCount; }

private:
    ComPtr<ID3D12Resource>   m_vertexBuffer;
    ComPtr<ID3D12Resource>   m_indexBuffer;
    ComPtr<ID3D12Resource>   m_vertexUpload;
    ComPtr<ID3D12Resource>   m_indexUpload;
    D3D12_VERTEX_BUFFER_VIEW m_vertexBufferView{};
    D3D12_INDEX_BUFFER_VIEW  m_indexBufferView{};
    UINT m_indexCount = 0;
};

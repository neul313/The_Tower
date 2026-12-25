#include "Mesh.h"
#include "D3DUtil.h"

// 12.19 변경 
void Mesh::Create(ID3D12Device* device, ID3D12GraphicsCommandList* commandList, const MeshData& data)
{
    m_skinned = false;
    CreateBuffers(device, commandList, data.vertices.data(),
        static_cast<UINT>(data.vertices.size() * sizeof(Vertex)), sizeof(Vertex), data.indices);
   // m_subMeshes = { GpuSubMesh{ 0, m_indexCount, -1 } };   // 정적 메시는 아직 통째로 하나

    //12.25추가
    m_subMeshes.clear();
    for (const SubMesh& s : data.subMeshes)
        m_subMeshes.push_back({ s.indexStart, s.indexCount, -1 });
    if (m_subMeshes.empty())                            // 큐브처럼 파츠 정보가 없으면 통째로 하나
        m_subMeshes.push_back({ 0, m_indexCount, -1 });
}

void Mesh::CreateSkinned(ID3D12Device* device, ID3D12GraphicsCommandList* commandList, const SkinnedMeshData& data)
{
    m_skinned = true;
    CreateBuffers(device, commandList, data.vertices.data(),
        static_cast<UINT>(data.vertices.size() * sizeof(SkinnedVertex)), sizeof(SkinnedVertex), data.indices);

    m_subMeshes.clear();
    for (const SubMesh& s : data.subMeshes)
        m_subMeshes.push_back({ s.indexStart, s.indexCount, -1 });
    if (m_subMeshes.empty())
        m_subMeshes.push_back({ 0, m_indexCount, -1 });
}
// ================================================

void Mesh::CreateBuffers(ID3D12Device* device, ID3D12GraphicsCommandList* commandList,
                         const void* vertexData, UINT vertexBytes, UINT vertexStride,
                         const std::vector<uint32_t>& indices)
{
    const UINT indexBytes = static_cast<UINT>(indices.size() * sizeof(uint32_t));

    m_vertexBuffer = CreateDefaultBuffer(device, commandList, vertexData, vertexBytes,
        D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, m_vertexUpload);
    m_indexBuffer  = CreateDefaultBuffer(device, commandList, indices.data(), indexBytes,
        D3D12_RESOURCE_STATE_INDEX_BUFFER, m_indexUpload);

    // 뷰: GPU 주소 + 전체 크기 + 원소 하나의 크기(또는 포맷)
    m_vertexBufferView.BufferLocation = m_vertexBuffer->GetGPUVirtualAddress();
    m_vertexBufferView.SizeInBytes    = vertexBytes;
    m_vertexBufferView.StrideInBytes  = vertexStride;

    m_indexBufferView.BufferLocation = m_indexBuffer->GetGPUVirtualAddress();
    m_indexBufferView.SizeInBytes    = indexBytes;
    m_indexBufferView.Format         = DXGI_FORMAT_R32_UINT;    // uint32_t 인덱스

    m_indexCount = static_cast<UINT>(indices.size());
}

void Mesh::ReleaseUploadBuffers()
{
    m_vertexUpload.Reset();
    m_indexUpload.Reset();
}

//void Mesh::Draw(ID3D12GraphicsCommandList* commandList) const
//{
//    commandList->IASetVertexBuffers(0, 1, &m_vertexBufferView);
//    commandList->IASetIndexBuffer(&m_indexBufferView);
//    commandList->DrawIndexedInstanced(m_indexCount, 1, 0, 0, 0);
//}

void Mesh::Bind(ID3D12GraphicsCommandList* commandList) const
{
    commandList->IASetVertexBuffers(0, 1, &m_vertexBufferView);
    commandList->IASetIndexBuffer(&m_indexBufferView);
}

void Mesh::DrawSubMesh(ID3D12GraphicsCommandList* commandList, size_t i) const
{
    const GpuSubMesh& s = m_subMeshes[i];
    commandList->DrawIndexedInstanced(s.indexCount, 1, s.indexStart, 0, 0);
}

void Mesh::Draw(ID3D12GraphicsCommandList* commandList) const
{
    Bind(commandList);
    for (size_t i = 0; i < m_subMeshes.size(); ++i)
        DrawSubMesh(commandList, i);
}
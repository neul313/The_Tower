#pragma once
#include "stdafx.h"

// 여러 파일(GameFramework, Mesh 등)에서 같이 쓰는 D3D12 도우미 함수들.
// 원래 GameFramework.cpp 안에 static으로 있던 것을 꺼내 왔다.

inline D3D12_RESOURCE_BARRIER TransitionBarrier(
    ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags                  = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource   = resource;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter  = after;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    return barrier;
}

inline D3D12_RESOURCE_DESC BufferDesc(UINT64 size)
{
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension        = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width            = size;
    desc.Height           = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels        = 1;
    desc.Format           = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.Layout           = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;    // 버퍼는 항상 ROW_MAJOR
    desc.Flags            = D3D12_RESOURCE_FLAG_NONE;
    return desc;
}

inline D3D12_HEAP_PROPERTIES HeapProps(D3D12_HEAP_TYPE type)
{
    D3D12_HEAP_PROPERTIES props{};
    props.Type = type;
    return props;
}

// 상수 버퍼 크기는 256바이트의 배수여야 한다. (예: 64 -> 256, 300 -> 512)
constexpr UINT64 AlignConstantBufferSize(UINT64 size)
{
    return (size + 255) & ~255ull;
}

// 기본 힙(GPU 메모리)에 버퍼를 만들고 업로드 힙을 거쳐 data를 복사한다.
// 명령 리스트가 열린 상태에서 호출하고, 명령이 실행될 때까지 uploadBuffer를 해제하면 안 된다.
inline ComPtr<ID3D12Resource> CreateDefaultBuffer(
    ID3D12Device* device, ID3D12GraphicsCommandList* commandList,
    const void* data, UINT64 size, D3D12_RESOURCE_STATES finalState,
    ComPtr<ID3D12Resource>& uploadBuffer)
{
    D3D12_HEAP_PROPERTIES defaultHeap = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
    D3D12_HEAP_PROPERTIES uploadHeap  = HeapProps(D3D12_HEAP_TYPE_UPLOAD);
    D3D12_RESOURCE_DESC   desc        = BufferDesc(size);

    // GPU 전용 메모리 (CPU가 직접 쓸 수 없다)
    ComPtr<ID3D12Resource> buffer;
    ThrowIfFailed(device->CreateCommittedResource(
        &defaultHeap, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&buffer)));

    // CPU가 쓸 수 있는 중간 메모리
    ThrowIfFailed(device->CreateCommittedResource(
        &uploadHeap, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&uploadBuffer)));

    void* mapped = nullptr;
    D3D12_RANGE noRead{ 0, 0 };
    ThrowIfFailed(uploadBuffer->Map(0, &noRead, &mapped));
    std::memcpy(mapped, data, static_cast<size_t>(size));
    uploadBuffer->Unmap(0, nullptr);

    // 복사 명령 기록: COMMON -> COPY_DEST -> 복사 -> 최종 상태
    D3D12_RESOURCE_BARRIER toCopy = TransitionBarrier(
        buffer.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    commandList->ResourceBarrier(1, &toCopy);

    commandList->CopyBufferRegion(buffer.Get(), 0, uploadBuffer.Get(), 0, size);

    D3D12_RESOURCE_BARRIER toFinal = TransitionBarrier(
        buffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST, finalState);
    commandList->ResourceBarrier(1, &toFinal);

    return buffer;
}

#pragma once
// 프로젝트 전체에서 공통으로 쓰는 헤더 모음

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wrl/client.h>     // ComPtr

#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <DirectXMath.h>

#include <chrono>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <string>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")

using Microsoft::WRL::ComPtr;

// D3D 함수가 실패하면 HRESULT 값을 담아 예외를 던진다.
inline void ThrowIfFailed(HRESULT hr)
{
    if (FAILED(hr))
    {
        char msg[64];
        sprintf_s(msg, "HRESULT failed: 0x%08X", static_cast<unsigned>(hr));
        throw std::runtime_error(msg);
    }
}

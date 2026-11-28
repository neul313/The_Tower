#pragma once
#include "stdafx.h"
#include <vector>

// CPU 메모리에 풀어 놓은 이미지. 픽셀 하나 = R, G, B, A 각 1바이트.
struct ImageData
{
    UINT width  = 0;
    UINT height = 0;
    std::vector<uint8_t> pixels;    // width * height * 4 바이트
};

// WIC(Windows Imaging Component)로 jpg, png, bmp 등을 읽어 RGBA 8비트로 바꾼다.
// Windows에 기본으로 들어 있어서 따로 라이브러리를 설치할 필요가 없다. 실패하면 예외.
ImageData LoadImageRGBA(const std::wstring& path);

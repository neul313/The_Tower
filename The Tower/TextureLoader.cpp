#include "TextureLoader.h"

#include <objbase.h>
#include <wincodec.h>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

ImageData LoadImageRGBA(const std::wstring& path)
{
    // WIC는 COM 객체라서 먼저 COM을 초기화해야 한다.
    // 이미 초기화되어 있으면 S_FALSE나 RPC_E_CHANGED_MODE가 오는데 그대로 써도 된다.
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) ThrowIfFailed(hr);

    ComPtr<IWICImagingFactory> factory;
    ThrowIfFailed(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&factory)));

    // 1) 파일 열기 -> 첫 번째 프레임(일반 이미지는 프레임이 하나뿐)
    ComPtr<IWICBitmapDecoder> decoder;
    hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                            WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr))
        throw std::runtime_error("Cannot open texture file (check Assets folder)");

    ComPtr<IWICBitmapFrameDecode> frame;
    ThrowIfFailed(decoder->GetFrame(0, &frame));

    // 2) 원본이 jpg(RGB 24비트)든 png든 상관없이 RGBA 32비트로 변환
    //    -> GPU 텍스처 포맷 DXGI_FORMAT_R8G8B8A8_UNORM과 바이트 순서가 같다.
    ComPtr<IWICFormatConverter> converter;
    ThrowIfFailed(factory->CreateFormatConverter(&converter));
    ThrowIfFailed(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA,
                                        WICBitmapDitherTypeNone, nullptr, 0.0,
                                        WICBitmapPaletteTypeCustom));

    // 3) 픽셀을 CPU 메모리로 복사
    ImageData image;
    ThrowIfFailed(converter->GetSize(&image.width, &image.height));

    const UINT stride = image.width * 4;    // 한 줄의 바이트 수
    image.pixels.resize(static_cast<size_t>(stride) * image.height);
    ThrowIfFailed(converter->CopyPixels(nullptr, stride,
                                        static_cast<UINT>(image.pixels.size()), image.pixels.data()));
    return image;
}

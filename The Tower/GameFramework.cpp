#include "GameFramework.h"
#include "D3DUtil.h"
#include "TitleScene.h"

#include <algorithm>

using namespace DirectX;

// ===========================================================================
// 공용 도우미 (TransitionBarrier 등은 D3DUtil.h로 옮겼다)
// ===========================================================================
// 실행 중에 .hlsl 파일을 읽어 컴파일한다. 오류가 있으면 컴파일러 메시지를 예외로 던진다.
static ComPtr<ID3DBlob> CompileShader(const wchar_t* file, const char* entry, const char* target)
{
    UINT flags = 0;
#if defined(_DEBUG)
    flags = D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#endif
    ComPtr<ID3DBlob> code, errors;
    HRESULT hr = D3DCompileFromFile(file, nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
                                    entry, target, flags, 0, &code, &errors);
    if (FAILED(hr))
    {
        if (errors)
            throw std::runtime_error(std::string(
                static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize()));
        if (hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND))
            throw std::runtime_error("Cannot find Shaders.hlsl (check the working directory)");
        ThrowIfFailed(hr);
    }
    return code;
}

// ===========================================================================
// 초기화 / 종료
// ===========================================================================
void GameFramework::Initialize(HWND hWnd, UINT width, UINT height)
{
    m_hWnd   = hWnd;
    m_width  = width;
    m_height = height;

    // 1단계: 기본 골격
    CreateDevice();
    CreateCommandObjects();
    CreateSwapChain();
    CreateDescriptorHeaps();
    CreateRenderTargetViews();
    CreateDepthStencil();
    UpdateViewport();

    // 2단계: 파이프라인과 리소스
    BuildRootSignature();
    BuildPipelineState();
    BuildConstantBuffers();

    // 정점/인덱스 버퍼, 텍스처 복사는 GPU 명령이므로 명령 리스트를 열고 기록한 뒤 실행한다.
    // 초기화 업로드는 0번 프레임 할당자를 빌려 쓴다. (WaitForGpu로 끝까지 기다리니 안전)
    ThrowIfFailed(m_frames[0].commandAllocator->Reset());
    ThrowIfFailed(m_commandList->Reset(m_frames[0].commandAllocator.Get(), nullptr));
    BuildMeshes();
    BuildTexture("", 0);                        // 0번 = 1x1 흰색 (큐브, 바닥용)
    m_hasCharacterTexture = BuildTexture("character_Color.jpg", 1);   // 1번 = 캐릭터 (Assets 폴더 기준 파일 이름만)
    m_hasTitleTexture     = BuildTexture("title.png", 2);             // 2번 = 타이틀 그림
    m_hasCourtyardTexture = BuildTexture(m_courtyardTextureName, 3);  // 3번 = 배경 (FBX가 가리키는 이름)
    ThrowIfFailed(m_commandList->Close());
    ID3D12CommandList* lists[] = { m_commandList.Get() };
    m_commandQueue->ExecuteCommandLists(1, lists);
    WaitForGpu();

    // 복사가 끝났으니 업로드 버퍼는 더 필요 없다.
    m_cubeMesh->ReleaseUploadBuffers();
    if (m_characterMesh) m_characterMesh->ReleaseUploadBuffers();
    if (m_courtyardMesh) m_courtyardMesh->ReleaseUploadBuffers();
    for (auto& upload : m_textureUploads) upload.Reset();

    // 카메라: 시야각 45도, 화면 비율은 창 크기에서
    m_camera.SetLens(XM_PIDIV4, static_cast<float>(m_width) / static_cast<float>(m_height), 0.1f, 500.0f);   // 배경이 커서 먼 쪽을 500까지
    m_camera.SetTargetHeight(0.3f);                     // 모델 중심보다 조금 위(가슴 쪽)를 본다

    // 장면: 리소스를 넘겨주고 타이틀부터 시작
    SceneAssets assets;
    assets.cubeMesh           = m_cubeMesh.get();
    assets.characterMesh      = m_characterMesh.get();
    assets.characterSkeleton  = m_characterSkeleton.get();
    assets.characterTexture   = (m_characterMesh && m_hasCharacterTexture) ? 1 : 0;
    assets.titleTexture       = m_hasTitleTexture ? 2 : -1;
    assets.courtyardMesh      = m_courtyardMesh.get();
    assets.courtyardTexture   = m_hasCourtyardTexture ? 3 : 0;
    assets.courtyardMinY      = m_courtyardMinY;
    assets.characterYawOffset = XM_PI;      // 이 모델은 -Z를 보고 있어서 180도 돌려 준다
    m_sceneManager.Initialize(&m_camera, assets);
    m_sceneManager.ChangeScene(std::make_unique<TitleScene>());

    m_timer.Reset();    // 초기화(모델 로딩)에 걸린 시간이 첫 dt에 섞이지 않게 맨 마지막에
}

// ---------------------------------------------------------------------------
// 창 활성/비활성: 다른 창을 보고 있는 동안은 게임 시간을 멈춘다.
// ---------------------------------------------------------------------------
void GameFramework::OnActivate(bool active)
{
    if (active) m_timer.Start();
    else        m_timer.Stop();
}

void GameFramework::Shutdown()
{
    // GPU가 아직 쓰고 있는 자원을 해제하지 않도록 끝날 때까지 기다린다.
    if (m_commandQueue && m_fence) WaitForGpu();
    m_sceneManager.Shutdown();
    if (m_fenceEvent) { CloseHandle(m_fenceEvent); m_fenceEvent = nullptr; }
}

// ---------------------------------------------------------------------------
// 1) 디바이스: 디버그 레이어 -> 팩토리 -> 그래픽카드 선택 -> 디바이스 생성
// ---------------------------------------------------------------------------
void GameFramework::CreateDevice()
{
    UINT factoryFlags = 0;
#if defined(_DEBUG)
    ComPtr<ID3D12Debug> debug;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))))
    {
        debug->EnableDebugLayer();      // 잘못된 API 사용을 출력 창에 알려준다
        factoryFlags |= DXGI_CREATE_FACTORY_DEBUG;
    }
#endif
    ThrowIfFailed(CreateDXGIFactory2(factoryFlags, IID_PPV_ARGS(&m_factory)));

    // 소프트웨어 어댑터를 건너뛰고 D3D12를 지원하는 첫 그래픽카드를 고른다.
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; m_factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i)
    {
        DXGI_ADAPTER_DESC1 desc;
        adapter->GetDesc1(&desc);
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;

        if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&m_device))))
            break;
    }

    // 실패하면 WARP(소프트웨어 렌더러)로 대체
    if (!m_device)
    {
        ComPtr<IDXGIAdapter> warp;
        ThrowIfFailed(m_factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
        ThrowIfFailed(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&m_device)));
    }

    ThrowIfFailed(m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence)));
    m_fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    if (!m_fenceEvent) ThrowIfFailed(HRESULT_FROM_WIN32(GetLastError()));
}

// ---------------------------------------------------------------------------
// 2) 명령 큐 / 명령 할당자 / 명령 리스트
// ---------------------------------------------------------------------------
void GameFramework::CreateCommandObjects()
{
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type  = D3D12_COMMAND_LIST_TYPE_DIRECT;
    queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    ThrowIfFailed(m_device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_commandQueue)));

    // 할당자는 프레임마다 하나. GPU가 실행 중인 명령의 메모리를 다음 프레임이 덮어쓰지 않게.
    for (FrameResource& frame : m_frames)
    {
        ThrowIfFailed(m_device->CreateCommandAllocator(
            D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&frame.commandAllocator)));
    }

    // 명령 리스트는 하나로 충분하다. 제출(ExecuteCommandLists)하고 나면 바로 Reset해서 다시 쓸 수 있다.
    ThrowIfFailed(m_device->CreateCommandList(
        0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_frames[0].commandAllocator.Get(), nullptr,
        IID_PPV_ARGS(&m_commandList)));

    // 생성 직후에는 기록 상태이므로 닫아 둔다. (사용할 때 Reset으로 다시 연다)
    ThrowIfFailed(m_commandList->Close());
}

// ---------------------------------------------------------------------------
// 3) 스왑체인: 후면 버퍼 2개, FLIP_DISCARD
// ---------------------------------------------------------------------------
void GameFramework::CreateSwapChain()
{
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width            = m_width;
    desc.Height           = m_height;
    desc.Format           = kBackBufferFormat;
    desc.SampleDesc.Count = 1;                          // FLIP 모델은 MSAA 스왑체인 불가
    desc.BufferUsage      = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount      = kBackBufferCount;
    desc.SwapEffect       = DXGI_SWAP_EFFECT_FLIP_DISCARD;

    ComPtr<IDXGISwapChain1> swapChain1;
    // D3D12에서는 디바이스가 아니라 명령 큐를 넘긴다.
    ThrowIfFailed(m_factory->CreateSwapChainForHwnd(
        m_commandQueue.Get(), m_hWnd, &desc, nullptr, nullptr, &swapChain1));
    ThrowIfFailed(m_factory->MakeWindowAssociation(m_hWnd, DXGI_MWA_NO_ALT_ENTER));
    ThrowIfFailed(swapChain1.As(&m_swapChain));

    m_backBufferIndex = m_swapChain->GetCurrentBackBufferIndex();
}

// ---------------------------------------------------------------------------
// 4) 디스크립터 힙: RTV(후면 버퍼 수만큼), DSV(1개), SRV(텍스처 kTextureSlots개)
// ---------------------------------------------------------------------------
void GameFramework::CreateDescriptorHeaps()
{
    D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
    rtvDesc.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvDesc.NumDescriptors = kBackBufferCount;
    rtvDesc.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    ThrowIfFailed(m_device->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(&m_rtvHeap)));

    D3D12_DESCRIPTOR_HEAP_DESC dsvDesc{};
    dsvDesc.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    dsvDesc.NumDescriptors = 1;
    dsvDesc.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    ThrowIfFailed(m_device->CreateDescriptorHeap(&dsvDesc, IID_PPV_ARGS(&m_dsvHeap)));

    // 텍스처 SRV용 힙. 셰이더가 읽어야 하므로 SHADER_VISIBLE이어야 한다.
    // (RTV, DSV 힙은 셰이더가 안 보니까 NONE이었다)
    D3D12_DESCRIPTOR_HEAP_DESC srvDesc{};
    srvDesc.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    srvDesc.NumDescriptors = kTextureSlots;
    srvDesc.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ThrowIfFailed(m_device->CreateDescriptorHeap(&srvDesc, IID_PPV_ARGS(&m_srvHeap)));

    // 디스크립터 하나의 크기는 그래픽카드마다 다르므로 반드시 물어봐야 한다.
    m_rtvDescriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    m_srvDescriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
}

void GameFramework::CreateRenderTargetViews()
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
    for (UINT i = 0; i < kBackBufferCount; ++i)
    {
        ThrowIfFailed(m_swapChain->GetBuffer(i, IID_PPV_ARGS(&m_backBuffers[i])));
        m_device->CreateRenderTargetView(m_backBuffers[i].Get(), nullptr, handle);
        handle.ptr += m_rtvDescriptorSize;
    }
}

// ---------------------------------------------------------------------------
// 5) 깊이-스텐실 버퍼
// ---------------------------------------------------------------------------
void GameFramework::CreateDepthStencil()
{
    D3D12_HEAP_PROPERTIES heapProps = HeapProps(D3D12_HEAP_TYPE_DEFAULT);

    D3D12_RESOURCE_DESC desc{};
    desc.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width            = m_width;
    desc.Height           = m_height;
    desc.DepthOrArraySize = 1;
    desc.MipLevels        = 1;
    desc.Format           = kDepthFormat;
    desc.SampleDesc.Count = 1;
    desc.Layout           = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    desc.Flags            = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    D3D12_CLEAR_VALUE clearValue{};
    clearValue.Format               = kDepthFormat;
    clearValue.DepthStencil.Depth   = 1.0f;
    clearValue.DepthStencil.Stencil = 0;

    ThrowIfFailed(m_device->CreateCommittedResource(
        &heapProps, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_DEPTH_WRITE, &clearValue,
        IID_PPV_ARGS(&m_depthStencil)));

    m_device->CreateDepthStencilView(
        m_depthStencil.Get(), nullptr, m_dsvHeap->GetCPUDescriptorHandleForHeapStart());
}

void GameFramework::UpdateViewport()
{
    m_viewport    = { 0.0f, 0.0f, static_cast<float>(m_width), static_cast<float>(m_height), 0.0f, 1.0f };
    m_scissorRect = { 0, 0, static_cast<LONG>(m_width), static_cast<LONG>(m_height) };
}

// ===========================================================================
// 창 크기 변경
// ===========================================================================
void GameFramework::RequestResize(UINT width, UINT height)
{
    // 최소화(0x0)나 초기화 전의 WM_SIZE는 무시한다.
    if (!m_swapChain || width == 0 || height == 0) return;
    m_resizePending = true;
    m_pendingWidth  = width;
    m_pendingHeight = height;
}

void GameFramework::Resize(UINT width, UINT height)
{
    if (width == m_width && height == m_height) return;

    // GPU가 아직 후면 버퍼를 쓰고 있을 수 있으므로 먼저 기다린다.
    WaitForGpu();

    // ResizeBuffers 전에 후면 버퍼 참조를 모두 놓아야 한다. (안 놓으면 실패)
    for (auto& buffer : m_backBuffers) buffer.Reset();
    m_depthStencil.Reset();

    ThrowIfFailed(m_swapChain->ResizeBuffers(
        kBackBufferCount, width, height, DXGI_FORMAT_UNKNOWN, 0));   // UNKNOWN = 기존 포맷 유지
    m_backBufferIndex = m_swapChain->GetCurrentBackBufferIndex();

    m_width  = width;
    m_height = height;

    CreateRenderTargetViews();      // 힙은 그대로 두고 같은 자리에 뷰만 다시 만든다
    CreateDepthStencil();
    UpdateViewport();
}

// ===========================================================================
// 2단계: 파이프라인과 리소스
// ===========================================================================

// ---------------------------------------------------------------------------
// 6) 루트 시그니처: 셰이더가 어떤 자원을 받는지 정의한다.
//    0번 파라미터 = 정점 셰이더의 b0 오브젝트 상수 버퍼(루트 CBV) - 물체마다 바뀜
//    1번 파라미터 = 픽셀 셰이더의 t0 텍스처(디스크립터 테이블)      - 물체마다 바뀜
//    2번 파라미터 = 정점 셰이더의 b1 패스 상수 버퍼(루트 CBV)     - 프레임당 한 번
//    정적 샘플러 s0 = 선형 필터, 반복(WRAP)
// ---------------------------------------------------------------------------
void GameFramework::BuildRootSignature()
{
    D3D12_ROOT_PARAMETER params[4]{};

    // 0: 오브젝트 상수 버퍼
    params[0].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[0].Descriptor.ShaderRegister = 0;    // register(b0)
    params[0].Descriptor.RegisterSpace  = 0;
    params[0].ShaderVisibility          = D3D12_SHADER_VISIBILITY_VERTEX;

    // 1: 텍스처. SRV는 루트에 직접 못 넣어서 "SRV 힙의 몇 번째부터 몇 개"를 가리키는 테이블로 넘긴다.
    D3D12_DESCRIPTOR_RANGE srvRange{};
    srvRange.RangeType                         = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srvRange.NumDescriptors                    = 1;
    srvRange.BaseShaderRegister                = 0;    // register(t0)
    srvRange.RegisterSpace                     = 0;
    srvRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    params[1].ParameterType                       = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges   = &srvRange;
    params[1].ShaderVisibility                    = D3D12_SHADER_VISIBILITY_PIXEL;

    // 2: 패스 상수 버퍼. 나중에 조명을 넣으면 픽셀 셰이더도 읽어야 하니 ALL로 바꾼다.
    params[2].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[2].Descriptor.ShaderRegister = 1;    // register(b1)
    params[2].Descriptor.RegisterSpace  = 0;
    params[2].ShaderVisibility          = D3D12_SHADER_VISIBILITY_VERTEX;

    // 3: 뼈 팔레트 (스킨 메시만 쓴다). 스킨 오브젝트마다 다른 칸을 가리킨다.
    params[3].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[3].Descriptor.ShaderRegister = 2;    // register(b2)
    params[3].Descriptor.RegisterSpace  = 0;
    params[3].ShaderVisibility          = D3D12_SHADER_VISIBILITY_VERTEX;

    // 샘플러: 텍스처를 어떻게 읽을지. 바뀔 일이 없어서 루트 시그니처에 고정해 둔다.
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter           = D3D12_FILTER_MIN_MAG_MIP_LINEAR;    // 픽셀 사이를 부드럽게 보간
    sampler.AddressU         = D3D12_TEXTURE_ADDRESS_MODE_WRAP;    // uv가 0~1을 넘으면 반복
    sampler.AddressV         = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.AddressW         = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.MipLODBias       = 0.0f;
    sampler.MaxAnisotropy    = 1;
    sampler.ComparisonFunc   = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.BorderColor      = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
    sampler.MinLOD           = 0.0f;
    sampler.MaxLOD           = D3D12_FLOAT32_MAX;
    sampler.ShaderRegister   = 0;    // register(s0)
    sampler.RegisterSpace    = 0;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters     = _countof(params);
    desc.pParameters       = params;
    desc.NumStaticSamplers = 1;
    desc.pStaticSamplers   = &sampler;
    desc.Flags             = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    // 구조체 -> 바이트 덩어리(직렬화) -> 루트 시그니처 객체
    ComPtr<ID3DBlob> serialized, errors;
    HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &errors);
    if (FAILED(hr))
    {
        if (errors) throw std::runtime_error(static_cast<const char*>(errors->GetBufferPointer()));
        ThrowIfFailed(hr);
    }
    ThrowIfFailed(m_device->CreateRootSignature(
        0, serialized->GetBufferPointer(), serialized->GetBufferSize(),
        IID_PPV_ARGS(&m_rootSignature)));
}

// ---------------------------------------------------------------------------
// 7) 파이프라인 상태 객체(PSO): 셰이더, 입력 레이아웃, 래스터라이저,
//    블렌드, 깊이 설정, 렌더 타깃 포맷을 하나로 묶는다.
// ---------------------------------------------------------------------------
void GameFramework::BuildPipelineState()
{
    ComPtr<ID3DBlob> vs = CompileShader(L"Shaders.hlsl", "VSMain", "vs_5_1");
    ComPtr<ID3DBlob> ps = CompileShader(L"Shaders.hlsl", "PSMain", "ps_5_1");

    // Vertex 구조체와 1:1로 맞춘다. (시맨틱 이름, 포맷, 바이트 오프셋)
    D3D12_INPUT_ELEMENT_DESC inputLayout[] =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 28, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
    pso.pRootSignature = m_rootSignature.Get();
    pso.VS             = { vs->GetBufferPointer(), vs->GetBufferSize() };
    pso.PS             = { ps->GetBufferPointer(), ps->GetBufferSize() };
    pso.InputLayout    = { inputLayout, _countof(inputLayout) };

    // 래스터라이저: 시계 방향이 앞면, 뒷면은 그리지 않음
    D3D12_RASTERIZER_DESC& rs = pso.RasterizerState;
    rs.FillMode              = D3D12_FILL_MODE_SOLID;      // WIREFRAME으로 바꾸면 선으로 보인다
    rs.CullMode              = D3D12_CULL_MODE_BACK;
    rs.FrontCounterClockwise = FALSE;
    rs.DepthBias             = D3D12_DEFAULT_DEPTH_BIAS;
    rs.DepthBiasClamp        = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
    rs.SlopeScaledDepthBias  = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
    rs.DepthClipEnable       = TRUE;
    rs.ConservativeRaster    = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;

    // 블렌드: 사용 안 함 (덮어쓰기)
    D3D12_RENDER_TARGET_BLEND_DESC& rt = pso.BlendState.RenderTarget[0];
    rt.BlendEnable           = FALSE;
    rt.LogicOpEnable         = FALSE;
    rt.SrcBlend              = D3D12_BLEND_ONE;
    rt.DestBlend             = D3D12_BLEND_ZERO;
    rt.BlendOp               = D3D12_BLEND_OP_ADD;
    rt.SrcBlendAlpha         = D3D12_BLEND_ONE;
    rt.DestBlendAlpha        = D3D12_BLEND_ZERO;
    rt.BlendOpAlpha          = D3D12_BLEND_OP_ADD;
    rt.LogicOp               = D3D12_LOGIC_OP_NOOP;
    rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

    // 깊이 테스트: 더 가까운(작은 깊이) 픽셀만 통과
    D3D12_DEPTH_STENCIL_DESC& ds = pso.DepthStencilState;
    ds.DepthEnable      = TRUE;
    ds.DepthWriteMask   = D3D12_DEPTH_WRITE_MASK_ALL;
    ds.DepthFunc        = D3D12_COMPARISON_FUNC_LESS;
    ds.StencilEnable    = FALSE;
    ds.StencilReadMask  = D3D12_DEFAULT_STENCIL_READ_MASK;
    ds.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;
    const D3D12_DEPTH_STENCILOP_DESC keep =
        { D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS };
    ds.FrontFace = keep;
    ds.BackFace  = keep;

    pso.SampleMask            = UINT_MAX;
    pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pso.NumRenderTargets      = 1;
    pso.RTVFormats[0]         = kBackBufferFormat;     // 스왑체인 포맷과 같아야 한다
    pso.DSVFormat             = kDepthFormat;          // 깊이 버퍼 포맷과 같아야 한다
    pso.SampleDesc.Count      = 1;

    ThrowIfFailed(m_device->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&m_pipelineState)));

    // --- 스킨 메시용 PSO: 정점 셰이더와 입력 레이아웃만 다르다 (SkinnedVertex와 1:1) ---
    ComPtr<ID3DBlob> skinnedVS = CompileShader(L"Shaders.hlsl", "VSSkinned", "vs_5_1");
    D3D12_INPUT_ELEMENT_DESC skinnedLayout[] =
    {
        { "POSITION",     0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "COLOR",        0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD",     0, DXGI_FORMAT_R32G32_FLOAT,       0, 28, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "BLENDINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT,      0, 36, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "BLENDWEIGHT",  0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 40, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };
    pso.VS          = { skinnedVS->GetBufferPointer(), skinnedVS->GetBufferSize() };
    pso.InputLayout = { skinnedLayout, _countof(skinnedLayout) };
    ThrowIfFailed(m_device->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&m_skinnedPSO)));

    // --- 전체 화면 그림용 PSO: 위 설정을 복사해서 몇 가지만 바꾼다 ---
    ComPtr<ID3DBlob> fullscreenVS = CompileShader(L"Shaders.hlsl", "VSFullscreen", "vs_5_1");
    ComPtr<ID3DBlob> fullscreenPS = CompileShader(L"Shaders.hlsl", "PSFullscreen", "ps_5_1");
    pso.VS          = { fullscreenVS->GetBufferPointer(), fullscreenVS->GetBufferSize() };
    pso.PS          = { fullscreenPS->GetBufferPointer(), fullscreenPS->GetBufferSize() };
    pso.InputLayout = { nullptr, 0 };               // 정점 버퍼 없음 (SV_VertexID로 위치를 만든다)
    rs.CullMode     = D3D12_CULL_MODE_NONE;         // 삼각형 하나라 앞뒷면 신경 쓸 필요 없음
    ds.DepthEnable    = FALSE;                      // 배경은 깊이 버퍼를 건드리지 않는다.
    ds.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;    // 그래야 뒤에 그리는 3D 물체가 위에 보인다
    ThrowIfFailed(m_device->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&m_fullscreenPSO)));
}

// ---------------------------------------------------------------------------
// 8) 상수 버퍼: 업로드 힙에 만들고 계속 Map 해 둔 채 매 프레임 덮어쓴다.
//    프레임 리소스마다 한 벌씩 있어서, GPU가 읽고 있는 벌은 건드리지 않는다.
//
//    오브젝트 CB는 칸이 여러 개다. 한 프레임 안에서 물체마다 다른 행렬이 필요한데,
//    칸이 하나면 GPU가 실제로 그릴 때는 마지막에 쓴 값만 남아 모든 물체가 같은 자리에 그려진다.
// ---------------------------------------------------------------------------
struct ObjectConstants
{
    XMFLOAT4X4 world;
};

struct PassConstants
{
    XMFLOAT4X4 viewProj;
};

static constexpr UINT64 kObjectCBSize = AlignConstantBufferSize(sizeof(ObjectConstants));   // 256
static constexpr UINT64 kPassCBSize   = AlignConstantBufferSize(sizeof(PassConstants));     // 256
static constexpr UINT64 kSkinCBSize   = AlignConstantBufferSize(sizeof(XMFLOAT4X4) * Skeleton::kMaxBones);  // 8192

void GameFramework::BuildConstantBuffers()
{
    D3D12_HEAP_PROPERTIES heapProps = HeapProps(D3D12_HEAP_TYPE_UPLOAD);
    D3D12_RANGE noRead{ 0, 0 };     // CPU는 읽지 않고 쓰기만 한다

    D3D12_RESOURCE_DESC objectDesc = BufferDesc(kObjectCBSize * kMaxObjects);
    D3D12_RESOURCE_DESC passDesc   = BufferDesc(kPassCBSize);

    // 프레임 리소스마다 따로 만든다.
    for (FrameResource& frame : m_frames)
    {
        ThrowIfFailed(m_device->CreateCommittedResource(
            &heapProps, D3D12_HEAP_FLAG_NONE, &objectDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&frame.objectCB)));
        ThrowIfFailed(frame.objectCB->Map(0, &noRead, reinterpret_cast<void**>(&frame.objectCBMapped)));

        ThrowIfFailed(m_device->CreateCommittedResource(
            &heapProps, D3D12_HEAP_FLAG_NONE, &passDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&frame.passCB)));
        ThrowIfFailed(frame.passCB->Map(0, &noRead, reinterpret_cast<void**>(&frame.passCBMapped)));

        D3D12_RESOURCE_DESC skinDesc = BufferDesc(kSkinCBSize * kMaxSkinnedObjects);
        ThrowIfFailed(m_device->CreateCommittedResource(
            &heapProps, D3D12_HEAP_FLAG_NONE, &skinDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&frame.skinCB)));
        ThrowIfFailed(frame.skinCB->Map(0, &noRead, reinterpret_cast<void**>(&frame.skinCBMapped)));
    }
}

// ---------------------------------------------------------------------------
// 9) 메시: 큐브는 항상, 캐릭터는 파일이 있을 때만
// ---------------------------------------------------------------------------
// 모델 파일 경로. 실행 위치(프로젝트 폴더) 기준.
static const char* kModelPath     = "Assets/character.fbx";
static const char* kCourtyardPath = "Assets/Tower_Courtyard.fbx";

void GameFramework::BuildMeshes()
{

    // [12.25 임시] 프로그램이 실제로 보는 Assets 폴더와 그 안의 파일 이름
    OutputDebugStringA(("[Assets] folder: " + std::filesystem::absolute("Assets").string() + "\n").c_str());
    for (const auto& entry : std::filesystem::directory_iterator("Assets"))
        OutputDebugStringA(("[Assets]   " + entry.path().filename().string() + "\n").c_str());


    m_cubeMesh = std::make_unique<Mesh>();
    m_cubeMesh->Create(m_device.Get(), m_commandList.Get(), CreateCube());

    //if (std::filesystem::exists(kModelPath))
    //{
    //    // 캐릭터는 뼈까지 읽는다. (뼈 계층은 출력 창에 트리로 찍힌다)
    //    //SkinnedMeshData character = LoadSkinnedModel(kModelPath);
    //    //12.19 변경
    //    SkinnedMeshData character = LoadSkinnedModel(kModelPath, true, "Assets/", "character_Color.jpg");
    //    m_characterMesh = std::make_unique<Mesh>();
    //    m_characterMesh->CreateSkinned(m_device.Get(), m_commandList.Get(), character);
    //    m_characterSkeleton = std::make_unique<Skeleton>(std::move(character.skeleton));
    //}

    // 위에서 아래로 수정 12.19

    if (std::filesystem::exists(kModelPath))
    {
        SkinnedMeshData character = LoadSkinnedModel(kModelPath);
        m_characterMesh = std::make_unique<Mesh>();
        m_characterMesh->CreateSkinned(m_device.Get(), m_commandList.Get(), character);

        // 파츠마다 텍스처 칸 연결. 텍스처가 없는 파츠는 0(흰색) -> 정점의 법선 색이 그대로 보인다.
        for (size_t s = 0; s < character.subMeshes.size(); ++s)
            m_characterMesh->SetSubMeshTexture(s, static_cast<int>(LoadTextureCached(character.subMeshes[s].texture)));

        m_characterSkeleton = std::make_unique<Skeleton>(std::move(character.skeleton));


        // 12.26 애니메이션 파일 읽기. 클립 이름은 파일 이름으로 바꾼다 (Mixamo는 전부 "mixamo.com"이라서)
        // (01.02 Roll 추가)
        const char* animFiles[] = { "Assets/Idle.fbx", "Assets/Walking.fbx", "Assets/Running.fbx", "Assets/Roll.fbx" };
        for (const char* file : animFiles)
        {
            if (!std::filesystem::exists(file))
            {
                OutputDebugStringA(("[Anim] file not found: " + std::string(file) + "\n").c_str());
                continue;
            }
            try
            {
                for (AnimationClip& clip : LoadAnimations(file, *m_characterSkeleton))
                {
                    clip.name = std::filesystem::path(file).stem().string();     // "Walking"
                    m_characterSkeleton->animations.push_back(std::move(clip));
                }
            }
            catch (const std::exception& e)
            {
                // 파일 하나가 잘못돼도 게임은 계속 실행되게
                OutputDebugStringA(("[Anim] load failed: " + std::string(file) + " : " + e.what() + "\n").c_str());
            }
        }
    }

    // 배경: 크기를 정규화하지 않고 원래 크기로 읽는다. (크기는 FloorScene에서 scale로 맞춘다)
    if (std::filesystem::exists(kCourtyardPath))
    {
        MeshData courtyard = LoadModel(kCourtyardPath, false);
        m_courtyardTextureName = courtyard.diffuseTexture;
        m_courtyardMinY        = courtyard.boundsMin.y;

        m_courtyardMesh = std::make_unique<Mesh>();
        m_courtyardMesh->Create(m_device.Get(), m_commandList.Get(), courtyard);

        //12.25
        // [추가] 재질마다 텍스처 칸 연결. 없는 것은 0(흰색) -> 법선 색이 보인다.
        for (size_t s = 0; s < courtyard.subMeshes.size(); ++s)
            m_courtyardMesh->SetSubMeshTexture(s, static_cast<int>(LoadTextureCached(courtyard.subMeshes[s].texture)));
    }
}

// ---------------------------------------------------------------------------
// 10) 텍스처: 이미지 파일 -> 업로드 버퍼 -> 기본 힙의 텍스처 -> SRV
//     텍스처 파일은 FBX가 가리키는 이름 그대로 Assets 폴더에 두면 된다.
// ---------------------------------------------------------------------------
static const char* kTextureFolder = "Assets/";

bool GameFramework::BuildTexture(const std::string& fileName, UINT slot)
{
    ImageData image;
    bool loaded = false;
    const std::string path = std::string(kTextureFolder) + fileName;
    if (!fileName.empty() && std::filesystem::exists(path))
    {
        image = LoadImageRGBA(std::filesystem::path(path).wstring());
        loaded = true;
    }
    else
    {
        // 텍스처가 없으면 1x1 흰색. 셰이더에서 곱해도 정점 색이 그대로 나온다.
        if (!fileName.empty())
            OutputDebugStringA(("Texture not found: " + path + "\n").c_str());
        image.width  = 1;
        image.height = 1;
        image.pixels = { 255, 255, 255, 255 };
    }

    // 1) GPU 전용 텍스처 (기본 힙). 처음부터 복사 받을 상태로 만든다.
    D3D12_RESOURCE_DESC texDesc{};
    texDesc.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texDesc.Width            = image.width;
    texDesc.Height           = image.height;
    texDesc.DepthOrArraySize = 1;
    texDesc.MipLevels        = 1;       // 밉맵은 아직 안 만든다
    texDesc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
    texDesc.SampleDesc.Count = 1;
    texDesc.Layout           = D3D12_TEXTURE_LAYOUT_UNKNOWN;   // 텍스처 배치는 드라이버가 정한다
    texDesc.Flags            = D3D12_RESOURCE_FLAG_NONE;

    D3D12_HEAP_PROPERTIES defaultHeap = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
    ThrowIfFailed(m_device->CreateCommittedResource(
        &defaultHeap, D3D12_HEAP_FLAG_NONE, &texDesc,
        D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&m_textures[slot])));

    // 2) 업로드 버퍼. 텍스처 복사는 한 줄(RowPitch)이 256바이트 배수로 정렬돼야 해서
    //    이미지 크기 그대로가 아니라 디바이스에 필요한 배치(footprint)를 물어본다.
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT   numRows    = 0;
    UINT64 rowBytes   = 0;
    UINT64 uploadSize = 0;
    m_device->GetCopyableFootprints(&texDesc, 0, 1, 0, &footprint, &numRows, &rowBytes, &uploadSize);

    D3D12_HEAP_PROPERTIES uploadHeap = HeapProps(D3D12_HEAP_TYPE_UPLOAD);
    D3D12_RESOURCE_DESC   uploadDesc = BufferDesc(uploadSize);
    ThrowIfFailed(m_device->CreateCommittedResource(
        &uploadHeap, D3D12_HEAP_FLAG_NONE, &uploadDesc,
        D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_textureUploads[slot])));

    // 한 줄씩 복사: 원본은 width*4바이트씩 붙어 있고, 업로드 버퍼는 RowPitch 간격이다.
    UINT8* mapped = nullptr;
    D3D12_RANGE noRead{ 0, 0 };
    ThrowIfFailed(m_textureUploads[slot]->Map(0, &noRead, reinterpret_cast<void**>(&mapped)));
    const size_t srcPitch = static_cast<size_t>(image.width) * 4;
    for (UINT y = 0; y < numRows; ++y)
    {
        std::memcpy(mapped + footprint.Offset + static_cast<size_t>(y) * footprint.Footprint.RowPitch,
                    image.pixels.data() + y * srcPitch, srcPitch);
    }
    m_textureUploads[slot]->Unmap(0, nullptr);

    // 3) 복사 명령: 버퍼 -> 텍스처는 CopyBufferRegion이 아니라 CopyTextureRegion
    D3D12_TEXTURE_COPY_LOCATION dst{};
    dst.pResource        = m_textures[slot].Get();
    dst.Type             = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0;

    D3D12_TEXTURE_COPY_LOCATION src{};
    src.pResource       = m_textureUploads[slot].Get();
    src.Type            = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint = footprint;

    m_commandList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

    D3D12_RESOURCE_BARRIER toRead = TransitionBarrier(
        m_textures[slot].Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    m_commandList->ResourceBarrier(1, &toRead);

    // 4) SRV: 셰이더가 이 텍스처를 Texture2D로 읽을 수 있게 하는 뷰
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format                  = texDesc.Format;
    srv.ViewDimension           = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MipLevels     = 1;
    D3D12_CPU_DESCRIPTOR_HANDLE handle = m_srvHeap->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(slot) * m_srvDescriptorSize;     // slot번째 칸
    m_device->CreateShaderResourceView(m_textures[slot].Get(), &srv, handle);
    return loaded;
}

// ===========================================================================
// 12.19 추가
// ===========================================================================

UINT GameFramework::LoadTextureCached(const std::string& fileName)
{
    if (fileName.empty()) return 0;

    auto found = m_textureSlotByName.find(fileName);
    if (found != m_textureSlotByName.end()) return found->second;

    if (m_nextTextureSlot >= kTextureSlots)
    {
        OutputDebugStringA(("Texture slots full, skipped: " + fileName + " (raise kTextureSlots)\n").c_str());
        return 0;
    }
    if (!std::filesystem::exists(std::string(kTextureFolder) + fileName))
    {
        OutputDebugStringA(("Texture not found: " + fileName + "\n").c_str());
        return 0;   // 없는 파일에 칸을 쓰지 않는다
    }

    const UINT slot = m_nextTextureSlot++;
    BuildTexture(fileName, slot);
    m_textureSlotByName[fileName] = slot;
    return slot;
}



// ===========================================================================
// 매 프레임
// ===========================================================================
void GameFramework::FrameAdvance()
{
    m_timer.Tick();     // 프레임 맨 처음: 이번 프레임의 dt 계산

    if (m_resizePending)
    {
        m_resizePending = false;
        Resize(m_pendingWidth, m_pendingHeight);
    }

    BeginFrame();       // 이번에 쓸 프레임 리소스가 비었는지 확인 (필요하면 기다림)
    Update(m_timer.DeltaTime());
    Render();

    if (m_timer.FpsUpdated()) UpdateTitle();

    Input::EndFrame();  // 프레임 맨 끝: Pressed/Released, 마우스 이동량 초기화
}

void GameFramework::Update(float dt)
{
    // V: 수직동기화 켜기/끄기. 끄면 프레임 리소스 덕분에 FPS가 얼마나 오르는지 볼 수 있다.
    if (Input::IsKeyPressed('V'))
        m_vsync = !m_vsync;

    // --- 게임 로직은 전부 장면이 한다 (카메라 조작, 오브젝트 Update, 장면 전환) ---
    m_sceneManager.Update(dt);

    // 화면 비율은 창 크기에서 (전체 화면이 되어도 찌그러지지 않게)
    m_camera.SetAspect(static_cast<float>(m_width) / static_cast<float>(m_height));
    m_camera.UpdateMatrices();

    // --- 상수 버퍼 채우기 ---
    // HLSL은 기본이 열 우선(column-major)이라 전치해서 넣는다.
    PassConstants pass;
    XMStoreFloat4x4(&pass.viewProj, XMMatrixTranspose(m_camera.GetView() * m_camera.GetProj()));
    FrameResource& frame = CurrentFrame();
    std::memcpy(frame.passCBMapped, &pass, sizeof(pass));

    Scene* scene = m_sceneManager.GetCurrent();
    if (!scene) return;

    const auto& objects = scene->GetObjects();
    for (size_t i = 0; i < objects.size(); ++i)
    {
        ObjectConstants obj;
        XMStoreFloat4x4(&obj.world, XMMatrixTranspose(objects[i]->transform.GetWorld()));
        std::memcpy(frame.objectCBMapped + i * kObjectCBSize, &obj, sizeof(obj));   // i번 칸
    }

    // --- 뼈 팔레트: 스킨 오브젝트마다 skinCB의 빈 칸 하나에 올린다 ---
    m_skinSlots.assign(objects.size(), -1);
    UINT nextSlot = 0;
    for (size_t i = 0; i < objects.size(); ++i)
    {
        const GameObject& obj = *objects[i];
        if (!obj.mesh || !obj.mesh->IsSkinned() || !obj.skeleton || obj.bonePalette.empty()) continue;
        if (nextSlot >= kMaxSkinnedObjects) break;      // 칸이 모자라면 나머지는 안 그린다

        XMFLOAT4X4* dst = reinterpret_cast<XMFLOAT4X4*>(frame.skinCBMapped + nextSlot * kSkinCBSize);
        const size_t boneCount = (std::min)(obj.bonePalette.size(), static_cast<size_t>(Skeleton::kMaxBones));
        for (size_t b = 0; b < boneCount; ++b)
            XMStoreFloat4x4(&dst[b], XMMatrixTranspose(XMLoadFloat4x4(&obj.bonePalette[b])));   // HLSL용 전치

        m_skinSlots[i] = static_cast<int>(nextSlot++);
    }
}

void GameFramework::UpdateTitle()
{
    wchar_t title[128];
    const Scene* scene = m_sceneManager.GetCurrent();
    swprintf_s(title, L"THE TOWER - %s - FPS: %.0f (%.2f ms)%s%s",
               scene ? scene->GetName() : L"", m_timer.FPS(), m_timer.FrameTimeMs(),
               m_vsync ? L"" : L" [VSync off]",
               m_timer.IsStopped() ? L" [Paused]" : L"");
    SetWindowTextW(m_hWnd, title);
}

void GameFramework::Render()
{
    // BeginFrame에서 이 프레임 리소스를 GPU가 다 썼는지 확인했으므로 할당자를 재사용할 수 있다.
    FrameResource& frame = CurrentFrame();
    ThrowIfFailed(frame.commandAllocator->Reset());
    ThrowIfFailed(m_commandList->Reset(frame.commandAllocator.Get(), nullptr));

    ID3D12Resource* backBuffer = m_backBuffers[m_backBufferIndex].Get();

    // 후면 버퍼: PRESENT -> RENDER_TARGET
    D3D12_RESOURCE_BARRIER toRT = TransitionBarrier(
        backBuffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    m_commandList->ResourceBarrier(1, &toRT);

    m_commandList->RSSetViewports(1, &m_viewport);
    m_commandList->RSSetScissorRects(1, &m_scissorRect);

    D3D12_CPU_DESCRIPTOR_HANDLE rtv = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
    rtv.ptr += static_cast<SIZE_T>(m_backBufferIndex) * m_rtvDescriptorSize;
    D3D12_CPU_DESCRIPTOR_HANDLE dsv = m_dsvHeap->GetCPUDescriptorHandleForHeapStart();

    const float clearColor[4] = { 0.10f, 0.15f, 0.30f, 1.0f };
    m_commandList->ClearRenderTargetView(rtv, clearColor, 0, nullptr);
    m_commandList->ClearDepthStencilView(
        dsv, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0f, 0, 0, nullptr);
    m_commandList->OMSetRenderTargets(1, &rtv, FALSE, &dsv);

    // --- 모든 물체가 공통으로 쓰는 것: 한 번만 설정 ---
    m_commandList->SetGraphicsRootSignature(m_rootSignature.Get());

    ID3D12DescriptorHeap* heaps[] = { m_srvHeap.Get() };
    m_commandList->SetDescriptorHeaps(_countof(heaps), heaps);

    m_commandList->SetGraphicsRootConstantBufferView(2, frame.passCB->GetGPUVirtualAddress());
    m_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    const D3D12_GPU_VIRTUAL_ADDRESS   objectCBBase = frame.objectCB->GetGPUVirtualAddress();
    const D3D12_GPU_DESCRIPTOR_HANDLE srvBase      = m_srvHeap->GetGPUDescriptorHandleForHeapStart();

    const Scene* scene = m_sceneManager.GetCurrent();

    // --- 배경 그림: 장면이 지정했으면 3D 물체보다 먼저 화면 전체에 그린다 ---
    if (scene && scene->GetBackgroundTexture() >= 0)
    {
        m_commandList->SetPipelineState(m_fullscreenPSO.Get());

        D3D12_GPU_DESCRIPTOR_HANDLE tex = srvBase;
        tex.ptr += static_cast<UINT64>(scene->GetBackgroundTexture()) * m_srvDescriptorSize;
        m_commandList->SetGraphicsRootDescriptorTable(1, tex);
        // 이 셰이더는 b0를 안 쓰지만, 디버그 레이어가 빈 루트 파라미터를 경고할 수 있어 채워 둔다.
        m_commandList->SetGraphicsRootConstantBufferView(0, objectCBBase);

        m_commandList->DrawInstanced(3, 1, 0, 0);  // 정점 3개 = 화면을 덮는 삼각형 하나
    }

    // --- 3D 물체: 물체마다 상수 버퍼 칸, 텍스처 칸, 메시가 바뀐다 ---
    // 스킨 메시는 다른 PSO와 뼈 팔레트(3번 파라미터)가 필요하다. PSO는 바뀔 때만 다시 설정한다.
    const D3D12_GPU_VIRTUAL_ADDRESS skinCBBase = frame.skinCB->GetGPUVirtualAddress();
    m_commandList->SetGraphicsRootConstantBufferView(3, skinCBBase);   // 비워 두지 않도록 기본값
    ID3D12PipelineState* currentPSO = m_pipelineState.Get();
    m_commandList->SetPipelineState(currentPSO);

    const size_t objectCount = scene ? scene->GetObjects().size() : 0;
    for (size_t i = 0; i < objectCount; ++i)
    {
        const GameObject& obj = *scene->GetObjects()[i];
        if (!obj.visible || !obj.mesh) continue;

        ID3D12PipelineState* wantPSO = m_pipelineState.Get();
        if (obj.mesh->IsSkinned())
        {
            if (i >= m_skinSlots.size() || m_skinSlots[i] < 0) continue;   // 뼈 팔레트가 없으면 그리지 않는다
            wantPSO = m_skinnedPSO.Get();
            m_commandList->SetGraphicsRootConstantBufferView(3, skinCBBase + m_skinSlots[i] * kSkinCBSize);
        }
        if (wantPSO != currentPSO)
        {
            m_commandList->SetPipelineState(wantPSO);
            currentPSO = wantPSO;
        }

        // i번 오브젝트 = 오브젝트 CB의 i번 칸 (Update에서 채운 곳)
        m_commandList->SetGraphicsRootConstantBufferView(0, objectCBBase + i * kObjectCBSize);

        //D3D12_GPU_DESCRIPTOR_HANDLE tex = srvBase;
        //tex.ptr += static_cast<UINT64>(obj.textureIndex) * m_srvDescriptorSize;
        //m_commandList->SetGraphicsRootDescriptorTable(1, tex);

        //obj.mesh->Draw(m_commandList.Get());

        obj.mesh->Bind(m_commandList.Get());
        for (size_t s = 0; s < obj.mesh->GetSubMeshCount(); ++s)
        {
            const GpuSubMesh& sub = obj.mesh->GetSubMesh(s);
            const UINT slot = (sub.textureSlot >= 0) ? static_cast<UINT>(sub.textureSlot) : obj.textureIndex;

            D3D12_GPU_DESCRIPTOR_HANDLE tex = srvBase;
            tex.ptr += static_cast<UINT64>(slot) * m_srvDescriptorSize;
            m_commandList->SetGraphicsRootDescriptorTable(1, tex);

            obj.mesh->DrawSubMesh(m_commandList.Get(), s);
        }
    }

    // 후면 버퍼: RENDER_TARGET -> PRESENT
    D3D12_RESOURCE_BARRIER toPresent = TransitionBarrier(
        backBuffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    m_commandList->ResourceBarrier(1, &toPresent);

    ThrowIfFailed(m_commandList->Close());
    ID3D12CommandList* lists[] = { m_commandList.Get() };
    m_commandQueue->ExecuteCommandLists(1, lists);

    ThrowIfFailed(m_swapChain->Present(m_vsync ? 1 : 0, 0));     // 1 = 수직동기화, 0 = 바로

    // 이제 기다리지 않는다. 대신 "이 프레임 명령이 끝나면 펜스를 이 값으로" 표시만 해 두고,
    // 나중에 이 프레임 리소스를 다시 쓸 차례가 오면(BeginFrame) 그때 확인한다.
    ++m_fenceValue;
    frame.fenceValue = m_fenceValue;
    ThrowIfFailed(m_commandQueue->Signal(m_fence.Get(), m_fenceValue));

    m_backBufferIndex = m_swapChain->GetCurrentBackBufferIndex();
}

void GameFramework::BeginFrame()
{
    // 0 -> 1 -> 2 -> 0 -> ... 순서로 돌려 쓴다.
    m_frameIndex = (m_frameIndex + 1) % kFrameCount;
    FrameResource& frame = CurrentFrame();

    // 이 프레임 리소스를 마지막으로 쓴 게 3프레임 전이다.
    // GPU가 그걸 아직 못 끝냈으면(CPU가 너무 앞서 감) 끝날 때까지 기다린다.
    // 보통은 이미 끝나 있어서 기다리지 않고 바로 지나간다.
    if (frame.fenceValue != 0 && m_fence->GetCompletedValue() < frame.fenceValue)
    {
        ThrowIfFailed(m_fence->SetEventOnCompletion(frame.fenceValue, m_fenceEvent));
        WaitForSingleObject(m_fenceEvent, INFINITE);
    }
}

void GameFramework::WaitForGpu()
{
    ++m_fenceValue;
    ThrowIfFailed(m_commandQueue->Signal(m_fence.Get(), m_fenceValue));
    if (m_fence->GetCompletedValue() < m_fenceValue)
    {
        ThrowIfFailed(m_fence->SetEventOnCompletion(m_fenceValue, m_fenceEvent));
        WaitForSingleObject(m_fenceEvent, INFINITE);
    }
}

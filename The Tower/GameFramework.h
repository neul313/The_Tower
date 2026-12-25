#pragma once
#include "stdafx.h"
#include "ModelLoader.h"
#include "TextureLoader.h"
#include "Camera.h"
#include "GameTimer.h"
#include "Input.h"
#include "Mesh.h"
#include "Scene.h"

#include <memory>
#include <vector>
#include <unordered_map>

// ---------------------------------------------------------------------------
// 프레임 리소스: 한 프레임을 그리는 데 필요한, "GPU가 다 쓸 때까지 건드리면 안 되는" 것들.
//   이걸 kFrameCount벌 두고 돌려 쓰면, GPU가 N번 프레임을 그리는 동안
//   CPU는 N+1번 프레임의 상수 버퍼를 채우고 명령을 기록할 수 있다.
//
//   한 벌만 있으면? CPU가 다음 프레임 행렬을 쓰는 순간 GPU가 아직 읽고 있던 값이 바뀌어 버린다.
//   그래서 지금까지는 매 프레임 WaitForGpu()로 GPU가 끝날 때까지 CPU가 놀고 있었다.
// ---------------------------------------------------------------------------
struct FrameResource
{
    ComPtr<ID3D12CommandAllocator> commandAllocator;   // 명령 메모리. GPU가 실행을 끝내야 Reset 가능

    ComPtr<ID3D12Resource> objectCB;                    // 오브젝트 상수 버퍼 (256바이트 칸 x kMaxObjects)
    UINT8*                 objectCBMapped = nullptr;
    ComPtr<ID3D12Resource> passCB;                      // 패스 상수 버퍼 (뷰 x 투영)
    UINT8*                 passCBMapped   = nullptr;
    ComPtr<ID3D12Resource> skinCB;                      // 뼈 팔레트 (뼈 128개 x 스킨 오브젝트 kMaxSkinnedObjects개)
    UINT8*                 skinCBMapped   = nullptr;

    // 이 프레임의 명령이 끝나면 펜스가 이 값이 된다. 0이면 아직 한 번도 안 씀.
    UINT64 fenceValue = 0;
};

// D3D12 초기화와 매 프레임 렌더링을 담당한다.
// 4단계: 게임 내용은 Scene이 맡고, 프레임워크는 D3D와 메인 루프만 맡는다
class GameFramework
{
public:
    void Initialize(HWND hWnd, UINT width, UINT height);
    void Shutdown();
    void FrameAdvance();        // Update + Render

    // WM_SIZE에서 호출. 실제 크기 변경은 다음 프레임 시작 때 한다.
    void RequestResize(UINT width, UINT height);

    // WM_ACTIVATE에서 호출. 비활성이면 게임 시간을 멈춘다.
    void OnActivate(bool active);

private:
    // --- 1단계: 기본 골격 ---
    void CreateDevice();
    void CreateCommandObjects();
    void CreateSwapChain();
    void CreateDescriptorHeaps();
    void CreateRenderTargetViews();
    void CreateDepthStencil();

    void Resize(UINT width, UINT height);
    void UpdateViewport();

    // --- 2단계: 파이프라인과 리소스 ---
    void BuildRootSignature();
    void BuildPipelineState();
    void BuildConstantBuffers();
    void BuildMeshes();                                     // 명령 리스트가 열린 상태에서 호출
    // 명령 리스트가 열린 상태에서 호출. 파일을 읽었으면 true, 없어서 흰색으로 채웠으면 false
    bool BuildTexture(const std::string& fileName, UINT slot);

    void Update(float dt);      // dt = 지난 프레임부터 흐른 시간(초)
    void Render();
    void BeginFrame();          // 다음 프레임 리소스로 넘어가고, GPU가 그걸 아직 쓰고 있으면 기다린다
    // GPU가 지금까지 받은 명령을 전부 끝낼 때까지 기다린다. 매 프레임 부르면 프레임 리소스 의미가 없어진다.
    // 부르는 때: 초기화 업로드 후, 창 크기 변경 전, 종료 전,
    //            그리고 GPU 리소스(메시, 텍스처, 버퍼)를 해제하기 직전 (GPU가 아직 쓰고 있을 수 있음)
    void WaitForGpu();
    void UpdateTitle();         // 창 제목에 FPS 표시

private:
    static constexpr UINT        kBackBufferCount  = 2;
    static constexpr DXGI_FORMAT kBackBufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    static constexpr DXGI_FORMAT kDepthFormat      = DXGI_FORMAT_D24_UNORM_S8_UINT;

    static constexpr UINT kMaxObjects   = Scene::kMaxObjects;  // 오브젝트 상수 버퍼 칸 수
    static constexpr UINT kMaxSkinnedObjects = 32;  // 한 프레임에 그릴 수 있는 스킨 오브젝트(캐릭터, 몬스터) 수
    static constexpr UINT kFrameCount   = 3;    // 프레임 리소스 벌 수. GPU보다 최대 2프레임 앞서 갈 수 있다
    // 12. 19 3-> 64로 변경
    static constexpr UINT kTextureSlots = 256;   // SRV 힙 칸 수. 0 = 흰색, 1 = 캐릭터, 2 = 타이틀 그림, 3 = 배경 64->256으로 수정. 배경 재질 수 고려
   
    // 12.19 추가 
    // 파일 이름으로 텍스처를 읽어 빈 칸에 넣고 칸 번호를 돌려준다. 같은 이름은 한 번만 읽는다.
    // 파일이 없거나 칸이 모자라면 0(흰색). 명령 리스트가 열린 상태에서 호출.
    UINT LoadTextureCached(const std::string& fileName);


    HWND m_hWnd   = nullptr;
    UINT m_width  = 0;
    UINT m_height = 0;

    // 디바이스
    ComPtr<IDXGIFactory4> m_factory;
    ComPtr<ID3D12Device>  m_device;

    // 명령
    ComPtr<ID3D12CommandQueue>        m_commandQueue;
    ComPtr<ID3D12GraphicsCommandList> m_commandList;

    // 스왑체인과 후면 버퍼
    ComPtr<IDXGISwapChain3> m_swapChain;
    ComPtr<ID3D12Resource>  m_backBuffers[kBackBufferCount];
    UINT m_backBufferIndex = 0;

    // 디스크립터 힙
    ComPtr<ID3D12DescriptorHeap> m_rtvHeap;
    ComPtr<ID3D12DescriptorHeap> m_dsvHeap;
    ComPtr<ID3D12DescriptorHeap> m_srvHeap;         // 셰이더가 보는 CBV/SRV/UAV 힙 (텍스처)
    UINT m_rtvDescriptorSize = 0;
    UINT m_srvDescriptorSize = 0;

    // 깊이 버퍼
    ComPtr<ID3D12Resource> m_depthStencil;

    // CPU-GPU 동기화
    ComPtr<ID3D12Fence> m_fence;
    UINT64 m_fenceValue = 0;
    HANDLE m_fenceEvent = nullptr;

    // 창 크기 변경 대기
    bool m_resizePending = false;
    UINT m_pendingWidth  = 0;
    UINT m_pendingHeight = 0;

    D3D12_VIEWPORT m_viewport{};
    D3D12_RECT     m_scissorRect{};

    // 파이프라인
    ComPtr<ID3D12RootSignature> m_rootSignature;
    ComPtr<ID3D12PipelineState> m_pipelineState;
    ComPtr<ID3D12PipelineState> m_fullscreenPSO;     // 전체 화면 그림용 (깊이 X, 정점 버퍼 X)
    ComPtr<ID3D12PipelineState> m_skinnedPSO;        // 스킨 메시용 (정점에 뼈 번호, 가중치)

    std::vector<int> m_skinSlots;   // 오브젝트 i의 뼈 팔레트가 skinCB 몇 번 칸에 있는지. -1 = 스킨 아님

    // 메시. 여러 오브젝트가 같은 메시를 가리킬 수 있다.
    // [주의] 실행 중에 메시나 텍스처를 해제하려면 먼저 WaitForGpu() (Mesh.h 주석 참고)
    std::unique_ptr<Mesh> m_cubeMesh;
    std::unique_ptr<Mesh> m_characterMesh;      // 모델 파일이 없으면 nullptr (스킨 메시)
    std::unique_ptr<Skeleton> m_characterSkeleton;  // 캐릭터 뼈 구조
    std::unique_ptr<Mesh> m_courtyardMesh;      // 배경 (Tower_Courtyard.fbx). 없으면 nullptr
    std::string           m_courtyardTextureName;   // 배경 FBX가 가리키는 텍스처 파일 이름
    float                 m_courtyardMinY = 0.0f;   // 배경 모델의 가장 낮은 y (바닥 맞추기용)

    // 텍스처 (칸 번호 = GameObject::textureIndex)
    ComPtr<ID3D12Resource> m_textures[kTextureSlots];
    ComPtr<ID3D12Resource> m_textureUploads[kTextureSlots];    // 초기화 때 복사가 끝나면 해제
    bool m_hasCharacterTexture = false;
    bool m_hasTitleTexture     = false;
    bool m_hasCourtyardTexture = false;

    // 12.19 추가
    // 이름으로 등록한 텍스처: 파일 이름 -> 칸 번호. 4번 칸부터 차례로 쓴다.
    std::unordered_map<std::string, UINT> m_textureSlotByName;
    UINT m_nextTextureSlot = 4;


    // 프레임 리소스 (명령 할당자 + 상수 버퍼). m_frameIndex번을 이번 프레임에 쓴다.
    FrameResource m_frames[kFrameCount];
    UINT          m_frameIndex = 0;
    FrameResource& CurrentFrame() { return m_frames[m_frameIndex]; }

    bool m_vsync = true;        // V로 전환. 끄면 FPS가 모니터 주사율을 넘어간다

    // 장면 (오브젝트는 장면이 갖고 있다)
    SceneManager m_sceneManager;

    // 카메라 (장면이 GetCamera()로 조작한다)
    Camera m_camera;

    // 시간
    GameTimer m_timer;
};

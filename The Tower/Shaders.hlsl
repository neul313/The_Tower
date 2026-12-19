// 오브젝트 상수 버퍼: 루트 시그니처의 0번 파라미터(b0). 그리는 물체마다 다른 값.
cbuffer cbObject : register(b0)
{
    float4x4 gWorld;            // CPU에서 전치(transpose)해서 넣는다
};

// 패스 상수 버퍼: 루트 시그니처의 2번 파라미터(b1). 한 프레임 동안 모든 물체가 같은 값.
// 나중에 카메라 위치, 조명, 시간도 여기에 추가한다.
cbuffer cbPass : register(b1)
{
    float4x4 gViewProj;
};

// 텍스처: 루트 시그니처의 1번 파라미터(디스크립터 테이블, t0)로 들어온다.
Texture2D    gTexture : register(t0);
// 샘플러: 루트 시그니처에 고정(정적 샘플러, s0)으로 들어 있다.
SamplerState gSampler : register(s0);

struct VSInput
{
    float3 position : POSITION;     // 입력 레이아웃의 "POSITION"
    float4 color    : COLOR;        // 입력 레이아웃의 "COLOR"
    float2 uv       : TEXCOORD;     // 입력 레이아웃의 "TEXCOORD"
};

struct VSOutput
{
    float4 position : SV_POSITION;  // 클립 공간 좌표
    float4 color    : COLOR;
    float2 uv       : TEXCOORD;
};

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    // 로컬 -> 월드 -> 클립. 월드 좌표는 나중에 조명 계산에도 쓴다.
    float4 posW     = mul(float4(input.position, 1.0f), gWorld);
    output.position = mul(posW, gViewProj);
    output.color    = input.color;
    output.uv       = input.uv;     // 텍스처 좌표는 그대로 넘기면 삼각형 안에서 보간된다
    return output;
}

// ===========================================================================
// 스킨 메시 (뼈가 있는 캐릭터)
//   정점마다 뼈 최대 4개와 가중치를 받아, 뼈 행렬 4개로 옮긴 위치를 가중치대로 섞는다.
//   그다음부터는 VSMain과 같다 (월드 -> 뷰 x 투영).
// ===========================================================================
cbuffer cbSkin : register(b2)
{
    float4x4 gBones[128];       // Skeleton::kMaxBones와 같아야 한다. CPU에서 전치해서 넣는다
};

struct VSSkinnedInput
{
    float3 position : POSITION;
    float4 color    : COLOR;
    float2 uv       : TEXCOORD;
    uint4  indices  : BLENDINDICES; // 뼈 번호 4개
    float4 weights  : BLENDWEIGHT;  // 가중치 4개 (합 = 1)
};

VSOutput VSSkinned(VSSkinnedInput input)
{
    float3 posL = float3(0.0f, 0.0f, 0.0f);
    [unroll]
    for (int i = 0; i < 4; ++i)
        posL += input.weights[i] * mul(float4(input.position, 1.0f), gBones[input.indices[i]]).xyz;

    VSOutput output;
    float4 posW     = mul(float4(posL, 1.0f), gWorld);
    output.position = mul(posW, gViewProj);
    output.color    = input.color;
    output.uv       = input.uv;
    return output;
}

float4 PSMain(VSOutput input) : SV_TARGET
{
    // 텍스처에서 uv 위치의 색을 읽어 정점 색과 곱한다.
    // 모델: 정점 색이 흰색이라 텍스처 색 그대로
    // 큐브: 0번(1x1 흰색) 텍스처라 정점 색 그대로
    float4 texColor = gTexture.Sample(gSampler, input.uv);
    return texColor * input.color;
}

// ===========================================================================
// 전체 화면 그림 (타이틀 화면 배경 등)
//   정점 버퍼 없이 SV_VertexID(0, 1, 2)만으로 화면을 다 덮는 큰 삼각형 하나를 만든다.
//
//     id 0 -> uv (0, 0) -> 화면 왼쪽 위    (-1,  1)
//     id 1 -> uv (2, 0) -> 화면 오른쪽 밖  ( 3,  1)
//     id 2 -> uv (0, 2) -> 화면 아래쪽 밖  (-1, -3)
//
//   화면(-1~1) 안에 들어오는 부분의 uv가 정확히 0~1이 된다. 사각형(삼각형 2개)보다 간단하다.
// ===========================================================================
struct FullscreenOutput
{
    float4 position : SV_POSITION;
    float2 uv       : TEXCOORD;
};

FullscreenOutput VSFullscreen(uint id : SV_VertexID)
{
    FullscreenOutput output;
    output.uv       = float2((id << 1) & 2, id & 2);
    output.position = float4(output.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return output;
}

float4 PSFullscreen(FullscreenOutput input) : SV_TARGET
{
    return gTexture.Sample(gSampler, input.uv);
}

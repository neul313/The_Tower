#include "FloorScene.h"
#include "TitleScene.h"
#include "Player.h"
#include "Camera.h"
#include "Input.h"

#include <cmath>

using namespace DirectX;

// 바닥(XZ) 기준 두 오브젝트 사이 거리. 높이는 무시한다.
// (다음 단계에서 충돌 함수로 바뀐다)
static float DistanceXZ(const GameObject& a, const GameObject& b)
{
    const float dx = a.transform.position.x - b.transform.position.x;
    const float dz = a.transform.position.z - b.transform.position.z;
    return std::sqrt(dx * dx + dz * dz);
}

FloorScene::FloorScene(int floor)
    : m_floor(floor)
{
    swprintf_s(m_name, L"Floor %d / %d", m_floor, kTopFloor);
}
// ---------------------------------------------------------------------------
// 11.12 수정
// ---------------------------------------------------------------------------
// 배치. 크기 감각: 캐릭터와 큐브는 모두 높이 2(-1 ~ +1)라서 원점에 두면 발이 y = -1에 온다.
// 그래서 바닥 윗면을 y = -1에 맞춘다.
// ---------------------------------------------------------------------------
// 배경(Tower_Courtyard.fbx) 크기와 위치 조절값.
//   캐릭터는 키가 약 2 유닛이다. 출력 창의 "[Model] ...Tower_Courtyard.fbx size ..." 줄을 보고 맞춘다.
//     size가 수천이면 cm 단위 -> 0.01,  수십이면 m 단위 -> 1.0 근처에서 조절
static constexpr float kCourtyardScale = 0.03f;
//   바닥 높이는 자동으로 맞춘다 (모델의 가장 낮은 점이 y = -1, 캐릭터 발 높이에 오게).
//   가장 낮은 점이 땅이 아니라 땅 아래 장식 등이면 여기서 위아래로 보정한다.
static constexpr float kCourtyardExtraY = -0.15f;

void FloorScene::OnEnter()
{
    const SceneAssets& assets = GetAssets();

    if (assets.courtyardMesh)
    {
        // 배경 모델: 크기를 맞추고, 가장 낮은 점이 y = -1(캐릭터 발)에 오도록 올리거나 내린다.
        GameObject* courtyard = Spawn<GameObject>();
        courtyard->mesh               = assets.courtyardMesh;
        courtyard->textureIndex       = assets.courtyardTexture;
        courtyard->transform.scale    = XMFLOAT3(kCourtyardScale, kCourtyardScale, kCourtyardScale);
        courtyard->transform.position = XMFLOAT3(
            0.0f, -1.0f - assets.courtyardMinY * kCourtyardScale + kCourtyardExtraY, 0.0f);
    }
    else
    {
        // 배경 파일이 없으면 전처럼 큐브 바닥과 기둥
        GameObject* floor = Spawn<GameObject>();
        floor->mesh               = assets.cubeMesh;
        floor->transform.scale    = XMFLOAT3(10.0f, 0.05f, 10.0f);
        floor->transform.position = XMFLOAT3(0.0f, -1.05f, 0.0f);

        const float pillarPos[4][2] = { { -5, -5 }, { 5, -5 }, { -5, 5 }, { 5, 5 } };
        for (const auto& p : pillarPos)
        {
            GameObject* pillar = Spawn<GameObject>();
            pillar->mesh               = assets.cubeMesh;
            pillar->transform.scale    = XMFLOAT3(0.4f, 1.5f, 0.4f);
            pillar->transform.position = XMFLOAT3(p[0], 0.5f, p[1]);   // 바닥(-1)부터 높이 3
        }
    }

    // ---------------------------------------------------------------------------

    // 아이템: 층 수 + 2개를 원형으로 배치
    const int   itemCount = m_floor + 2;
    const float radius    = 3.5f;
    for (int i = 0; i < itemCount; ++i)
    {
        const float angle = XM_2PI * static_cast<float>(i) / static_cast<float>(itemCount);

        Spinner* item = Spawn<Spinner>();
        item->mesh               = assets.cubeMesh;
        item->spinSpeed          = 2.0f;
        item->transform.scale    = XMFLOAT3(0.25f, 0.25f, 0.25f);
        item->transform.position = XMFLOAT3(radius * std::sin(angle), -0.6f, radius * std::cos(angle));
        m_items.push_back(item);
    }

    // 포털: 아이템을 다 모으기 전에는 숨겨 둔다.
    Spinner* portal = Spawn<Spinner>();
    portal->mesh               = assets.cubeMesh;
    portal->spinSpeed          = 1.5f;
    portal->transform.scale    = XMFLOAT3(0.6f, 1.0f, 0.6f);
    portal->transform.position = XMFLOAT3(0.0f, 0.0f, 8.0f);
    portal->visible            = false;
    m_portal = portal;

    // 플레이어는 원점에서 시작
    m_player = Spawn<Player>(&GetCamera());
    assets.SetupCharacter(m_player);
    m_player->modelYawOffset = assets.characterYawOffset;

    char msg[96];
    sprintf_s(msg, "[Floor %d] Collect %d items, then go to the portal (+Z). N = skip\n",
              m_floor, itemCount);
    OutputDebugStringA(msg);
}

void FloorScene::Update(float dt)
{
    UpdateCameraInput();

    Scene::Update(dt);      // 플레이어, 아이템, 포털의 Update

    // --- 아이템 줍기: 가까이 가면 Destroy ---
    for (auto it = m_items.begin(); it != m_items.end(); )
    {
        if (DistanceXZ(*m_player, **it) < 0.8f)
        {
            (*it)->Destroy();           // 실제 삭제는 이번 프레임 끝에 Scene이 한다
            it = m_items.erase(it);     // 내 목록에서는 바로 빼서 다시 안 쓰게

            char msg[64];
            sprintf_s(msg, "[Floor %d] Item! %zu left\n", m_floor, m_items.size());
            OutputDebugStringA(msg);
        }
        else
        {
            ++it;
        }
    }

    // --- 아이템을 다 모으면 포털이 열린다 ---
    if (m_items.empty() && !m_portal->visible)
    {
        m_portal->visible = true;
        OutputDebugStringA("Portal opened!\n");
    }
    if (m_portal->visible && DistanceXZ(*m_player, *m_portal) < 1.0f)
        GoToNextFloor();

    // 디버그: N = 바로 다음 층
    if (Input::IsKeyPressed('N'))
        GoToNextFloor();

    // --- 카메라: 플레이어를 따라간다. F로 켜기/끄기 ---
    if (Input::IsKeyPressed('F'))
        m_cameraFollow = !m_cameraFollow;
    GetCamera().SetTarget(m_cameraFollow ? m_player->transform.position : XMFLOAT3(0.0f, 0.0f, 0.0f));
}

void FloorScene::GoToNextFloor()
{
    if (m_floor < kTopFloor)
        ChangeScene(std::make_unique<FloorScene>(m_floor + 1));
    else
        ChangeScene(std::make_unique<TitleScene>());    // 탑 정복. 나중에 결과 화면으로
}

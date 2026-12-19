#include "TitleScene.h"
#include "FloorScene.h"
#include "Camera.h"
#include "Input.h"

using namespace DirectX;

void TitleScene::OnEnter()
{
    if (GetAssets().titleTexture >= 0)
    {
        // Assets/title.png가 있으면 그 그림을 화면 전체에 깐다.
        SetBackgroundTexture(GetAssets().titleTexture);
    }
    else
    {
        // 그림이 없으면 전처럼 캐릭터가 돈다.
        Spinner* hero = Spawn<Spinner>();
        GetAssets().SetupCharacter(hero);
        hero->spinSpeed    = 0.5f;
    }

    GetCamera().SetTarget(XMFLOAT3(0.0f, 0.0f, 0.0f));
    OutputDebugStringA("[Title] Press Enter or Space to start\n");
}

void TitleScene::Update(float dt)
{
    UpdateCameraInput();
    GetCamera().Rotate(0.2f * dt, 0.0f);    // 카메라가 천천히 주위를 돈다

    Scene::Update(dt);

    if (Input::IsKeyPressed(VK_RETURN) || Input::IsKeyPressed(VK_SPACE))
        ChangeScene(std::make_unique<FloorScene>(1));
}

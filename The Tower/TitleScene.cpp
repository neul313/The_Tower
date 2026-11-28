#include "TitleScene.h"
#include "FloorScene.h"
#include "Camera.h"
#include "Input.h"

using namespace DirectX;

void TitleScene::OnEnter()
{
    if (GetAssets().titleTexture >= 0)
    {
        // 그림을 화면 전체에 깐다.
        SetBackgroundTexture(GetAssets().titleTexture);
    }
    else
    {
        // 그림이 없으면 전처럼 캐릭터가 돈다. 혹시 모르니까 대비
        Spinner* hero = Spawn<Spinner>();
        hero->mesh         = GetAssets().CharacterOrCube();
        hero->textureIndex = GetAssets().characterTexture;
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

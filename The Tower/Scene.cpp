#include "Scene.h"
#include "Camera.h"
#include "Input.h"
#include "Skeleton.h"

#include <algorithm>

// ===========================================================================
// SceneAssets
// ===========================================================================
void SceneAssets::SetupCharacter(GameObject* obj) const
{
    obj->mesh         = CharacterOrCube();
    obj->textureIndex = characterTexture;
    if (characterMesh && characterSkeleton)
    {
        obj->skeleton    = characterSkeleton;
        obj->bonePalette = characterSkeleton->bindPalette;  // 처음엔 기본 자세
    }
}

// ===========================================================================
// Scene
// ===========================================================================
void Scene::Update(float dt)
{
    // 범위 for(for (auto& o : m_objects))를 쓰면 안 된다.
    // 오브젝트가 Update 안에서 Spawn(투사체 발사 등)하면 벡터가 다시 할당돼서 반복이 깨진다.
    // 인덱스로 돌면 새로 생긴 오브젝트도 안전하게 이번 프레임에 Update된다.
    for (size_t i = 0; i < m_objects.size(); ++i)
    {
        if (!m_objects[i]->IsDestroyed())
            m_objects[i]->Update(dt);
    }
}

void Scene::RemoveDestroyed()
{
    m_objects.erase(
        std::remove_if(m_objects.begin(), m_objects.end(),
                       [](const std::unique_ptr<GameObject>& obj) { return obj->IsDestroyed(); }),
        m_objects.end());
}

void Scene::ChangeScene(std::unique_ptr<Scene> next)
{
    m_manager->ChangeScene(std::move(next));
}

void Scene::UpdateCameraInput()
{
    // (왼쪽 버튼은 나중에 공격에 쓸 거라 비워 둔다)
    if (Input::IsKeyDown(VK_RBUTTON))
    {
        const float sensitivity = 0.005f;   // 1픽셀당 회전 각도(라디안)
        m_camera->Rotate(-Input::GetMouseDeltaX() * sensitivity,
                          Input::GetMouseDeltaY() * sensitivity);
    }
    if (Input::GetWheel() != 0.0f)
        m_camera->Zoom(-Input::GetWheel() * 0.5f);  // 위로 굴리면(+) 가까워지게
}

// ===========================================================================
// SceneManager
// ===========================================================================
void SceneManager::Initialize(Camera* camera, const SceneAssets& assets)
{
    m_camera = camera;
    m_assets = assets;
}

void SceneManager::Shutdown()
{
    if (m_current) m_current->OnExit();
    m_current.reset();
    m_pending.reset();
}

void SceneManager::ChangeScene(std::unique_ptr<Scene> next)
{
    // 한 프레임에 여러 번 부르면 마지막 요청이 이긴다.
    m_pending = std::move(next);
}

void SceneManager::ApplyPendingChange()
{
    if (!m_pending) return;

    if (m_current) m_current->OnExit();
    m_current = std::move(m_pending);     // 이전 장면과 그 오브젝트들은 여기서 해제된다

    m_current->m_manager = this;
    m_current->m_camera  = m_camera;
    m_current->m_assets  = &m_assets;
    m_current->OnEnter();
}

void SceneManager::Update(float dt)
{
    ApplyPendingChange();
    if (!m_current) return;

    m_current->Update(dt);
    m_current->RemoveDestroyed();
}

#pragma once
#include "stdafx.h"
#include "GameObject.h"

#include <memory>
#include <vector>

class Camera;
class Mesh;
class Skeleton;
class SceneManager;

// 장면들이 같이 쓰는 리소스. GPU 리소스는 프레임워크가 만들고, 장면은 가리키기만 한다.
// (다음 단계에서 리소스 관리자를 만들면 GetMesh("goblin") 같은 방식으로 바뀐다)
struct SceneAssets
{
    const Mesh* cubeMesh           = nullptr;
    const Mesh* characterMesh      = nullptr;   // 모델 파일이 없으면 nullptr (스킨 메시)
    const Skeleton* characterSkeleton = nullptr; // 캐릭터 뼈 구조
    UINT        characterTexture   = 0;         // SRV 힙 칸 번호 (없으면 0 = 흰색)
    float       characterYawOffset = 0.0f;      // 모델이 처음 바라보는 방향 보정
    int         titleTexture       = -1;        // 타이틀 그림 SRV 칸 번호. 파일이 없으면 -1
    const Mesh* courtyardMesh      = nullptr;   // 배경 모델. 파일이 없으면 nullptr
    UINT        courtyardTexture   = 0;         // 배경 텍스처 칸 (없으면 0 = 흰색)
    float       courtyardMinY      = 0.0f;      // 배경 모델의 가장 낮은 y (원래 크기 기준)

    const Mesh* CharacterOrCube() const { return characterMesh ? characterMesh : cubeMesh; }

    // 오브젝트를 캐릭터로 설정한다: 메시, 텍스처, 뼈, 기본 자세 팔레트까지.
    // 캐릭터는 스킨 메시라 뼈 없이 그리면 안 되므로, 캐릭터는 항상 이 함수로 설정할 것.
    void SetupCharacter(GameObject* obj) const;
};

// ===========================================================================
// Scene: 게임의 한 화면(타이틀, 1층, 2층, 보스, 결과...).
//   자기 오브젝트를 갖고 있고, 그 오브젝트들의 로직을 돌린다.
//   그리기는 프레임워크가 GetObjects()를 받아서 한다.
//
//   새 장면 만들기
//     1) Scene을 상속
//     2) OnEnter()에서 Spawn<T>()로 오브젝트 배치
//     3) Update(dt)에서 장면 전체 규칙(클리어 조건, 다음 층 이동 등) 처리.
//        Scene::Update(dt)를 부르면 모든 오브젝트의 Update가 돈다.
//     4) 다른 장면으로 갈 때 ChangeScene(std::make_unique<다음장면>(...))
// ===========================================================================
class Scene
{
public:
    // 오브젝트 상수 버퍼 칸 수와 같다. 프레임워크가 이 크기로 상수 버퍼를 만든다.
    static constexpr UINT kMaxObjects = 256;

    virtual ~Scene() = default;

    virtual void OnEnter() {}               // 장면이 시작될 때 한 번 (오브젝트 배치)
    virtual void OnExit()  {}               // 장면이 끝날 때 한 번 (저장할 것 등)
    virtual void Update(float dt);          // 기본: 모든 오브젝트 Update
    virtual const wchar_t* GetName() const { return L"Scene"; }    // 창 제목에 표시

    const std::vector<std::unique_ptr<GameObject>>& GetObjects() const { return m_objects; }

    // 화면 전체에 깔 그림(SRV 칸 번호). -1이면 배경 그림 없음 (단색으로 지운 화면)
    int GetBackgroundTexture() const { return m_backgroundTexture; }

    // Destroy() 표시된 오브젝트를 실제로 지운다. SceneManager가 Update 뒤에 부른다.
    void RemoveDestroyed();

protected:
    // 오브젝트를 만들어 이 장면에 넣고 포인터를 돌려준다. (소유는 장면이 한다)
    //   예) Player* p = Spawn<Player>(&GetCamera());
    template <class T, class... Args>
    T* Spawn(Args&&... args)
    {
        if (m_objects.size() >= kMaxObjects)
            throw std::runtime_error("Too many GameObjects (raise Scene::kMaxObjects)");
        auto obj = std::make_unique<T>(std::forward<Args>(args)...);
        T* raw = obj.get();
        m_objects.push_back(std::move(obj));
        return raw;
    }

    // 배경 그림 지정. 3D 물체보다 먼저(뒤에) 그려진다. -1로 끈다.
    void SetBackgroundTexture(int slot) { m_backgroundTexture = slot; }

    Camera&            GetCamera() const { return *m_camera; }
    const SceneAssets& GetAssets() const { return *m_assets; }

    // 다른 장면으로 바꾼다. 바로 바뀌지 않고 다음 프레임 시작 때 바뀐다.
    void ChangeScene(std::unique_ptr<Scene> next);

    // 공용 카메라 조작: 오른쪽 버튼 드래그 = 회전, 휠 = 확대/축소
    void UpdateCameraInput();

private:
    friend class SceneManager;      // 아래 세 포인터는 SceneManager가 넣어 준다

    SceneManager*      m_manager = nullptr;
    Camera*            m_camera  = nullptr;
    const SceneAssets* m_assets  = nullptr;

    std::vector<std::unique_ptr<GameObject>> m_objects;
    int m_backgroundTexture = -1;
};

// ===========================================================================
// SceneManager: 지금 장면 하나를 들고 있다가, 요청이 오면 다음 프레임 시작 때 교체한다.
//   바로 교체하지 않는 이유: 장면의 Update 안에서 ChangeScene을 부르면
//   지금 실행 중인 그 장면이 그 자리에서 지워져 버린다.
// ===========================================================================
class SceneManager
{
public:
    void Initialize(Camera* camera, const SceneAssets& assets);
    void Shutdown();

    void ChangeScene(std::unique_ptr<Scene> next);
    void Update(float dt);      // 대기 중인 교체 적용 -> 장면 Update -> 삭제 예약 정리

    Scene* GetCurrent() const { return m_current.get(); }

private:
    void ApplyPendingChange();

    Camera*                m_camera = nullptr;
    SceneAssets            m_assets;
    std::unique_ptr<Scene> m_current;
    std::unique_ptr<Scene> m_pending;
};

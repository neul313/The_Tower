#pragma once
#include "Scene.h"

class Player;

// 탑의 한 층. 지금은 테스트용 규칙!
//   - 바닥에 있는 작은 큐브(아이템)를 전부 주우면 앞쪽(+Z)에 포털이 나타난다.
//   - 포털에 닿으면 다음 층. 꼭대기 층을 넘기면 타이틀로 돌아간다.
//   - 층이 올라갈수록 아이템이 늘어난다. (층마다 장면이 새로 만들어지는지 확인용)
// 나중에 방 배치, 몬스터 배치를 층 데이터 파일에서 읽어 오게 바꾼다.
class FloorScene : public Scene
{
public:
    static constexpr int kTopFloor = 6;

    explicit FloorScene(int floor);

    void OnEnter() override;
    void Update(float dt) override;
    const wchar_t* GetName() const override { return m_name; }

private:
    void GoToNextFloor();

    int     m_floor = 1;
    wchar_t m_name[32]{};

    Player*                  m_player = nullptr;
    GameObject*              m_portal = nullptr;
    std::vector<GameObject*> m_items;           // 아직 안 주운 아이템 (주우면 목록에서 뺀다)

    bool m_cameraFollow = true;     // F로 전환
};

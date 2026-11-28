#pragma once
#include "Scene.h"

// 타이틀: Assets/title.png를 화면 전체에 깐다. (없으면 캐릭터가 돈다) Enter 또는 Space로 1층 시작.
// (글자 그리기가 아직 없어서 안내 문구는 출력 창과 창 제목으로 대신한다)
class TitleScene : public Scene
{
public:
    void OnEnter() override;
    void Update(float dt) override;
    const wchar_t* GetName() const override { return L"Title (Enter to start)"; }
};

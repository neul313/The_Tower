#pragma once
#include "stdafx.h"

#include <initializer_list>
#include <string>
#include <vector>

class Skeleton;

// ===========================================================================
// 01.01 Animator: 스켈레탈 애니메이션 재생기 (플레이어, 몬스터 공용)
//   GameObject 쪽은 "무엇을 할지"만 정하고(Play), 재생은 Animator가 한다.
//
//   사용법
//     1) 멤버로 둔다:            Animator m_animator;
//     2) 매 프레임 뼈 구조 연결:  m_animator.SetSkeleton(skeleton);   (같으면 아무 일 없음)
//     3) 상태에 맞는 클립 요청:   m_animator.PlayAny({ "Walk", "Idle" });
//     4) 재생 + 팔레트 계산:      m_animator.Update(dt, bonePalette);
//
//   같은 클립을 매 프레임 Play해도 처음부터 다시 시작하지 않는다. (다른 클립일 때만 바뀜)
// ===========================================================================
// ===========================================================================
// 01.02 Animator: 스켈레탈 애니메이션 재생기 (플레이어, 몬스터 공용)
//   GameObject 쪽은 "무엇을 할지"만 정하고(Play, PlayOnce), 재생은 Animator가 한다.
//
//   반복 동작 : Play / PlayAny      (대기, 걷기, 달리기) - 끝나면 처음부터 다시
//   1회 동작  : PlayOnce(For)       (구르기, 공격, 피격) - 끝나면 반복 동작으로 자동 복귀
//
//   1회 동작 중에 Play를 불러도 1회 동작은 끊기지 않는다. 대신 "끝나고 돌아갈 반복 동작"이 바뀐다.
//
//   01.02 블렌딩: 동작이 바뀌는 순간의 자세를 저장해 두고, 정해진 시간 동안 새 동작으로 서서히 넘어간다.
//     - 반복 동작끼리 바뀔 때, 1회 동작이 끝나고 돌아갈 때 : blendTime
//     - 1회 동작이 시작될 때 (빠르게 반응해야 함)          : onceBlendIn
//     - 0으로 두면 블렌딩 없이 바로 바뀐다. (비교해 볼 때)
// ===========================================================================
class Animator
{
public:
    // 이 뼈 구조의 애니메이션(Skeleton::animations)을 재생한다. 바뀌면 재생 상태를 초기화한다.
    void SetSkeleton(const Skeleton* skeleton);
    const Skeleton* GetSkeleton() const { return m_skeleton; }

    bool HasClips() const;      // 재생할 클립이 하나라도 있는지

    // --- 반복 동작 ---
    // 이름에 name이 들어간 클립을 반복 재생한다. (예: "Walk" -> "Walking") 없으면 false, 현재 클립 유지.
    bool Play(const std::string& name);
    // 앞에서부터 처음 찾은 클립을 반복 재생한다. 하나도 없으면 0번 클립.
    bool PlayAny(std::initializer_list<const char*> names);
    bool PlayIndex(int index);

    // --- 1회 동작 ---
    // 이름에 name이 들어간 클립을 한 번만 재생하고, 끝나면 반복 동작으로 돌아간다. 없으면 false.
    // 이미 1회 동작 중이어도 새로 처음부터 시작한다. (막고 싶으면 부르는 쪽에서 IsPlayingOnce로 확인)
    bool  PlayOnce(const std::string& name);
    // 1회 동작을 seconds초 안에 끝나도록 빠르게(또는 느리게) 재생한다. 없으면 false.
    //   예) 1.4초짜리 구르기를 PlayOnceFor("Roll", 0.6f) -> 약 2.3배 속도로 0.6초에 끝남
    bool  PlayOnceFor(const std::string& name, float seconds);
    bool  IsPlayingOnce() const { return m_once >= 0; }
    float GetOnceDuration() const;      // 재생 중인 1회 동작의 길이(초). 없으면 0
    float GetOnceProgress() const;      // 0~1. 공격 판정 타이밍 등에 쓴다. 없으면 0

    // 시간을 진행하고 현재 자세의 뼈 최종 행렬을 outPalette에 쓴다.
    // 재생할 클립이 없으면 outPalette를 건드리지 않는다. (기본 자세 그대로)
    void Update(float dt, std::vector<DirectX::XMFLOAT4X4>& outPalette);

    // --- 상태 확인 ---
    int         GetCurrentIndex() const { return m_clip; }
    std::string GetCurrentName() const;     // 지금 화면에 나오는 클립 이름 (1회 동작 중이면 그 이름)
    float       GetTime() const { return m_time; }
    bool        IsBlending() const { return m_blendDuration > 0.0f; }   // 01.02

    float speed = 1.0f;   // 재생 속도 배율 (2.0이면 두 배 빠르게)
    float blendTime = 0.2f;   // 01.02 반복 동작 전환, 1회 동작에서 복귀할 때 섞는 시간(초)
    float onceBlendIn = 0.08f;  // 01.02 1회 동작을 시작할 때 섞는 시간(초). 짧아야 입력에 바로 반응한다

private:
    void StartBlend(float duration);    // 01.02 지금 화면의 자세를 저장하고 섞기 시작

    const Skeleton* m_skeleton = nullptr;

    int   m_clip = -1;          // 반복 동작 클립 번호. -1 = 없음
    float m_time = 0.0f;        // 반복 동작 안의 시간(초)

    int   m_once = -1;     // 1회 동작 클립 번호. -1 = 없음
    float m_onceTime = 0.0f;   // 1회 동작 안의 시간(초)
    float m_onceSpeed = 1.0f;   // 1회 동작만의 재생 속도 배율 (PlayOnceFor가 정함)

    // 01.02 블렌딩
    float m_blendElapsed = 0.0f;   // 섞기 시작하고 지난 시간
    float m_blendDuration = 0.0f;   // 섞는 전체 시간. 0이면 섞는 중이 아님

    std::vector<DirectX::XMFLOAT4X4> m_locals;      // 이번 프레임 자세 (뼈 로컬 변환)
    std::vector<DirectX::XMFLOAT4X4> m_lastLocals;  // 01.02 지난 프레임에 화면에 나온 자세
    std::vector<DirectX::XMFLOAT4X4> m_fromLocals;  // 01.02 섞기 시작할 때 저장한 자세 (여기서 출발)
};
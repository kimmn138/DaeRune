// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "DRHoverSoundTarget.generated.h"

/**
 * UI hover 음 대상 표시 (함수 없음).
 *
 * 버튼(SButton) · 체크박스 · 슬라이더는 UDRUIClickSoundSubsystem 이 Slate 위젯 종류로 알아본다.
 * 버튼 없이 마우스 hover 에 직접 반응하는 UserWidget(칩 카드 · 업그레이드 슬롯 · 스테이지 카드 등)은 종류로 알 수 없으니
 * 이 인터페이스를 붙인다 — C++ 상속 또는 WBP Class Settings > Implemented Interfaces.
 */
UINTERFACE(MinimalAPI, BlueprintType)
class UDRHoverSoundTarget : public UInterface
{
	GENERATED_BODY()
};

class DAERUNE_API IDRHoverSoundTarget
{
	GENERATED_BODY()

public:
	// 지금 hover 에 반응하는 상태인가 (C++ 위젯만 — WBP 가 붙인 인터페이스는 늘 true). 예: 업그레이드 슬롯은 칩이 꽂힌 칸만
	virtual bool WantsHoverSound() const { return true; }
};

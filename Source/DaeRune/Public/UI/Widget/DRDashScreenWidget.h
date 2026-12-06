// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "DRDashScreenWidget.generated.h"

class UImage;
class UMaterialInterface;
class UMaterialInstanceDynamic;

/**
 * 청소기 돌진 1인칭 화면 효과 (2026-12-06).
 *
 * 1인칭에서는 몸 이펙트 대신 화면 효과로 충전 · 돌진을 보여 준다 — 충전 · 돌진 중 화면 가장자리의 얇은 바람 흐름,
 * 돌진 중 집중선, 벽 · 적에 부딪힌 순간 좌우로 터지는 바람결. WBP 없이 C++ 로 트리를 만든다 (전체 화면 이미지 하나 + UI 머티리얼 M_UI_DashScreen).
 * 내 청소기(ADRRobotVacuumCharacter)가 처음 충전할 때 만들어 HUD 아래(ZOrder -2)에 깔고, 세기 0 이면 접는다.
 */
UCLASS()
class DAERUNE_API UDRDashScreenWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetMaterial(UMaterialInterface* Material);

	// EdgeWind · FocusLines = 0~1 세기, Brightness · TrailLength = 배율, FlowPhase · FocusPhase = 쌓인 위상,
	// ImpactProgress = 충돌 화면 효과 진행 0~1, ImpactStrength = 그 세기 (0 = 없음)
	void SetEffect(float EdgeWind, float FocusLines, float Brightness, float TrailLength, float FlowPhase, float FocusPhase,
		float ImpactProgress, float ImpactStrength);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UImage> ScreenImage;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ScreenMaterial;

	// 머티리얼에 넣은 화면 가로세로 비 (바뀔 때만 다시 넣는다)
	float LastAspect = 0.f;
};

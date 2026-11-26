// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "UI/Widget/DRUserWidget.h"
#include "DRDamageVignetteWidget.generated.h"

class UImage;
class UTexture2D;
class UOverlayWidgetController;

/**
 * 피격 붉은 비네트 (2026-11-26).
 *
 * 로컬 플레이어의 체력이 줄면 화면 가장자리가 잠깐 옅게 붉어진다.
 * WBP 없이 C++ 로 트리를 만든다 (전체 화면 이미지 하나 — T_UI_DamageVignette 를 화면에 늘린다).
 * ADRHUD 가 오버레이와 함께 만들어 HUD 아래(ZOrder -1)에 깔고, 같은 오버레이 컨트롤러의 체력 신호를 받는다.
 */
UCLASS()
class DAERUNE_API UDRDamageVignetteWidget : public UDRUserWidget
{
	GENERATED_BODY()

public:
	// ADRHUD 가 생성 직후 넣는다
	void Setup(UTexture2D* InTexture, const FLinearColor& InColor, float InMinOpacity, float InMaxOpacity, float InFullDamageFraction, float InFadeIn, float InHold, float InFadeOut);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void NativeDestruct() override;
	virtual void NativeWidgetControllerSet() override;

private:
	UFUNCTION()
	void HandleHealthChanged(float NewValue);

	UFUNCTION()
	void HandleMaxHealthChanged(float NewValue);

	void UnbindController();
	void SetIntensity(float Opacity);

	UPROPERTY(Transient)
	TObjectPtr<UImage> VignetteImage;

	TWeakObjectPtr<UOverlayWidgetController> BoundController;

	// 설정 (ADRHUD 가 넣는다)
	float MinOpacity = 0.25f;
	float MaxOpacity = 0.45f;
	float FullDamageFraction = 0.25f;
	float FadeInTime = 0.06f;
	float HoldTime = 0.08f;
	float FadeOutTime = 0.5f;

	// 마지막으로 받은 체력 · 최대 체력 (< 0 = 아직 없음 → 첫 값은 기준만 잡는다)
	float LastHealth = -1.f;
	float LastMaxHealth = -1.f;
	// 최대 체력이 바뀐 프레임 (오염 · 칩 · 부활로 체력이 같이 바뀌는 건 피격이 아니다)
	uint64 MaxHealthChangedFrame = 0;

	// 이번 번쩍임 세기 · 경과 시간 (< 0 = 꺼짐)
	float PeakOpacity = 0.f;
	float Elapsed = -1.f;
	float CurrentOpacity = 0.f;
};

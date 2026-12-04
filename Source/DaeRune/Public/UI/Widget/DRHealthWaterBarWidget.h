// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "UI/Widget/DRUserWidget.h"
#include "DRHealthWaterBarWidget.generated.h"

class UImage;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UTexture2D;
class UOverlayWidgetController;

/**
 * 체력/물 HUD(WBP_HealthWaterBar)의 C++ 베이스.
 *
 * 장착 칩이 최대 물을 늘리면(확장 물탱크) 물 테두리 Image_Water 를 ExpandedWaterFrame(Water_150)으로 바꾸고,
 * 칩을 빼면 디자이너에 넣어 둔 원래 테두리로 되돌린다.
 * 신호는 UOverlayWidgetController::OnWaterTankExpandedChanged — 나머지 체력/물 그래프는 BP 그대로다.
 *
 * 체력 고스트 링 (2026-11-26): 체력 링(Image_HpRingFull) 뒤에 같은 재질을 흰색으로 칠한 링을 하나 더 깔고 두 링을 함께 움직인다.
 *  - 피해: 체력 링은 바로 줄고, 흰 조각이 DamageChipHoldTime 동안 남았다가 DamageChipDrainDuration 에 걸쳐 따라 줄어든다.
 *  - 회복: 흰 링이 먼저 새 체력까지 가고, 체력 링이 HealFillDuration 에 걸쳐 따라 차오른 뒤 HealFlashDuration 동안 번쩍인다.
 * BP 그래프는 그대로 두고, BP 의 시작 게이지 연출(IsIntroShowed)이 끝난 뒤에만 BP Tick 다음에 링 값(CurrentHP)을 덮어쓴다.
 *
 * 모자 보호막 (2026-12-04): 벨보이 모자(Buff.BellBoy.Hat — 아군이 써도 된다)를 쓰고 있는 동안 체력 링 바로 위에
 * 벨보이 색 반투명 막(HatShieldMaterial)을 덮는다. 모자를 쓰면 켜지고 벗으면(막고 사라지면) 꺼진다.
 */
UCLASS()
class DAERUNE_API UDRHealthWaterBarWidget : public UDRUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void NativeDestruct() override;
	virtual void NativeWidgetControllerSet() override;

	// 물 테두리. 이름이 같으면 디자이너의 이미지가 묶인다
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Water")
	TObjectPtr<UImage> Image_Water;

	// 최대 물이 늘었을 때의 테두리 (WBP 기본값에서 Water_150 지정). 비어 있으면 바꾸지 않는다
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Water")
	TObjectPtr<UTexture2D> ExpandedWaterFrame;

	// 체력 링. BP 가 재질(MID)을 입힌다
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Health|Ghost")
	TObjectPtr<UImage> Image_HpRingFull;

	// 피해 뒤 흰 조각이 그대로 머무는 시간 (초)
	UPROPERTY(EditDefaultsOnly, Category = "Health|Ghost", meta = (ClampMin = "0.0"))
	float DamageChipHoldTime = 0.25f;

	// 흰 조각이 체력 링까지 줄어드는 시간 (초)
	UPROPERTY(EditDefaultsOnly, Category = "Health|Ghost", meta = (ClampMin = "0.01"))
	float DamageChipDrainDuration = 0.3f;

	// 회복 때 체력 링이 먼저 간 흰 링까지 차오르는 시간 (초)
	UPROPERTY(EditDefaultsOnly, Category = "Health|Ghost", meta = (ClampMin = "0.01"))
	float HealFillDuration = 0.4f;

	// 다 차오른 뒤 체력 링이 번쩍이는 시간 (초, 0 = 번쩍임 없음)
	UPROPERTY(EditDefaultsOnly, Category = "Health|Ghost", meta = (ClampMin = "0.0"))
	float HealFlashDuration = 0.2f;

	// 이만큼(최대 체력 비율) 이상 한 번에 회복했을 때만 번쩍인다 — 자연 회복(1초마다 조금씩)은 번쩍이지 않게
	UPROPERTY(EditDefaultsOnly, Category = "Health|Ghost", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HealFlashMinFraction = 0.1f;

	// 번쩍임 세기 — 링 재질 Tint 에 곱한다 (1 = 번쩍임 없음)
	UPROPERTY(EditDefaultsOnly, Category = "Health|Ghost", meta = (ClampMin = "1.0"))
	float HealFlashStrength = 2.f;

	// 흰 링 색 (링 재질 Tint). 링 그림이 하늘색(sRGB 171,247,255)이라 R 을 1 보다 크게 올려야 흰색이 된다
	UPROPERTY(EditDefaultsOnly, Category = "Health|Ghost")
	FLinearColor GhostTint = FLinearColor(2.4f, 1.08f, 1.f, 0.85f);

	// 모자 보호막 재질 (WBP 기본값에서 M_UI_HatShield). 비어 있으면 표시 없음
	UPROPERTY(EditDefaultsOnly, Category = "Health|HatShield")
	TObjectPtr<UMaterialInterface> HatShieldMaterial;

	// 체력 원 칸 대비 크기 — 1 보다 커야 링 바깥 테두리 · 빛이 칸 밖으로 나간다
	// (재질 RimRadius 0.86 × 1.2 = 링 바깥 가장자리보다 조금 바깥)
	UPROPERTY(EditDefaultsOnly, Category = "Health|HatShield", meta = (ClampMin = "1.0"))
	float HatShieldScale = 1.2f;

	// 모자를 쓸 때 나타나는 시간 (초)
	UPROPERTY(EditDefaultsOnly, Category = "Health|HatShield", meta = (ClampMin = "0.01"))
	float HatShieldFadeInDuration = 0.2f;

	// 모자가 사라질 때 꺼지는 시간 (초)
	UPROPERTY(EditDefaultsOnly, Category = "Health|HatShield", meta = (ClampMin = "0.01"))
	float HatShieldFadeOutDuration = 0.35f;

private:
	UFUNCTION()
	void HandleWaterTankExpandedChanged(bool bExpanded);

	void UnbindController();

	// ===== 체력 고스트 링 =====
	void CreateGhostRing();
	bool EnsureRingMaterials();
	void TickGhostRing(float DeltaTime);
	void SnapGhostRing(double Health);
	void ApplyRingValues();

	UPROPERTY(Transient)
	TObjectPtr<UImage> GhostRingImage;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MainRingMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> GhostRingMID;

	FLinearColor MainRingBaseTint = FLinearColor::White;

	// 실제 체력 단위 (표시 전에 ToContainerDisplayHealth 로 400 기준으로 바꾼다)
	double TargetHealth = -1.0;
	double LastMaxHealth = -1.0;
	double MainHealth = 0.0;
	double GhostHealth = 0.0;

	// 회복: 체력 링이 HealFromHealth 에서 TargetHealth 로 차오른다 (HealElapsed < 0 = 차오르는 중 아님)
	double HealFromHealth = 0.0;
	float HealElapsed = -1.f;
	// 이번 회복 묶음의 시작 체력 (차오르는 중에 또 회복되면 이어서 센다 — 번쩍임 판정용)
	double HealBurstFromHealth = 0.0;

	// 피해: 흰 조각이 머무는 남은 시간 → 줄어드는 중 (DrainElapsed < 0 = 줄어드는 중 아님)
	float ChipHoldRemaining = 0.f;
	double DrainFromHealth = 0.0;
	float DrainElapsed = -1.f;

	float FlashRemaining = 0.f;
	bool bGhostActive = false;

	// ===== 모자 보호막 =====
	void CreateHatShield();
	void TickHatShield(float DeltaTime);
	bool IsWearingBellBoyHat() const;

	UPROPERTY(Transient)
	TObjectPtr<UImage> HatShieldImage;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HatShieldMID;

	// 0 = 꺼짐 · 1 = 다 켜짐 (페이드 진행)
	float HatShieldAlpha = 0.f;
	bool bHatShieldShown = false;

	// 디자이너에 넣어 둔 원래 테두리 (칩을 뺐을 때 되돌릴 값)
	UPROPERTY(Transient)
	TObjectPtr<UObject> DefaultWaterFrame;

	TWeakObjectPtr<UOverlayWidgetController> BoundController;
};

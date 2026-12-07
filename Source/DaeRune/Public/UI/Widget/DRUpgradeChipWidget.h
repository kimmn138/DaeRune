// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "UI/Widget/DRUserWidget.h"
#include "Game/DRProgressionTypes.h"
#include "Sound/DRHoverSoundTarget.h"
#include "DRUpgradeChipWidget.generated.h"

/**
 * 업그레이드 화면 우측 칩 카드 1개의 C++ 베이스. (Plan2.md 21.7 참조)
 *
 * 뷰모델을 받아 BP 이벤트로 넘기는 것만 한다. 그리기는 WBP_UpgradeChip 이 담당한다.
 */
UCLASS(Abstract)
class DAERUNE_API UDRUpgradeChipWidget : public UDRUserWidget, public IDRHoverSoundTarget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Upgrade")
	void SetChipViewModel(const FDRChipViewModel& InViewModel);

	UPROPERTY(BlueprintReadOnly, Category = "Upgrade")
	FDRChipViewModel ViewModel;

	/**
	 * 목록에서 끌어낼 수 있는 칩인가.
	 * - 미해금 칩은 못 든다 (해금 단계 미달)
	 * - 이미 장착된 칩은 못 든다 → 좌측 슬롯에서 빼거나 옮겨야 한다
	 * - ★Plan5(스킬당1칩)★ 같은 스킬 칩이 장착돼 있으면 못 든다 → 그 칩을 먼저 해제해야 한다 (D-139)
	 *   칸이 모자란 칩(NotEnoughSlots)은 든다 — 점유 칸에 놓는 일반 교체는 그대로다.
	 */
	UFUNCTION(BlueprintPure, Category = "Upgrade")
	bool IsDraggable() const
	{
		return ViewModel.bUnlocked && !ViewModel.bEquipped
			&& ViewModel.EquipBlockReason != EDRUpgradeResult::SkillConflict;
	}

protected:
	UFUNCTION(BlueprintImplementableEvent, Category = "Upgrade")
	void OnViewModelUpdated();

	// 마우스를 올린 동안 칩 설명창을 띄운다 (화면이 마우스를 따라 놓는다)
	virtual void NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& InMouseEvent) override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	/**
	 * 마우스를 올리면 카드가 살짝 커진다 — 지금 장착할 수 있는 칩(bCanEquipNow, 카드가 어둡지 않은 칩)만.
	 * 미해금 · 장착됨 · 빈 칸 부족 · 같은 스킬 칩 장착 중이면 그대로다. 드래그 중에는 원래 크기.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Upgrade|Hover", meta = (ClampMin = "1.0", ClampMax = "1.5"))
	float HoverScale = 1.06f;

	// 원래 크기 ↔ HoverScale 에 걸리는 시간 (초)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Upgrade|Hover", meta = (ClampMin = "0.0"))
	float HoverScaleDuration = 0.08f;

private:
	void ShowTooltip();

	// 0 = 원래 크기, 1 = HoverScale
	float HoverScaleAlpha = 0.f;
};

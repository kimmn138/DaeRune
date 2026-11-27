// Copyright DaeRune


#include "UI/Widget/DRUpgradeChipWidget.h"
#include "UI/Widget/DRUpgradeScreenWidget.h"
#include "UI/Widget/DRWidgetTreeUtils.h"

void UDRUpgradeChipWidget::SetChipViewModel(const FDRChipViewModel& InViewModel)
{
	ViewModel = InViewModel;
	OnViewModelUpdated();

	// 마우스를 올려 둔 채 내용이 바뀌었다 (장착 · 해금) — 설명창도 새 내용으로
	if (IsHovered())
	{
		ShowTooltip();
	}
}

void UDRUpgradeChipWidget::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseEnter(InGeometry, InMouseEvent);
	ShowTooltip();
}

void UDRUpgradeChipWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);

	// 화면 밖(드래그 그림 등)에 놓인 칩이면 화면이 없다 — 조용히 넘어간다 (FindOwnerScreen 은 경고를 남긴다)
	if (UDRUpgradeScreenWidget* Screen = DRWidgetTree::FindOwnerScreen<UDRUpgradeScreenWidget>(this))
	{
		Screen->HideChipTooltip(this);
	}
}

void UDRUpgradeChipWidget::ShowTooltip()
{
	if (UDRUpgradeScreenWidget* Screen = DRWidgetTree::FindOwnerScreen<UDRUpgradeScreenWidget>(this))
	{
		Screen->ShowChipTooltip(this, ViewModel);
	}
}

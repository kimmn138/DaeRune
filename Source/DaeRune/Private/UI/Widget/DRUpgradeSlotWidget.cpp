// Copyright DaeRune


#include "UI/Widget/DRUpgradeSlotWidget.h"
#include "UI/Widget/DRUpgradeScreenWidget.h"
#include "UI/Widget/DRWidgetTreeUtils.h"

void UDRUpgradeSlotWidget::SetSlotViewModel(const FDRSlotViewModel& InViewModel)
{
	ViewModel = InViewModel;
	OnViewModelUpdated();

	// 마우스를 올려 둔 칸의 칩이 바뀌었다 (해제 · 교체) — 설명창도 따라간다
	if (IsHovered())
	{
		RefreshTooltip();
	}
}

void UDRUpgradeSlotWidget::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseEnter(InGeometry, InMouseEvent);
	RefreshTooltip();
}

void UDRUpgradeSlotWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);

	if (UDRUpgradeScreenWidget* Screen = DRWidgetTree::FindOwnerScreen<UDRUpgradeScreenWidget>(this))
	{
		Screen->HideChipTooltip(this);
	}
}

void UDRUpgradeSlotWidget::RefreshTooltip()
{
	UDRUpgradeScreenWidget* Screen = DRWidgetTree::FindOwnerScreen<UDRUpgradeScreenWidget>(this);
	if (!Screen) return;

	if (ViewModel.State == EDRSlotState::Occupied && !ViewModel.ChipId.IsNone())
	{
		Screen->ShowChipTooltipForChip(this, ViewModel.ChipId);
	}
	else
	{
		Screen->HideChipTooltip(this);
	}
}

// Copyright DaeRune


#include "UI/Widget/DRUpgradeScreenWidget.h"
#include "Framework/Application/SlateApplication.h"
#include "Game/DRGameInstance.h"
#include "Player/DRPlayerController.h"
#include "Player/DRPlayerState.h"
#include "Sound/DRSoundDataAsset.h"
#include "UI/Widget/DRChipTooltipWidget.h"
#include "UI/Widget/DRWidgetTreeUtils.h"
#include "DaeRune/DRLogChannels.h"

UDRUpgradeScreenWidget::UDRUpgradeScreenWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ChipTooltipClass = UDRChipTooltipWidget::StaticClass();
}

EPlayerCharacterClass UDRUpgradeScreenWidget::GetViewedClass() const
{
	// 업그레이드는 "지금 고른 로봇"에 대해서만 편집한다.
	// PlayerState 가 아직 안 붙었으면 기본값으로 폴백한다(로비 진입 직후 한 프레임).
	if (const APlayerController* PC = GetOwningPlayer())
	{
		if (const ADRPlayerState* PS = PC->GetPlayerState<ADRPlayerState>())
		{
			return PS->GetSelectedPlayerClass();
		}
	}

	return EPlayerCharacterClass::Gardener;
}

UDRGameInstance* UDRUpgradeScreenWidget::GetProgression() const
{
	return GetGameInstance<UDRGameInstance>();
}

UDRUpgradeUIStyle* UDRUpgradeScreenWidget::GetUIStyle() const
{
	const UDRGameInstance* GI = GetProgression();
	return GI ? GI->GetUpgradeUIStyle() : nullptr;
}

UDRUpgradeScreenWidget* UDRUpgradeScreenWidget::FindOwnerScreen(UWidget* From)
{
	UDRUpgradeScreenWidget* Screen = DRWidgetTree::FindOwnerScreen<UDRUpgradeScreenWidget>(From);
	if (!Screen && From)
	{
		UE_LOG(LogDR, Warning,
			TEXT("[Upgrade] %s 가 소속 업그레이드 화면을 찾지 못했습니다. 화면 밖에서 만들어졌거나 아직 부모에 붙지 않았습니다."),
			*From->GetName());
	}
	return Screen;
}

void UDRUpgradeScreenWidget::RequestClose()
{
	// 닫기는 반드시 컨트롤러를 거친다 — 입력 모드 복구와 서버 재보고가 거기 묶여 있다.
	if (ADRPlayerController* PC = GetOwningPlayer<ADRPlayerController>())
	{
		PC->CloseUpgradeScreen();
	}
}

void UDRUpgradeScreenWidget::RefreshAll()
{
	OnRefreshSlots();
	OnRefreshChips();

	if (const UDRGameInstance* GI = GetProgression())
	{
		OnCurrencyUpdated(GI->GetCurrency());
	}
}

void UDRUpgradeScreenWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (UDRGameInstance* GI = GetProgression())
	{
		GI->OnUpgradesChanged.AddDynamic(this, &UDRUpgradeScreenWidget::HandleUpgradesChanged);
		GI->OnChipPlaced.AddDynamic(this, &UDRUpgradeScreenWidget::HandleChipPlaced);
		GI->OnChipRemoved.AddDynamic(this, &UDRUpgradeScreenWidget::HandleChipRemoved);
		GI->OnSlotUnlocked.AddDynamic(this, &UDRUpgradeScreenWidget::HandleSlotUnlocked);
		GI->OnCurrencyChanged.AddDynamic(this, &UDRUpgradeScreenWidget::HandleCurrencyChanged);
	}
	else
	{
		UE_LOG(LogDR, Warning,
			TEXT("[Upgrade] 업그레이드 화면이 UDRGameInstance 를 찾지 못했습니다. 진행도 표시가 비어 있게 됩니다."));
	}

	RefreshAll();
}

void UDRUpgradeScreenWidget::NativeDestruct()
{
	// 설명창은 뷰포트에 따로 붙어 있다 — 화면과 같이 내린다
	if (ChipTooltip)
	{
		ChipTooltip->RemoveFromParent();
		ChipTooltip = nullptr;
	}
	ChipTooltipSource.Reset();

	// GameInstance 는 레벨 전환에도 살아남는다. 해제하지 않으면 죽은 위젯이 델리게이트에 남는다.
	if (UDRGameInstance* GI = GetProgression())
	{
		GI->OnUpgradesChanged.RemoveDynamic(this, &UDRUpgradeScreenWidget::HandleUpgradesChanged);
		GI->OnChipPlaced.RemoveDynamic(this, &UDRUpgradeScreenWidget::HandleChipPlaced);
		GI->OnChipRemoved.RemoveDynamic(this, &UDRUpgradeScreenWidget::HandleChipRemoved);
		GI->OnSlotUnlocked.RemoveDynamic(this, &UDRUpgradeScreenWidget::HandleSlotUnlocked);
		GI->OnCurrencyChanged.RemoveDynamic(this, &UDRUpgradeScreenWidget::HandleCurrencyChanged);
	}

	Super::NativeDestruct();
}

void UDRUpgradeScreenWidget::HandleUpgradesChanged(EPlayerCharacterClass CharacterClass)
{
	// 다른 로봇의 변경은 이 화면과 무관하다
	if (CharacterClass != GetViewedClass()) return;

	OnRefreshSlots();
	OnRefreshChips();
}

void UDRUpgradeScreenWidget::HandleChipPlaced(EPlayerCharacterClass CharacterClass, FName ChipId)
{
	if (CharacterClass != GetViewedClass()) return;

	UDRSoundDataAsset::Play2D(this, &UDRSoundDataAsset::ChipEquipSound);
}

void UDRUpgradeScreenWidget::HandleChipRemoved(EPlayerCharacterClass CharacterClass, FName ChipId)
{
	if (CharacterClass != GetViewedClass()) return;

	UDRSoundDataAsset::Play2D(this, &UDRSoundDataAsset::ChipUnequipSound);
}

void UDRUpgradeScreenWidget::HandleSlotUnlocked(EPlayerCharacterClass CharacterClass, int32 UnlockedSlots)
{
	UDRSoundDataAsset::Play2D(this, &UDRSoundDataAsset::ChipSlotUnlockSound);
}

void UDRUpgradeScreenWidget::HandleCurrencyChanged(int32 NewCurrency)
{
	OnCurrencyUpdated(NewCurrency);

	// 재화가 늘면 해금 가능해진 칸이 생기고, 줄면 반대다 → 슬롯도 함께 갱신한다
	OnRefreshSlots();
}

// ========================= 칩 설명창 =========================

void UDRUpgradeScreenWidget::ShowChipTooltip(UWidget* Source, const FDRChipViewModel& Chip)
{
	if (!Source || Chip.ChipId.IsNone() || !ChipTooltipClass) return;

	// 칩을 끄는 동안은 띄우지 않는다 (끄는 칩 그림과 겹친다)
	if (FSlateApplication::IsInitialized() && FSlateApplication::Get().IsDragDropping()) return;

	if (!ChipTooltip)
	{
		// 화면 트리가 아니라 뷰포트에 따로 붙인다 — 왼쪽 아래 체력 고리(HUD)보다 위에 그려야 한다
		ChipTooltip = CreateWidget<UDRChipTooltipWidget>(GetOwningPlayer(), ChipTooltipClass);
		if (!ChipTooltip) return;
		ChipTooltip->SetVisibility(ESlateVisibility::Collapsed);
		ChipTooltip->AddToViewport(ChipTooltipZOrder);
	}

	ChipTooltip->SetChip(Chip);
	if (!ChipTooltip->IsStyleReady()) return;

	// 칩에서 칩으로 옮길 때는 떠 있는 채로 내용만 바뀐다 (Leave → Enter 가 같은 프레임에 온다 — HideChipTooltip 참고)
	const bool bWasShowing = ChipTooltip->GetVisibility() != ESlateVisibility::Collapsed;

	// 펼치는 방향은 칩마다 한 번 정한다 — 칩 안에서 마우스가 화면 가운데 선을 넘나들어도 창이 뒤집히지 않게
	if (ChipTooltipSource.Get() != Source)
	{
		FVector2D CursorPos;
		FVector2D ScreenSize;
		if (GetCursorInScreen(CursorPos, ScreenSize))
		{
			bChipTooltipOpensLeft = CursorPos.X > ScreenSize.X * 0.5;
			bChipTooltipOpensUp = CursorPos.Y > ScreenSize.Y * 0.5;
		}
	}
	ChipTooltipSource = Source;

	ChipTooltip->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (!bWasShowing)
	{
		ChipTooltipFadeElapsed = 0.f;
		ChipTooltip->SetRenderOpacity(ChipTooltipFadeInTime > 0.f ? 0.f : 1.f);
	}

	// 새 내용의 크기로 바로 놓는다 — 안 하면 한 프레임 동안 이전 칩의 크기로 놓여 창이 튄다
	ChipTooltip->ForceLayoutPrepass();
	PlaceChipTooltip();
}

void UDRUpgradeScreenWidget::ShowChipTooltipForChip(UWidget* Source, FName ChipId)
{
	FDRChipViewModel Chip;
	const UDRGameInstance* GI = GetProgression();
	if (GI && GI->GetChipViewModel(GetViewedClass(), ChipId, Chip))
	{
		ShowChipTooltip(Source, Chip);
	}
	else
	{
		HideChipTooltip(Source);
	}
}

void UDRUpgradeScreenWidget::HideChipTooltip(UWidget* Source)
{
	// 바로 숨기지 않고 출처만 비운다 — 옆 칩으로 넘어가면 같은 프레임에 Show 가 와서 깜빡이지 않는다. 숨기는 건 틱이 한다
	if (ChipTooltipSource.Get() == Source)
	{
		ChipTooltipSource.Reset();
	}
}

void UDRUpgradeScreenWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!ChipTooltip || ChipTooltip->GetVisibility() == ESlateVisibility::Collapsed) return;

	// 마우스가 나갔거나 · 칩 목록이 다시 그려져 칩이 사라졌거나(IsHovered 가 false) · 드래그를 시작했으면 숨긴다
	const UWidget* Source = ChipTooltipSource.Get();
	const bool bDragging = FSlateApplication::IsInitialized() && FSlateApplication::Get().IsDragDropping();
	if (!Source || !Source->IsHovered() || bDragging)
	{
		CollapseChipTooltip();
		return;
	}

	if (ChipTooltipFadeElapsed >= 0.f)
	{
		ChipTooltipFadeElapsed += InDeltaTime;
		const float Alpha = ChipTooltipFadeInTime > 0.f ? FMath::Clamp(ChipTooltipFadeElapsed / ChipTooltipFadeInTime, 0.f, 1.f) : 1.f;
		ChipTooltip->SetRenderOpacity(Alpha);
		if (Alpha >= 1.f)
		{
			ChipTooltipFadeElapsed = -1.f;
		}
	}

	PlaceChipTooltip();
}

void UDRUpgradeScreenWidget::PlaceChipTooltip()
{
	FVector2D CursorPos;
	FVector2D ScreenSize;
	if (!ChipTooltip || !GetCursorInScreen(CursorPos, ScreenSize)) return;

	// 배경 그림의 그림자는 빼고 보이는 틀로 계산한다
	const FVector2D TooltipSize = ChipTooltip->GetDesiredSize();
	const FMargin Inset = ChipTooltip->GetFrameInset();
	const FVector2D FrameSize(
		TooltipSize.X - Inset.GetTotalSpaceAlong<Orient_Horizontal>(),
		TooltipSize.Y - Inset.GetTotalSpaceAlong<Orient_Vertical>());

	// 마우스에서 화면 가운데 쪽으로 펼친다
	double FrameX = bChipTooltipOpensLeft ? CursorPos.X - ChipTooltipCursorGap - FrameSize.X : CursorPos.X + ChipTooltipCursorGap;
	double FrameY = bChipTooltipOpensUp ? CursorPos.Y - ChipTooltipCursorGap - FrameSize.Y : CursorPos.Y + ChipTooltipCursorGap;

	// 틀 전체가 화면 안에 보이게 민다 (창이 화면보다 크면 왼쪽 · 위에 붙인다)
	const double Margin = ChipTooltipScreenMargin;
	FrameX = FMath::Max(Margin, FMath::Min(FrameX, ScreenSize.X - Margin - FrameSize.X));
	FrameY = FMath::Max(Margin, FMath::Min(FrameY, ScreenSize.Y - Margin - FrameSize.Y));

	ChipTooltip->SetPositionInViewport(FVector2D(FrameX - Inset.Left, FrameY - Inset.Top), /*bRemoveDPIScale*/ false);
}

void UDRUpgradeScreenWidget::CollapseChipTooltip()
{
	ChipTooltipSource.Reset();
	ChipTooltipFadeElapsed = -1.f;
	if (ChipTooltip)
	{
		ChipTooltip->SetVisibility(ESlateVisibility::Collapsed);
	}
}

bool UDRUpgradeScreenWidget::GetCursorInScreen(FVector2D& OutCursor, FVector2D& OutScreenSize) const
{
	if (!FSlateApplication::IsInitialized()) return false;

	// 이 화면은 뷰포트 전체를 덮는다 — 화면 로컬 좌표 = 설명창의 뷰포트 좌표 (둘 다 DPI 배율이 빠진 단위)
	const FGeometry& Geometry = GetCachedGeometry();
	OutScreenSize = Geometry.GetLocalSize();
	if (OutScreenSize.X <= 0.0 || OutScreenSize.Y <= 0.0) return false;

	OutCursor = Geometry.AbsoluteToLocal(FSlateApplication::Get().GetCursorPos());
	return true;
}

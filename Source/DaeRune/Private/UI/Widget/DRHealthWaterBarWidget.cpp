// Copyright DaeRune


#include "UI/Widget/DRHealthWaterBarWidget.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Blueprint/WidgetTree.h"
#include "DRGameplayTags.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerState.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/DRHealthUILibrary.h"
#include "UI/WidgetController/OverlayWidgetController.h"

namespace
{
	// 링 재질의 채움 값 (400 기준 표시 체력 — M_UI_HP_RingFill 이 × 1/400 한다) · 색
	const FName RingFillParam(TEXT("CurrentHP"));
	const FName RingTintParam(TEXT("Tint"));

	// 모자 보호막 재질(M_UI_HatShield)의 전체 투명도 — 페이드에 쓴다
	const FName HatShieldOpacityParam(TEXT("Opacity"));

	// WBP 그래프 변수 (체력 값의 원본은 BP 가 컨트롤러에서 받아 둔다)
	bool ReadBPNumber(const UObject* Obj, FName Name, double& Out)
	{
		if (const FNumericProperty* Prop = FindFProperty<FNumericProperty>(Obj->GetClass(), Name))
		{
			const void* Ptr = Prop->ContainerPtrToValuePtr<void>(Obj);
			Out = Prop->IsFloatingPoint() ? Prop->GetFloatingPointPropertyValue(Ptr) : double(Prop->GetSignedIntPropertyValue(Ptr));
			return true;
		}
		return false;
	}

	bool ReadBPBool(const UObject* Obj, FName Name, bool bDefault)
	{
		if (const FBoolProperty* Prop = FindFProperty<FBoolProperty>(Obj->GetClass(), Name))
		{
			return Prop->GetPropertyValue_InContainer(Obj);
		}
		return bDefault;
	}

	float EaseOutCubic(float T)
	{
		const float U = 1.f - FMath::Clamp(T, 0.f, 1.f);
		return 1.f - U * U * U;
	}
}

void UDRHealthWaterBarWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (Image_Water)
	{
		DefaultWaterFrame = Image_Water->GetBrush().GetResourceObject();
	}

	CreateGhostRing();
	CreateHatShield();
}

void UDRHealthWaterBarWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	// BP Tick 이 먼저 링 값을 쓰고(시작 게이지 연출), 그 뒤에 덮어쓴다
	Super::NativeTick(MyGeometry, InDeltaTime);

	TickGhostRing(InDeltaTime);
	TickHatShield(InDeltaTime);
}

void UDRHealthWaterBarWidget::NativeDestruct()
{
	UnbindController();

	Super::NativeDestruct();
}

void UDRHealthWaterBarWidget::NativeWidgetControllerSet()
{
	UnbindController();

	UOverlayWidgetController* Overlay = Cast<UOverlayWidgetController>(WidgetController);
	if (!Overlay) return;

	Overlay->OnWaterTankExpandedChanged.AddUniqueDynamic(this, &UDRHealthWaterBarWidget::HandleWaterTankExpandedChanged);
	BoundController = Overlay;

	// 컨트롤러가 초기값을 이미 방송했을 수도 있으니 지금 상태로 한 번 칠한다
	HandleWaterTankExpandedChanged(Overlay->IsWaterTankExpanded());
}

void UDRHealthWaterBarWidget::UnbindController()
{
	if (UOverlayWidgetController* Old = BoundController.Get())
	{
		Old->OnWaterTankExpandedChanged.RemoveDynamic(this, &UDRHealthWaterBarWidget::HandleWaterTankExpandedChanged);
	}
	BoundController.Reset();
}

void UDRHealthWaterBarWidget::HandleWaterTankExpandedChanged(bool bExpanded)
{
	if (!Image_Water || !ExpandedWaterFrame) return;

	UObject* Frame = bExpanded ? ExpandedWaterFrame.Get() : DefaultWaterFrame.Get();
	if (Frame && Image_Water->GetBrush().GetResourceObject() != Frame)
	{
		// 브러시 크기(ImageSize)는 그대로 두고 그림만 바꾼다 — Water_150 은 기존 테두리와 같은 529px
		Image_Water->SetBrushResourceObject(Frame);
	}
}

// ================= 체력 고스트 링 =================

void UDRHealthWaterBarWidget::CreateGhostRing()
{
	if (!Image_HpRingFull || !WidgetTree || GhostRingImage) return;

	UPanelWidget* Parent = Image_HpRingFull->GetParent();
	if (!Parent) return;

	// 체력 링 바로 아래(앞 순서)에 같은 슬롯 설정으로 끼운다 — 흰 링은 체력 링이 덮지 않은 부분만 보인다
	GhostRingImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Image_HpRingGhost"));
	GhostRingImage->SetVisibility(ESlateVisibility::Hidden);
	Parent->InsertChildAt(Parent->GetChildIndex(Image_HpRingFull), GhostRingImage, Image_HpRingFull->Slot);
}

bool UDRHealthWaterBarWidget::EnsureRingMaterials()
{
	if (!Image_HpRingFull || !GhostRingImage) return false;

	// BP 가 WidgetControllerSet 에서 재질(HealthRing MID)을 입힌다. 바뀌면 다시 잡는다
	UMaterialInstanceDynamic* MainMID = Cast<UMaterialInstanceDynamic>(Image_HpRingFull->GetBrush().GetResourceObject());
	if (!MainMID) return false;

	if (MainMID != MainRingMID)
	{
		MainRingMID = MainMID;
		MainRingMID->GetVectorParameterValue(FHashedMaterialParameterInfo(RingTintParam), MainRingBaseTint);

		GhostRingMID = UMaterialInstanceDynamic::Create(MainMID->Parent, this);
		GhostRingMID->SetVectorParameterValue(RingTintParam, GhostTint);

		// 그림 크기 · 그리기 방식은 체력 링 브러시를 그대로 쓰고 재질과 색만 바꾼다 (오염 보라색 브러시 틴트는 받지 않는다)
		FSlateBrush GhostBrush = Image_HpRingFull->GetBrush();
		GhostBrush.SetResourceObject(GhostRingMID);
		GhostBrush.TintColor = FSlateColor(FLinearColor::White);
		GhostRingImage->SetBrush(GhostBrush);
	}
	return GhostRingMID != nullptr;
}

void UDRHealthWaterBarWidget::SnapGhostRing(double Health)
{
	TargetHealth = MainHealth = GhostHealth = Health;
	HealElapsed = -1.f;
	DrainElapsed = -1.f;
	ChipHoldRemaining = 0.f;
	FlashRemaining = 0.f;
}

void UDRHealthWaterBarWidget::TickGhostRing(float DeltaTime)
{
	if (!EnsureRingMaterials()) return;

	double Health = 0.0, MaxHealth = 0.0;
	if (!ReadBPNumber(this, TEXT("Health"), Health) || !ReadBPNumber(this, TEXT("MaxHealth"), MaxHealth) || MaxHealth <= 0.0)
	{
		return;
	}

	// 시작 게이지 연출 중에는 BP 가 링을 그린다 · 최대 체력이 바뀌면(오염 · 칩 · 부활) 연출 없이 맞춘다
	const bool bIntroDone = ReadBPBool(this, TEXT("IsIntroShowed"), true);
	if (!bIntroDone || !FMath::IsNearlyEqual(MaxHealth, LastMaxHealth) || TargetHealth < 0.0)
	{
		LastMaxHealth = MaxHealth;
		SnapGhostRing(Health);
		if (bGhostActive)
		{
			bGhostActive = false;
			GhostRingImage->SetVisibility(ESlateVisibility::Hidden);
		}
		if (!bIntroDone) return;
	}

	if (!FMath::IsNearlyEqual(Health, TargetHealth))
	{
		if (Health < MainHealth)
		{
			// 피해 — 체력 링은 바로, 흰 조각은 남아 있다가 따라온다 (이어서 맞으면 머무는 시간을 다시 센다)
			GhostHealth = FMath::Max(GhostHealth, MainHealth);
			MainHealth = Health;
			HealElapsed = -1.f;
			FlashRemaining = 0.f;
			ChipHoldRemaining = DamageChipHoldTime;
			DrainElapsed = -1.f;
		}
		else
		{
			// 회복 — 흰 링이 먼저 가고 체력 링이 차오른다
			GhostHealth = FMath::Max(GhostHealth, Health);
			if (HealElapsed < 0.f)
			{
				HealBurstFromHealth = MainHealth;
			}
			HealFromHealth = MainHealth;
			HealElapsed = 0.f;
		}
		TargetHealth = Health;
	}

	if (HealElapsed >= 0.f)
	{
		HealElapsed += DeltaTime;
		const float T = HealElapsed / FMath::Max(HealFillDuration, 0.01f);
		MainHealth = FMath::Lerp(HealFromHealth, TargetHealth, double(EaseOutCubic(T)));
		if (T >= 1.f)
		{
			MainHealth = TargetHealth;
			HealElapsed = -1.f;
			if (TargetHealth - HealBurstFromHealth >= HealFlashMinFraction * LastMaxHealth)
			{
				FlashRemaining = HealFlashDuration;
			}
		}
	}

	if (GhostHealth > MainHealth)
	{
		if (ChipHoldRemaining > 0.f)
		{
			ChipHoldRemaining -= DeltaTime;
		}
		else if (HealElapsed < 0.f)
		{
			if (DrainElapsed < 0.f)
			{
				DrainElapsed = 0.f;
				DrainFromHealth = GhostHealth;
			}
			DrainElapsed += DeltaTime;
			const float T = DrainElapsed / FMath::Max(DamageChipDrainDuration, 0.01f);
			GhostHealth = FMath::Lerp(DrainFromHealth, MainHealth, double(FMath::InterpEaseInOut(0.f, 1.f, FMath::Clamp(T, 0.f, 1.f), 2.f)));
			if (T >= 1.f)
			{
				GhostHealth = MainHealth;
				DrainElapsed = -1.f;
			}
		}
	}
	else
	{
		GhostHealth = MainHealth;
		DrainElapsed = -1.f;
	}

	if (FlashRemaining > 0.f)
	{
		FlashRemaining = FMath::Max(0.f, FlashRemaining - DeltaTime);
	}

	ApplyRingValues();
}

void UDRHealthWaterBarWidget::ApplyRingValues()
{
	MainRingMID->SetScalarParameterValue(RingFillParam, UDRHealthUILibrary::ToContainerDisplayHealth(this, MainHealth, LastMaxHealth));
	GhostRingMID->SetScalarParameterValue(RingFillParam, UDRHealthUILibrary::ToContainerDisplayHealth(this, GhostHealth, LastMaxHealth));

	// 다 찬 순간 가장 밝고 (1 - t)² 로 꺼진다
	const float FlashAlpha = HealFlashDuration > 0.f ? FMath::Square(FlashRemaining / HealFlashDuration) : 0.f;
	const float FlashScale = FMath::Lerp(1.f, HealFlashStrength, FlashAlpha);
	MainRingMID->SetVectorParameterValue(RingTintParam, FLinearColor(MainRingBaseTint.R * FlashScale, MainRingBaseTint.G * FlashScale, MainRingBaseTint.B * FlashScale, MainRingBaseTint.A));

	// 체력 링의 시작 연출 · 투명도를 따라간다
	const bool bShowGhost = GhostHealth > MainHealth + 0.01;
	if (bShowGhost != bGhostActive)
	{
		bGhostActive = bShowGhost;
		GhostRingImage->SetVisibility(bShowGhost ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	if (bShowGhost)
	{
		GhostRingImage->SetRenderOpacity(Image_HpRingFull->GetRenderOpacity());
	}
}

// ================= 모자 보호막 =================

void UDRHealthWaterBarWidget::CreateHatShield()
{
	if (!Image_HpRingFull || !WidgetTree || !HatShieldMaterial || HatShieldImage) return;

	UPanelWidget* Parent = Image_HpRingFull->GetParent();
	if (!Parent) return;

	HatShieldMID = UMaterialInstanceDynamic::Create(HatShieldMaterial, this);
	HatShieldMID->SetScalarParameterValue(HatShieldOpacityParam, 0.f);

	// 체력 링 바로 다음(위)에 같은 슬롯 설정(칸 가득)으로 끼운다 — 원판 · 링은 덮고, 그 뒤 순서의 체력 숫자 등은 막 위에 남는다.
	// 링 바깥 테두리 · 빛이 칸 밖으로 나가게 그림만 키운다 (가운데 기준)
	HatShieldImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Image_HatShield"));
	FSlateBrush Brush;
	Brush.SetResourceObject(HatShieldMID);
	Brush.DrawAs = ESlateBrushDrawType::Image;
	HatShieldImage->SetBrush(Brush);
	HatShieldImage->SetRenderScale(FVector2D(HatShieldScale));
	HatShieldImage->SetVisibility(ESlateVisibility::Hidden);
	Parent->InsertChildAt(Parent->GetChildIndex(Image_HpRingFull) + 1, HatShieldImage, Image_HpRingFull->Slot);
}

bool UDRHealthWaterBarWidget::IsWearingBellBoyHat() const
{
	// 플레이어 ASC 는 PlayerState 에 있다 (부활 · 캐릭터 교체에도 같은 것). 모자 GE 는 Mixed 복제라 주인 클라에도 태그가 온다
	APlayerState* PS = GetOwningPlayerState();
	const UAbilitySystemComponent* ASC = PS ? UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(PS) : nullptr;
	return ASC && ASC->HasMatchingGameplayTag(FDRGameplayTags::Get().Buff_BellBoy_Hat);
}

void UDRHealthWaterBarWidget::TickHatShield(float DeltaTime)
{
	if (!HatShieldImage || !HatShieldMID) return;

	const bool bHat = IsWearingBellBoyHat();
	const float Duration = bHat ? HatShieldFadeInDuration : HatShieldFadeOutDuration;
	HatShieldAlpha = FMath::Clamp(HatShieldAlpha + (bHat ? 1.f : -1.f) * DeltaTime / FMath::Max(Duration, 0.01f), 0.f, 1.f);

	const bool bShow = HatShieldAlpha > 0.f;
	if (bShow != bHatShieldShown)
	{
		bHatShieldShown = bShow;
		HatShieldImage->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	if (!bShow) return;

	HatShieldMID->SetScalarParameterValue(HatShieldOpacityParam, EaseOutCubic(HatShieldAlpha));
	// 체력 링의 시작 연출 · 투명도를 따라간다
	HatShieldImage->SetRenderOpacity(Image_HpRingFull->GetRenderOpacity());
}

// Copyright DaeRune


#include "UI/Widget/DRDamageVignetteWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "UI/WidgetController/OverlayWidgetController.h"

void UDRDamageVignetteWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// WBP 가 없으니 트리를 직접 만든다 — 화면 전체를 덮는 이미지 하나 (뷰포트에 넣으면 전체 화면으로 늘어난다)
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		VignetteImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Image_DamageVignette"));
		WidgetTree->RootWidget = VignetteImage;
	}

	SetVisibility(ESlateVisibility::HitTestInvisible);
	SetIntensity(0.f);
}

void UDRDamageVignetteWidget::Setup(UTexture2D* InTexture, const FLinearColor& InColor, float InMinOpacity, float InMaxOpacity, float InFullDamageFraction, float InFadeIn, float InHold, float InFadeOut)
{
	MinOpacity = InMinOpacity;
	MaxOpacity = FMath::Max(InMaxOpacity, InMinOpacity);
	FullDamageFraction = FMath::Max(InFullDamageFraction, KINDA_SMALL_NUMBER);
	FadeInTime = FMath::Max(InFadeIn, 0.f);
	HoldTime = FMath::Max(InHold, 0.f);
	FadeOutTime = FMath::Max(InFadeOut, 0.01f);

	if (VignetteImage)
	{
		if (InTexture)
		{
			VignetteImage->SetBrushFromTexture(InTexture);
		}
		VignetteImage->SetColorAndOpacity(InColor);
	}
}

void UDRDamageVignetteWidget::NativeDestruct()
{
	UnbindController();

	Super::NativeDestruct();
}

void UDRDamageVignetteWidget::NativeWidgetControllerSet()
{
	UnbindController();

	UOverlayWidgetController* Overlay = Cast<UOverlayWidgetController>(WidgetController);
	if (!Overlay) return;

	Overlay->OnHealthChanged.AddUniqueDynamic(this, &UDRDamageVignetteWidget::HandleHealthChanged);
	Overlay->OnMaxHealthChanged.AddUniqueDynamic(this, &UDRDamageVignetteWidget::HandleMaxHealthChanged);
	BoundController = Overlay;

	// 컨트롤러가 바뀌면(부활 · 재빙의) 다음 값부터 다시 기준을 잡는다
	LastHealth = -1.f;
	LastMaxHealth = -1.f;
}

void UDRDamageVignetteWidget::UnbindController()
{
	if (UOverlayWidgetController* Old = BoundController.Get())
	{
		Old->OnHealthChanged.RemoveDynamic(this, &UDRDamageVignetteWidget::HandleHealthChanged);
		Old->OnMaxHealthChanged.RemoveDynamic(this, &UDRDamageVignetteWidget::HandleMaxHealthChanged);
	}
	BoundController.Reset();
}

void UDRDamageVignetteWidget::HandleMaxHealthChanged(float NewValue)
{
	if (!FMath::IsNearlyEqual(NewValue, LastMaxHealth))
	{
		MaxHealthChangedFrame = GFrameCounter;
	}
	LastMaxHealth = NewValue;
}

void UDRDamageVignetteWidget::HandleHealthChanged(float NewValue)
{
	const float Previous = LastHealth;
	LastHealth = NewValue;

	if (Previous < 0.f || LastMaxHealth <= 0.f) return;
	if (MaxHealthChangedFrame == GFrameCounter) return;

	const float Damage = Previous - NewValue;
	if (Damage < 0.5f) return;

	// 작은 피해는 MinOpacity, 최대 체력의 FullDamageFraction 이상이면 MaxOpacity
	const float Alpha = FMath::Clamp(Damage / (LastMaxHealth * FullDamageFraction), 0.f, 1.f);
	const float NewPeak = FMath::Lerp(MinOpacity, MaxOpacity, Alpha);

	// 연달아 맞으면 지금 보이는 세기에서 이어서 다시 올라간다 (갑자기 꺼졌다 켜지지 않게)
	PeakOpacity = FMath::Max(NewPeak, CurrentOpacity);
	Elapsed = FadeInTime * (PeakOpacity > 0.f ? CurrentOpacity / PeakOpacity : 0.f);
}

void UDRDamageVignetteWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (Elapsed < 0.f) return;

	Elapsed += InDeltaTime;

	float Envelope;
	if (Elapsed < FadeInTime)
	{
		Envelope = Elapsed / FadeInTime;
	}
	else if (Elapsed < FadeInTime + HoldTime)
	{
		Envelope = 1.f;
	}
	else
	{
		const float T = (Elapsed - FadeInTime - HoldTime) / FadeOutTime;
		Envelope = FMath::Square(1.f - FMath::Clamp(T, 0.f, 1.f));
		if (T >= 1.f)
		{
			Elapsed = -1.f;
		}
	}

	SetIntensity(PeakOpacity * Envelope);
}

void UDRDamageVignetteWidget::SetIntensity(float Opacity)
{
	CurrentOpacity = Opacity;
	SetRenderOpacity(Opacity);
}

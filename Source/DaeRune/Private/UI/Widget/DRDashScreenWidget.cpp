// Copyright DaeRune


#include "UI/Widget/DRDashScreenWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace DRDashScreen
{
	// M_UI_DashScreen 파라미터 이름 (Saved/DRFX/scripts/build_dash_screen.txt 와 함께 바꾼다)
	const FName EdgeWind(TEXT("EdgeWind"));
	const FName FocusLines(TEXT("FocusLines"));
	const FName Brightness(TEXT("Brightness"));
	const FName TrailLength(TEXT("TrailLength"));
	const FName FlowPhase(TEXT("FlowPhase"));
	const FName FocusPhase(TEXT("FocusPhase"));
	const FName ImpactProgress(TEXT("ImpactProgress"));
	const FName ImpactStrength(TEXT("ImpactStrength"));
	const FName Aspect(TEXT("Aspect"));
}

void UDRDashScreenWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// WBP 가 없으니 트리를 직접 만든다 — 화면 전체를 덮는 이미지 하나 (뷰포트에 넣으면 전체 화면으로 늘어난다)
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		ScreenImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Image_DashScreen"));
		WidgetTree->RootWidget = ScreenImage;
	}

	SetVisibility(ESlateVisibility::Collapsed);
}

void UDRDashScreenWidget::SetMaterial(UMaterialInterface* Material)
{
	if (!ScreenImage || !Material) return;

	ScreenMaterial = UMaterialInstanceDynamic::Create(Material, this);
	ScreenImage->SetBrushFromMaterial(ScreenMaterial);
	LastAspect = 0.f;
}

void UDRDashScreenWidget::SetEffect(float EdgeWind, float FocusLines, float Brightness, float TrailLength, float FlowPhase, float FocusPhase,
	float ImpactProgress, float ImpactStrength)
{
	if (!ScreenMaterial) return;

	ScreenMaterial->SetScalarParameterValue(DRDashScreen::EdgeWind, EdgeWind);
	ScreenMaterial->SetScalarParameterValue(DRDashScreen::FocusLines, FocusLines);
	ScreenMaterial->SetScalarParameterValue(DRDashScreen::Brightness, Brightness);
	ScreenMaterial->SetScalarParameterValue(DRDashScreen::TrailLength, TrailLength);
	ScreenMaterial->SetScalarParameterValue(DRDashScreen::FlowPhase, FlowPhase);
	ScreenMaterial->SetScalarParameterValue(DRDashScreen::FocusPhase, FocusPhase);
	ScreenMaterial->SetScalarParameterValue(DRDashScreen::ImpactProgress, ImpactProgress);
	ScreenMaterial->SetScalarParameterValue(DRDashScreen::ImpactStrength, ImpactStrength);
}

void UDRDashScreenWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// 결이 화면 비에 맞춰 둥글게 퍼지도록 (16:9 에서 찌그러진 타원이 되지 않게)
	const FVector2D Size = MyGeometry.GetLocalSize();
	if (ScreenMaterial && Size.X > 1.f && Size.Y > 1.f)
	{
		const float Aspect = static_cast<float>(Size.X / Size.Y);
		if (!FMath::IsNearlyEqual(Aspect, LastAspect, 0.001f))
		{
			ScreenMaterial->SetScalarParameterValue(DRDashScreen::Aspect, Aspect);
			LastAspect = Aspect;
		}
	}
}

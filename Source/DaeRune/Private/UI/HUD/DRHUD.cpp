// Copyright DaeRune


#include "UI/HUD/DRHUD.h"
#include "UI/Widget/DRUserWidget.h"
#include "UI/Widget/DRDamageVignetteWidget.h"
#include "Engine/Texture2D.h"
#include "UObject/ConstructorHelpers.h"
#include "UI/WidgetController/OverlayWidgetController.h"
#include "AbilitySystem/DRAbilitySystemLibrary.h"
#include "Blueprint/UserWidget.h"
#include "Player/DRPlayerState.h"

ADRHUD::ADRHUD()
{
	// C++ 만 참조하는 그림이라 폴더가 DirectoriesToAlwaysCook 에 있다
	static ConstructorHelpers::FObjectFinder<UTexture2D> VignetteTexture(
		TEXT("/Game/Blueprints/UI/DamageVignette/T_UI_DamageVignette.T_UI_DamageVignette"));
	if (VignetteTexture.Succeeded())
	{
		DamageVignetteTexture = VignetteTexture.Object;
	}
}

UOverlayWidgetController* ADRHUD::GetOverlayWidgetController(const FWidgetControllerParams& WCParams)
{
	// 싱글톤 패턴: 한 번만 생성하고 재사용
	if (OverlayWidgetController == nullptr)
	{
		// 컨트롤러 생성 및 초기화
		OverlayWidgetController = NewObject<UOverlayWidgetController>(this, OverlayWidgetControllerClass);
		OverlayWidgetController->SetWidgetControllerParams(WCParams);
		OverlayWidgetController->BindCallbacksToDependencies();
	}
	return OverlayWidgetController;
}

void ADRHUD::InitOverlay(APlayerController* PC, APlayerState* PS, UAbilitySystemComponent* ASC, UAttributeSet* AS)
{
	const ADRPlayerState* DRPS = Cast<ADRPlayerState>(PS);
	const EPlayerCharacterClass CharacterClass = DRPS ? DRPS->GetSelectedPlayerClass() : EPlayerCharacterClass::Count;

	// 이미 오버레이가 존재하면 리턴 (중복 생성 방지)
	if (OverlayWidget)
	{
		// 같은 PlayerState 로 몸만 바뀌었다 (로비 캐릭터 선택 장치) — 클래스별 HUD 를 다시 보낸다.
		// 어빌리티 아이콘은 새 어빌리티가 들어오면 AbilitiesGivenDelegate 가 한 번 더 보낸다
		if (OverlayWidgetController && CharacterClass != OverlayCharacterClass && CharacterClass != EPlayerCharacterClass::Count)
		{
			OverlayCharacterClass = CharacterClass;
			OverlayWidgetController->BroadcastInitialValues();
			OverlayWidgetController->BroadcastSkillIconWidgetClass();
			OverlayWidgetController->BroadcastCrosshairImages();
			OverlayWidgetController->BroadcastAbilityInfo();
		}
		return;
	}
	OverlayCharacterClass = CharacterClass;

	// 블루프린트 클래스 설정 확인
	checkf(OverlayWidgetClass, TEXT("Overlay Widget Class uninitialized, please fill out BP_DRHUD"));
	checkf(OverlayWidgetControllerClass, TEXT("Overlay Widget Controller Class uninitialized, please fill out BP_DRHUD"));

	// 위젯 생성
	UUserWidget* Widget = CreateWidget<UUserWidget>(GetWorld(), OverlayWidgetClass);
	OverlayWidget = Cast<UDRUserWidget>(Widget);

	// WidgetController 파라미터 구성
	const FWidgetControllerParams WidgetControllerParams(PC, PS, ASC, AS);
	UOverlayWidgetController* WidgetController = GetOverlayWidgetController(WidgetControllerParams);

	// 위젯과 컨트롤러 연결
	OverlayWidget->SetWidgetController(WidgetController);
	// 피격 비네트 — 초기값 방송 전에 연결해 첫 체력을 기준으로 잡는다
	CreateDamageVignette(WidgetController);
	// 초기 값들을 UI에 브로드캐스트
	WidgetController->BroadcastInitialValues();
	// 캐릭터 클래스에 맞는 스킬아이콘 위젯 브로드캐스트
	WidgetController->BroadcastSkillIconWidgetClass();
	// 캐릭터 클래스에 맞는 조준선 텍스처 세트 브로드캐스트
	WidgetController->BroadcastCrosshairImages();
	// 어빌리티 아이콘 갱신 (위젯 컨트롤러 할당 후 호출하여 소실 방지)
	WidgetController->BroadcastAbilityInfo();
	// 화면에 위젯 추가
	Widget->AddToViewport();
}

void ADRHUD::CreateDamageVignette(UOverlayWidgetController* WidgetController)
{
	if (DamageVignetteWidget || !DamageVignetteTexture) return;

	DamageVignetteWidget = CreateWidget<UDRDamageVignetteWidget>(GetOwningPlayerController(), UDRDamageVignetteWidget::StaticClass());
	if (!DamageVignetteWidget) return;

	DamageVignetteWidget->Setup(DamageVignetteTexture, DamageVignetteColor, DamageVignetteMinOpacity, DamageVignetteMaxOpacity,
		DamageVignetteFullDamageFraction, DamageVignetteFadeIn, DamageVignetteHold, DamageVignetteFadeOut);
	DamageVignetteWidget->SetWidgetController(WidgetController);

	// HUD(ZOrder 0) 아래 — 체력 · 조준선이 붉은 막에 덮이지 않게
	DamageVignetteWidget->AddToViewport(-1);
}

void ADRHUD::ReleaseOverlayWidgetController()
{
	if (OverlayWidgetController)
	{
		OverlayWidgetController->UnbindAllDelegates();
		OverlayWidgetController = nullptr;
	}
}

void ADRHUD::RebindOverlay(APlayerController* PC, APlayerState* PS, UAbilitySystemComponent* ASC, UAttributeSet* AS)
{
	ReleaseOverlayWidgetController();

	// 새로운 파라미터로 WidgetController 생성
	const FWidgetControllerParams WidgetControllerParams(PC, PS, ASC, AS);
	UOverlayWidgetController* WidgetController = GetOverlayWidgetController(WidgetControllerParams);

	// 기존 위젯에 새 컨트롤러 연결
	if (DamageVignetteWidget)
	{
		DamageVignetteWidget->SetWidgetController(WidgetController);
	}

	if (OverlayWidget)
	{
		OverlayWidget->SetWidgetController(WidgetController);
		WidgetController->BroadcastInitialValues();
		WidgetController->BroadcastSkillIconWidgetClass();
		WidgetController->BroadcastCrosshairImages();
		WidgetController->BroadcastAbilityInfo();
	}
}

void ADRHUD::RemoveOverlay()
{
	if (OverlayWidget)
	{
		OverlayWidget->RemoveFromParent();
		OverlayWidget = nullptr;
	}

	ReleaseOverlayWidgetController();

	if (DamageVignetteWidget)
	{
		DamageVignetteWidget->RemoveFromParent();
		DamageVignetteWidget = nullptr;
	}

	if (CharacterInfoWidget)
	{
		CharacterInfoWidget->RemoveFromParent();
		CharacterInfoWidget = nullptr;
	}
	bHasCachedCharacterInfoClass = false;
}

void ADRHUD::ShowCharacterInfo(EPlayerCharacterClass CharacterClass)
{
	// 캐싱된 위젯이 다른 클래스용이면 제거 후 재생성
	if (CharacterInfoWidget && bHasCachedCharacterInfoClass && CachedCharacterInfoClass != CharacterClass)
	{
		CharacterInfoWidget->RemoveFromParent();
		CharacterInfoWidget = nullptr;
	}

	if (CharacterInfoWidget == nullptr)
	{
		TSubclassOf<UUserWidget> WidgetClass = UDRAbilitySystemLibrary::GetCharacterInfoWidgetClass(this, CharacterClass);
		if (WidgetClass == nullptr) return;

		APlayerController* PC = GetOwningPlayerController();
		if (PC == nullptr) return;

		CharacterInfoWidget = CreateWidget<UUserWidget>(PC, WidgetClass);
		if (CharacterInfoWidget == nullptr) return;

		CachedCharacterInfoClass = CharacterClass;
		bHasCachedCharacterInfoClass = true;
		CharacterInfoWidget->AddToViewport(100);
	}
	else
	{
		CharacterInfoWidget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
}

void ADRHUD::HideCharacterInfo()
{
	if (CharacterInfoWidget)
	{
		CharacterInfoWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
}

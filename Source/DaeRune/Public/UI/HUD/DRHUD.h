// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "AbilitySystem/Data/CharacterClassInfo.h"
#include "DRHUD.generated.h"

class UAttributeSet;
class UAbilitySystemComponent;
class UOverlayWidgetController;
class UDRUserWidget;
class UDRDamageVignetteWidget;
class UTexture2D;
class UUserWidget;
struct FWidgetControllerParams;

/**
 * DaeRune 메인 HUD 클래스
 */
UCLASS()
class DAERUNE_API ADRHUD : public AHUD
{
	GENERATED_BODY()
	
public:
	ADRHUD();

	// OverlayWidgetController 접근자 (싱글톤 패턴)
	UOverlayWidgetController* GetOverlayWidgetController(const FWidgetControllerParams& WCParams);

	// 이미 생성된 컨트롤러를 그대로 반환 (생성/캐싱은 InitOverlay 단계에서 끝남)
	UFUNCTION(BlueprintCallable, Category = "HUD")
	UOverlayWidgetController* GetOverlayWidgetControllerCached() const { return OverlayWidgetController; }

	UFUNCTION(BlueprintCallable, Category = "HUD")
	UDRUserWidget* GetOverlayWidget() const { return OverlayWidget; }

	// 오버레이 UI 초기화
	void InitOverlay(APlayerController* PC, APlayerState* PS, UAbilitySystemComponent* ASC, UAttributeSet* AS);

	// 이미 떠 있는 오버레이를 다른 PlayerState 에 다시 묶는다 (관전 대상 전환 · 관전 종료 후 내 상태로 복귀)
	void RebindOverlay(APlayerController* PC, APlayerState* PS, UAbilitySystemComponent* ASC, UAttributeSet* AS);

	// 오버레이 제거 (대기실 전환 시 잘못 생성된 오버레이 정리용)
	void RemoveOverlay();

	// Tab Hold 캐릭터 설명창 표시
	UFUNCTION(BlueprintCallable, Category = "UI|CharacterInfo")
	void ShowCharacterInfo(EPlayerCharacterClass CharacterClass);

	// Tab 해제 시 캐릭터 설명창 숨김
	UFUNCTION(BlueprintCallable, Category = "UI|CharacterInfo")
	void HideCharacterInfo();

protected:

private:
	// 메인 오버레이 위젯 인스턴스
	UPROPERTY()
	TObjectPtr<UDRUserWidget>  OverlayWidget;

	// 블루프린트에서 설정할 오버레이 위젯 클래스
	UPROPERTY(EditAnywhere)
	TSubclassOf<UDRUserWidget> OverlayWidgetClass;

	// 오버레이 위젯 컨트롤러 인스턴스
	UPROPERTY()
	TObjectPtr<UOverlayWidgetController> OverlayWidgetController;

	// 오버레이가 마지막으로 그린 내 캐릭터 클래스 — 로비에서 캐릭터를 바꾸면(같은 PlayerState · 새 폰)
	// 오버레이는 그대로 두고 클래스별 HUD(스킬 아이콘 · 조준선 · 어빌리티 · 체력/물)만 다시 보낸다
	EPlayerCharacterClass OverlayCharacterClass = EPlayerCharacterClass::Count;

	// 컨트롤러의 바인딩을 모두 풀고 참조를 끊는다. 객체는 GC 가 거둔다 —
	// ★ConditionalBeginDestroy 로 직접 파괴하지 않는다★(약참조가 무효화되지 않아 람다가 계속 살아 있고, GC 가 아직 쥔 객체를 부수게 된다)
	void ReleaseOverlayWidgetController();

	// 블루프린트에서 설정할 위젯 컨트롤러 클래스
	UPROPERTY(EditAnywhere)
	TSubclassOf<UOverlayWidgetController> OverlayWidgetControllerClass;

	// 캐싱된 캐릭터 설명창 위젯 인스턴스 (보였다/숨겼다 토글)
	UPROPERTY()
	TObjectPtr<UUserWidget> CharacterInfoWidget;

	// ===== 피격 붉은 비네트 (UDRDamageVignetteWidget, HUD 아래에 깐다) =====
	UPROPERTY()
	TObjectPtr<UDRDamageVignetteWidget> DamageVignetteWidget;

	// 가장자리로 갈수록 불투명한 흰 그림 (기본 T_UI_DamageVignette). 비우면 비네트를 만들지 않는다
	UPROPERTY(EditDefaultsOnly, Category = "UI|Damage Vignette")
	TObjectPtr<UTexture2D> DamageVignetteTexture;

	UPROPERTY(EditDefaultsOnly, Category = "UI|Damage Vignette")
	FLinearColor DamageVignetteColor = FLinearColor(0.8f, 0.03f, 0.03f, 1.f);

	// 작은 피해의 최대 불투명도
	UPROPERTY(EditDefaultsOnly, Category = "UI|Damage Vignette", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DamageVignetteMinOpacity = 0.25f;

	// 큰 피해(최대 체력의 DamageVignetteFullDamageFraction 이상)의 최대 불투명도
	UPROPERTY(EditDefaultsOnly, Category = "UI|Damage Vignette", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DamageVignetteMaxOpacity = 0.45f;

	UPROPERTY(EditDefaultsOnly, Category = "UI|Damage Vignette", meta = (ClampMin = "0.01", ClampMax = "1.0"))
	float DamageVignetteFullDamageFraction = 0.25f;

	// 켜지는 시간 · 머무는 시간 · 꺼지는 시간 (초)
	UPROPERTY(EditDefaultsOnly, Category = "UI|Damage Vignette", meta = (ClampMin = "0.0"))
	float DamageVignetteFadeIn = 0.06f;

	UPROPERTY(EditDefaultsOnly, Category = "UI|Damage Vignette", meta = (ClampMin = "0.0"))
	float DamageVignetteHold = 0.08f;

	UPROPERTY(EditDefaultsOnly, Category = "UI|Damage Vignette", meta = (ClampMin = "0.01"))
	float DamageVignetteFadeOut = 0.5f;

	void CreateDamageVignette(UOverlayWidgetController* WidgetController);

	// 현재 캐싱된 위젯이 어떤 캐릭터 클래스용인지 추적 (클래스 변경 시 재생성)
	EPlayerCharacterClass CachedCharacterInfoClass = EPlayerCharacterClass::Gardener;
	bool bHasCachedCharacterInfoClass = false;
};

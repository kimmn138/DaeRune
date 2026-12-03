// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "UI/Widget/DRUserWidget.h"
#include "AbilitySystem/Data/CharacterClassInfo.h"
#include "DRUpgradeScreenWidget.generated.h"

struct FDRChipViewModel;
class UDRChipTooltipWidget;
class UDRGameInstance;
class UDRUpgradeUIStyle;

/**
 * 로비 업그레이드 화면의 C++ 베이스. (Plan2.md 21.7 참조)
 *
 * 이 클래스가 책임지는 것은 네 가지다:
 *   1) "지금 보고 있는 로봇"이 무엇인지 판정 (선택한 클래스)
 *   2) GameInstance 델리게이트 구독/해제 → BP 이벤트로 갱신 통지
 *   3) ESC / M 키로 닫기
 *   4) 칩 설명창 (칩 카드 · 장착 슬롯 hover → UDRChipTooltipWidget 을 마우스 옆에)
 *
 * 레이아웃과 그리기는 BP(WBP_UpgradeScreen)가 한다 (설명창만 C++ 위젯).
 *
 * ★NativeDestruct 의 구독 해제가 특히 중요하다★ — UDRGameInstance 는 레벨 전환에도
 * 파괴되지 않으므로, 해제를 빼먹으면 죽은 위젯이 델리게이트에 남아 다음 진입 때
 * 유령 갱신이나 크래시를 일으킨다.
 */
UCLASS(Abstract)
class DAERUNE_API UDRUpgradeScreenWidget : public UDRUserWidget
{
	GENERATED_BODY()

public:
	UDRUpgradeScreenWidget(const FObjectInitializer& ObjectInitializer);

	// 이 화면이 편집 중인 로봇 (= PlayerState 의 선택 클래스)
	UFUNCTION(BlueprintPure, Category = "Upgrade")
	EPlayerCharacterClass GetViewedClass() const;

	// 진행도 API 진입점. 위젯은 GameInstance 를 직접 캐스팅하지 않고 이걸 쓴다.
	UFUNCTION(BlueprintPure, Category = "Upgrade")
	UDRGameInstance* GetProgression() const;

	// 색/브러시 SSOT (미지정이면 nullptr — BP 가 자체 기본값으로 폴백)
	UFUNCTION(BlueprintPure, Category = "Upgrade")
	UDRUpgradeUIStyle* GetUIStyle() const;

	// 닫기 버튼 / ESC 공통 경로 → PC->CloseUpgradeScreen()
	// (닫을 때 서버로 장착 목록이 재보고된다 — 여기를 우회하면 스탯이 갱신되지 않는다)
	UFUNCTION(BlueprintCallable, Category = "Upgrade")
	void RequestClose();

	// 슬롯/칩/재화를 한 번에 다시 그린다 (최초 1회 + 변경 알림마다 호출된다)
	UFUNCTION(BlueprintCallable, Category = "Upgrade")
	void RefreshAll();

	/**
	 * 어떤 하위 위젯에서든 자신이 속한 업그레이드 화면을 찾는다.
	 *
	 * ★BP 변수(OwnerScreen)로 주입하지 않는 이유★:
	 * 주입은 "화면이 칩을 만들 때 한 줄 넣기"를 잊으면 조용히 None 이 되고,
	 * 그 사실은 드래그를 실제로 해 봐야 드러난다. 여기서 찾으면 잊을 수가 없다.
	 *
	 * 탐색 순서:
	 *  1) 자신의 Outer 체인 (디자이너에 배치된 슬롯 — 화면의 WidgetTree 안에 있다)
	 *  2) 부모 위젯의 Outer 체인 (런타임 생성된 칩 — Outer 가 PlayerController 라 한 단계 올라가야 한다)
	 */
	UFUNCTION(BlueprintPure, Category = "Upgrade", meta = (DefaultToSelf = "From"))
	static UDRUpgradeScreenWidget* FindOwnerScreen(UWidget* From);

	/**
	 * 칩 설명창 (2026-11-27) — 칩 카드 · 장착 슬롯에 마우스가 올라오면 그 위젯이 부른다.
	 * Source 위에 마우스가 있는 동안 마우스를 따라가며, 화면 가운데 쪽으로 펼쳐지고 화면 밖으로 나가지 않는다.
	 * 드래그 중에는 숨는다.
	 */
	void ShowChipTooltip(UWidget* Source, const FDRChipViewModel& Chip);

	// 장착 슬롯처럼 ChipId 만 아는 곳 (지금 보고 있는 로봇 기준 뷰모델을 만든다)
	void ShowChipTooltipForChip(UWidget* Source, FName ChipId);

	// Source 에서 마우스가 나갔다 — 이미 다른 칩으로 넘어갔으면 그대로 둔다
	void HideChipTooltip(UWidget* Source);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	// 칩 설명창 위젯 (기본 = C++ UDRChipTooltipWidget — 그림 · 글자색 · 배율은 DA_UpgradeUIStyle 의 Tooltip)
	UPROPERTY(EditDefaultsOnly, Category = "Upgrade|Tooltip")
	TSubclassOf<UDRChipTooltipWidget> ChipTooltipClass;

	// 마우스 끝 → 설명창 틀 간격 (화면 단위, 그림자 제외)
	UPROPERTY(EditDefaultsOnly, Category = "Upgrade|Tooltip", meta = (ClampMin = "0"))
	float ChipTooltipCursorGap = 18.f;

	// 화면 가장자리 → 설명창 틀 최소 여백
	UPROPERTY(EditDefaultsOnly, Category = "Upgrade|Tooltip", meta = (ClampMin = "0"))
	float ChipTooltipScreenMargin = 12.f;

	// 처음 뜰 때 서서히 나타나는 시간 (칩에서 칩으로 옮길 때는 바로 바뀐다)
	UPROPERTY(EditDefaultsOnly, Category = "Upgrade|Tooltip", meta = (ClampMin = "0"))
	float ChipTooltipFadeInTime = 0.1f;

	// 뷰포트 층 — HUD(0 · 체력 고리가 화면 왼쪽 아래를 덮는다) 위, 캐릭터 정보(100) 아래
	UPROPERTY(EditDefaultsOnly, Category = "Upgrade|Tooltip")
	int32 ChipTooltipZOrder = 60;

	// 좌측 6칸을 다시 그린다 (GetSlotViewModels 사용)
	UFUNCTION(BlueprintImplementableEvent, Category = "Upgrade")
	void OnRefreshSlots();

	// 우측 칩 목록을 다시 그린다 (GetChipViewModels* 사용)
	UFUNCTION(BlueprintImplementableEvent, Category = "Upgrade")
	void OnRefreshChips();

	UFUNCTION(BlueprintImplementableEvent, Category = "Upgrade")
	void OnCurrencyUpdated(int32 NewCurrency);

private:
	UFUNCTION()
	void HandleUpgradesChanged(EPlayerCharacterClass CharacterClass);

	// 칩이 칸에 들어갔다 → 장착 효과음 (드롭은 BP 가 GameInstance 를 직접 부르므로 결과 대신 이 알림을 듣는다)
	UFUNCTION()
	void HandleChipPlaced(EPlayerCharacterClass CharacterClass, FName ChipId);

	// 칩을 칸에서 뺐다 → 해제 효과음
	UFUNCTION()
	void HandleChipRemoved(EPlayerCharacterClass CharacterClass, FName ChipId);

	// 칸을 열었다 → 해금 효과음
	UFUNCTION()
	void HandleSlotUnlocked(EPlayerCharacterClass CharacterClass, int32 UnlockedSlots);

	UFUNCTION()
	void HandleCurrencyChanged(int32 NewCurrency);

	// 설명창을 마우스 옆에 놓는다 (펼치는 방향은 Source 가 바뀔 때 정한 값)
	void PlaceChipTooltip();
	void CollapseChipTooltip();

	// 화면(= 뷰포트 전체) 좌표의 마우스 위치와 화면 크기. 아직 그려지기 전이면 false
	bool GetCursorInScreen(FVector2D& OutCursor, FVector2D& OutScreenSize) const;

	UPROPERTY(Transient)
	TObjectPtr<UDRChipTooltipWidget> ChipTooltip;

	// 설명창을 띄운 칩 카드 / 슬롯 — 비면 다음 틱에 숨는다
	TWeakObjectPtr<UWidget> ChipTooltipSource;

	// 펼치는 방향 — 마우스가 화면 오른쪽 절반이면 왼쪽으로, 아래 절반이면 위로 (= 화면 가운데 쪽)
	bool bChipTooltipOpensLeft = false;
	bool bChipTooltipOpensUp = false;

	// 서서히 나타나는 경과 시간 (음수 = 진행 중 아님)
	float ChipTooltipFadeElapsed = -1.f;
};

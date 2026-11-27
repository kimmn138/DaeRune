// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "DRUpgradeUIStyle.generated.h"

class UTexture2D;

/**
 * 업그레이드 화면의 색/브러시 SSOT. (Plan2.md 18.2 팔레트 / 21.6 참조)
 *
 * 위젯이 색을 각자 하드코딩하면 톤을 한 번 바꿀 때마다 위젯 10개를 전부 열어야 한다.
 * 위젯은 이 에셋을 UDRGameInstance::GetUpgradeUIStyle() 로 읽어 쓴다.
 *
 * 콘텐츠: Content/DaeRuneAssets/UI/Upgrade/DA_UpgradeUIStyle (Plan2.md 22 STEP 2)
 */
UCLASS(BlueprintType)
class DAERUNE_API UDRUpgradeUIStyle : public UDataAsset
{
	GENERATED_BODY()

public:
	// ========== 텍스트 ==========

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Color")
	FLinearColor TextPrimary = FLinearColor(0.92f, 0.96f, 1.f, 1.f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Color")
	FLinearColor TextSecondary = FLinearColor(0.62f, 0.70f, 0.78f, 1.f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Color")
	FLinearColor TextDim = FLinearColor(0.40f, 0.46f, 0.53f, 1.f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Color")
	FLinearColor TextDisabled = FLinearColor(0.28f, 0.31f, 0.35f, 1.f);

	// ========== 강조 / 상태 ==========

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Color")
	FLinearColor AccentCyan = FLinearColor(0.20f, 0.80f, 0.92f, 1.f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Color")
	FLinearColor AccentCyanGlow = FLinearColor(0.35f, 0.95f, 1.f, 1.f);

	// 단점 모디파이어 / 나빠지는 미리보기 / 실패 토스트
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Color")
	FLinearColor WarnRed = FLinearColor(0.90f, 0.28f, 0.30f, 1.f);

	// 장점 모디파이어 / 좋아지는 미리보기
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Color")
	FLinearColor OkGreen = FLinearColor(0.35f, 0.85f, 0.45f, 1.f);

	// ========== 칩 카드 오버레이 불투명도 ==========

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Chip", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float OverlayOpacityNormal = 0.10f;

	// 장착 불가(빈 칸 부족 등)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Chip", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float OverlayOpacityDisabled = 0.70f;

	// 해금 단계 미달
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Chip", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float OverlayOpacityLocked = 0.35f;

	// ========== 공용 아이콘 ==========

	// 칩에 Icon 이 지정되지 않았을 때의 폴백
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Chip")
	TObjectPtr<UTexture2D> DefaultChipIcon;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Chip")
	TObjectPtr<UTexture2D> LockIcon;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Chip")
	TObjectPtr<UTexture2D> CurrencyIcon;

	// ========== 칩 설명창 (칩 · 장착 슬롯에 마우스를 올리면 뜬다 — UDRChipTooltipWidget) ==========

	// 배경 (시안 "설명", 584x334 — 왼쪽 칩 그림 · 오른쪽 글자 자리). 비면 설명창을 띄우지 않는다
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tooltip")
	TObjectPtr<UTexture2D> TooltipPanel;

	// 효과 표 1줄 (시안 "표 1단", 274x49 — [이름 칸 | 수치 칸] 테두리만). 줄마다 이어 붙인다
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tooltip")
	TObjectPtr<UTexture2D> TooltipStatRow;

	// 설명창 크기 배율 — 1 = 배경 그림 원래 크기(1920x1080 기준 px). 시안 글자(설명 14px · 표 11.5px)가 작아 1.25 로 키운다
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tooltip", meta = (ClampMin = "0.5", ClampMax = "3.0"))
	float TooltipScale = 1.25f;

	// 배경 밑에 같은 그림을 한 겹 더 깐다 (그 겹의 불투명도). 배경 그림은 80~96% 불투명이라 뒤의 칩 카드 글자가 비친다 —
	// 시안은 어두운 바탕 위라 안 보이던 차이다. 1 = 비침 4% 이하, 0 = 그림 그대로
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tooltip", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TooltipBackingOpacity = 1.f;

	// 제목 · 설명 · 표 글자 (시안 #89B7E1)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tooltip")
	FLinearColor TooltipText = FLinearColor(0.2502f, 0.4735f, 0.7529f, 1.f);

	// 단점 줄의 수치 (배경 남색 위에서 읽히는 옅은 빨강 #EE8A84)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tooltip")
	FLinearColor TooltipDrawbackText = FLinearColor(0.8550f, 0.2542f, 0.2307f, 1.f);
};

// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "UI/Widget/DRUserWidget.h"
#include "Game/DRProgressionTypes.h"
#include "DRChipTooltipWidget.generated.h"

class UDRUpgradeUIStyle;
class UHorizontalBox;
class UImage;
class UScaleBox;
class UTextBlock;
class UVerticalBox;
class UWidget;

/**
 * 업그레이드 화면의 칩 설명창 (2026-11-27 시안 — "설명" 배경 + "표 1단" 줄).
 *
 * 왼쪽 칩 그림의 네모 안에 칩 아이콘, 오른쪽에 칩 이름 · 설명(요약 줄 + 설명) · 효과 표([스탯 이름 | 수치] 줄을 이어 붙인 표).
 * 띄우기 · 위치(마우스를 따라 화면 가운데 쪽으로)는 UDRUpgradeScreenWidget 이 한다 — 이 위젯은 그리기만 한다.
 *
 * WBP 없이 C++ 로 트리를 만든다. 그림 · 글자색 · 크기 배율은 DA_UpgradeUIStyle 의 Tooltip 항목이다
 * (스타일 에셋이 그림을 참조하므로 쿡에 들어간다). 배치 값은 배경 그림(584x334) 기준 px 로 cpp 의 Spec 에 있다 —
 * 시안 캡처(2.5배)를 ÷2.5 해서 잰 값이다. 배경 그림을 다른 크기로 바꾸면 Spec 도 같이 바꿔야 한다.
 *
 * 설명이 길면 배경의 188~236행(세로선뿐인 띠)을 늘려 창이 아래로 길어진다. 칩 그림 · 아이콘 칸은 그대로다.
 */
UCLASS()
class DAERUNE_API UDRChipTooltipWidget : public UDRUserWidget
{
	GENERATED_BODY()

public:
	UDRChipTooltipWidget(const FObjectInitializer& ObjectInitializer);

	// 칩 내용으로 다시 그린다 (아이콘 · 이름 · 설명 · 효과 표)
	void SetChip(const FDRChipViewModel& Chip);

	// 그릴 수 있는가 — 스타일에 배경 · 표 그림이 없으면 false (화면이 띄우지 않는다)
	bool IsStyleReady() const;

	/**
	 * 보이는 틀의 안쪽 여백 (위젯 가장자리 → 틀, 화면 단위).
	 * 배경 그림에는 틀 바깥 그림자(좌우 12 · 위아래 50px)가 들어 있다 — 마우스 옆 간격과 화면 안 고정은 틀 기준으로 한다.
	 */
	FMargin GetFrameInset() const;

protected:
	virtual void NativeOnInitialized() override;

	// 칩 이름 — 제목 · 큰 글자 규칙 (학교안심 운동장, 영문도 학교안심)
	UPROPERTY(EditDefaultsOnly, Category = "Chip Tooltip|Style")
	TObjectPtr<UObject> TitleFont;

	// 설명 — 본문 (학교안심 + 라틴 Montserrat)
	UPROPERTY(EditDefaultsOnly, Category = "Chip Tooltip|Style")
	TObjectPtr<UObject> BodyFont;

	// 효과 표 — 시안의 표 글자는 얇은 고딕이라 Pretendard (라틴 Montserrat)
	UPROPERTY(EditDefaultsOnly, Category = "Chip Tooltip|Style")
	TObjectPtr<UObject> TableFont;

private:
	void BuildTree();

	// 스타일 그림 · 배율을 트리에 넣는다 (그림이 없으면 false)
	bool ApplyStyle();

	void RebuildTable(const TArray<FDRChipStatRow>& Rows);
	UWidget* MakeStatRow(const FDRChipStatRow& Row);

	const UDRUpgradeUIStyle* GetStyle() const;

	UPROPERTY(Transient)
	TObjectPtr<UScaleBox> ScaleBox_Root;

	UPROPERTY(Transient)
	TObjectPtr<UImage> Image_PanelBacking;

	UPROPERTY(Transient)
	TObjectPtr<UImage> Image_Panel;

	UPROPERTY(Transient)
	TObjectPtr<UImage> Image_Icon;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Text_Title;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Text_Description;

	// 표 전체 (줄 그림 px → 배경 px 로 줄이는 ScaleBox) — 효과가 없는 칩이면 접는다
	UPROPERTY(Transient)
	TObjectPtr<UScaleBox> ScaleBox_Table;

	// 표의 세로 열들 (4줄이 넘으면 오른쪽에 열을 하나 더)
	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> Box_TableColumns;

	// ApplyStyle 로 만든 표 줄 브러시 (줄마다 복사해 쓴다)
	FSlateBrush RowBrush;

	FLinearColor TextColor = FLinearColor::White;
	FLinearColor DrawbackColor = FLinearColor::Red;
	float Scale = 1.f;
	bool bStyleReady = false;
};

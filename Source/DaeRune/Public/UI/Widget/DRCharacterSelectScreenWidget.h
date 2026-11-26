// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "UI/Widget/DRUserWidget.h"
#include "AbilitySystem/Data/CharacterClassInfo.h"
#include "DRCharacterSelectScreenWidget.generated.h"

class UButton;
class UCanvasPanel;
class UImage;
class UTextBlock;
class UTexture2D;

/**
 * 로비 캐릭터 선택 화면 (ADRCharacterSelectStation 상호작용으로 연다).
 *
 * WBP 없이 C++ 로 트리를 만든다 — 스테이지 선택 화면과 같은 틀(흐린 배경 · 학교안심 제목 · [ESC] BACK / [ENTER] SELECT)에
 * 가운데는 캐릭터 정보창(Tab 정보창, UCharacterClassInfo::CharacterInfoWidgetClass)을 그대로 띄운다.
 *  - ←/→ (A/D, 양옆 화살표)로 로봇을 넘겨 보고, Enter(또는 SELECT)로 확정 → ADRPlayerController::RequestSelectClass → 화면을 닫는다
 *  - 지금 쓰는 로봇이면 "현재 캐릭터" 표시 · SELECT 는 흐리게 (눌러도 닫기만)
 *  - ESC(또는 BACK)로 닫는다. 닫기는 반드시 PC->CloseCharacterSelectScreen 을 거친다 (입력 모드 복구)
 * ★위젯 생성/제거는 ADRPlayerController 가 한다★ (OpenScreen / CloseScreen)
 *
 * 글꼴 · 키 그림 · 화살표는 생성자에서 불러온다 — 모두 다른 WBP(스테이지 선택 · 설정)도 쓰는 에셋이라 쿡에 이미 들어간다.
 */
UCLASS()
class DAERUNE_API UDRCharacterSelectScreenWidget : public UDRUserWidget
{
	GENERATED_BODY()

public:
	UDRCharacterSelectScreenWidget(const FObjectInitializer& ObjectInitializer);

	// 보고 있는 로봇을 Delta 만큼 넘긴다 (끝에서 반대쪽으로 순환)
	UFUNCTION(BlueprintCallable, Category = "CharacterSelect")
	void MoveSelection(int32 Delta);

	// 보고 있는 로봇으로 확정하고 닫는다 (지금 쓰는 로봇이면 닫기만)
	UFUNCTION(BlueprintCallable, Category = "CharacterSelect")
	void ConfirmSelection();

	UFUNCTION(BlueprintCallable, Category = "CharacterSelect")
	void RequestClose();

	UFUNCTION(BlueprintPure, Category = "CharacterSelect")
	EPlayerCharacterClass GetViewedClass() const { return ViewedClass; }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	// ===== 모양 (1920x1080 기준 px) =====

	UPROPERTY(EditDefaultsOnly, Category = "CharacterSelect|Style")
	TObjectPtr<UObject> TitleFont;

	UPROPERTY(EditDefaultsOnly, Category = "CharacterSelect|Style")
	TObjectPtr<UObject> BodyFont;

	UPROPERTY(EditDefaultsOnly, Category = "CharacterSelect|Style")
	TObjectPtr<UTexture2D> KeyEscTexture;

	UPROPERTY(EditDefaultsOnly, Category = "CharacterSelect|Style")
	TObjectPtr<UTexture2D> KeyEnterTexture;

	// 아래 화살표 그림 — 90° 돌려 좌우 화살표로 쓴다
	UPROPERTY(EditDefaultsOnly, Category = "CharacterSelect|Style")
	TObjectPtr<UTexture2D> ArrowTexture;

	UPROPERTY(EditDefaultsOnly, Category = "CharacterSelect|Style")
	FLinearColor TextColor = FLinearColor(0.723f, 0.930f, 1.0f);	// #DDF7FF (스테이지 선택과 같은 글자색)

	UPROPERTY(EditDefaultsOnly, Category = "CharacterSelect|Style")
	FLinearColor CurrentBadgeColor = FLinearColor(1.0f, 0.75f, 0.1f);

	UPROPERTY(EditDefaultsOnly, Category = "CharacterSelect|Style")
	FLinearColor DimColor = FLinearColor(0.0018f, 0.003f, 0.007f, 0.72f);

private:
	UFUNCTION()
	void HandlePrevClicked();

	UFUNCTION()
	void HandleNextClicked();

	UFUNCTION()
	void HandleSelectClicked();

	UFUNCTION()
	void HandleBackClicked();

	void BuildTree();
	UButton* MakeArrowButton(FName Name, bool bLeft);
	UButton* MakeKeyHintButton(FName Name, UTexture2D* Icon, const FText& Label, float LabelPx, float LabelGap);
	UTextBlock* MakeText(FName Name, const FText& Text, UObject* Font, float Px);

	// 보고 있는 로봇의 정보창 · 표시를 다시 그린다
	void RefreshView();

	// 지금 쓰고 있는 로봇 (PlayerState 복제값)
	EPlayerCharacterClass GetCurrentClass() const;

	EPlayerCharacterClass ViewedClass = EPlayerCharacterClass::Gardener;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> Root;

	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> InfoWidget;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Txt_Page;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Txt_Current;

	UPROPERTY(Transient)
	TObjectPtr<UButton> Btn_Prev;

	UPROPERTY(Transient)
	TObjectPtr<UButton> Btn_Next;

	UPROPERTY(Transient)
	TObjectPtr<UButton> Btn_Select;

	UPROPERTY(Transient)
	TObjectPtr<UButton> Btn_Back;
};

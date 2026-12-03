// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "UI/Widget/DRUserWidget.h"
#include "DRPhaseObjectiveWidget.generated.h"

class UTextBlock;
class UWidgetAnimation;
class UOverlayWidgetController;

/**
 * 페이즈 목표(WBP_PhaseObjective)의 C++ 베이스 (2026-12-03).
 *
 * 진행 줄은 BP 가 "라벨(TextBlock_Objective) 현재(TextBlock_CurrentCount) /(TextBlock_Slicer) 필요(TextBlock_MaxCount)" 로 채운다.
 * 목표에 진행 줄 문구(ADRStageGameState::SetObjectiveProgressText — 스테이지2 방2 = 알아낸 금고 비밀번호 "- 4 -")가 있으면
 * 그 문구를 TextBlock_CurrentCount 에 덮어쓰고 "/ 필요" 를 접는다. BP 그래프는 그대로다.
 *
 * BP 는 제목이 떠 있는 동안 들어온 새 목표를 대기에 두었다가 완료 연출(CompleteAnim)이 끝날 때 띄운다.
 * 문구도 같은 때 바뀌어야 하므로, 화면의 제목이 최신 목표 제목과 다르면(대기 중) 지금 보이는 문구를 지키고
 * 완료 연출이 끝나 BP 가 대기 목표를 띄운 다음에 새 문구를 적용한다.
 */
UCLASS()
class DAERUNE_API UDRPhaseObjectiveWidget : public UDRUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeWidgetControllerSet() override;

	// 이름이 같으면 디자이너의 위젯이 묶인다
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Objective")
	TObjectPtr<UTextBlock> TextBlock_Title;

	// 진행 줄 라벨 — BP 가 숫자 칸과 같이 켜고 끄므로, 이 위젯은 그 표시 상태를 BP 의 결정으로 읽는다
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Objective")
	TObjectPtr<UTextBlock> TextBlock_Objective;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Objective")
	TObjectPtr<UTextBlock> TextBlock_CurrentCount;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Objective")
	TObjectPtr<UTextBlock> TextBlock_Slicer;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Objective")
	TObjectPtr<UTextBlock> TextBlock_MaxCount;

	// 목표 완료 연출 — 끝나면 BP 가 대기 목표를 띄우고, 이 위젯이 그 뒤에 문구를 적용한다
	UPROPERTY(Transient, BlueprintReadOnly, meta = (BindWidgetAnimOptional), Category = "Objective")
	TObjectPtr<UWidgetAnimation> CompleteAnim;

private:
	UFUNCTION()
	void HandleObjectiveTextChanged(const FText& ObjectiveTitle, const FText& ProgressText);

	UFUNCTION()
	void HandleProgressTextChanged(const FText& ProgressText);

	UFUNCTION()
	void HandleCompleteAnimFinished();

	// 대기 중인 목표가 없으면 최신 문구를 적용하고, 있으면 지금 보이는 문구를 지킨다
	void ApplyProgressText();

	void UnbindController();

	TWeakObjectPtr<UOverlayWidgetController> BoundController;

	// 컨트롤러가 마지막으로 보낸 목표 제목 · 진행 줄 문구
	FText LatestTitle;
	FText LatestProgressText;

	// 화면에 덮어쓴 문구 (비면 BP 의 숫자 그대로)
	FText ShownProgressText;

	bool bCompleteAnimBound = false;
};

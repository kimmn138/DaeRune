// Copyright DaeRune

#include "UI/Widget/DRPhaseObjectiveWidget.h"

#include "Animation/WidgetAnimation.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "Game/DRStageGameState.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "UI/WidgetController/OverlayWidgetController.h"

void UDRPhaseObjectiveWidget::NativeConstruct()
{
	// BP Construct 가 먼저 CompleteAnim 종료에 묶인다(대기 목표 띄우기) — 이 위젯의 처리는 그 뒤에 불린다
	Super::NativeConstruct();

	if (CompleteAnim && !bCompleteAnimBound)
	{
		FWidgetAnimationDynamicEvent Finished;
		Finished.BindDynamic(this, &UDRPhaseObjectiveWidget::HandleCompleteAnimFinished);
		BindToAnimationFinished(CompleteAnim, Finished);
		bCompleteAnimBound = true;
	}
}

void UDRPhaseObjectiveWidget::NativeDestruct()
{
	UnbindController();

	Super::NativeDestruct();
}

void UDRPhaseObjectiveWidget::NativeWidgetControllerSet()
{
	UnbindController();

	UOverlayWidgetController* Overlay = Cast<UOverlayWidgetController>(WidgetController);
	if (!Overlay) return;

	Overlay->OnObjectiveTextChanged.AddUniqueDynamic(this, &UDRPhaseObjectiveWidget::HandleObjectiveTextChanged);
	Overlay->OnObjectiveProgressTextChanged.AddUniqueDynamic(this, &UDRPhaseObjectiveWidget::HandleProgressTextChanged);
	BoundController = Overlay;

	// 컨트롤러가 이미 목표를 보냈을 수도 있으니 지금 값으로 맞춰 둔다 (화면에는 다음 방송 때 적용)
	if (const ADRStageGameState* GameState = GetWorld() ? GetWorld()->GetGameState<ADRStageGameState>() : nullptr)
	{
		LatestTitle = GameState->GetPhaseObjectiveFor(GetOwningPlayerState()).ObjectiveTitle;
		LatestProgressText = GameState->GetObjectiveProgressText();
	}
}

void UDRPhaseObjectiveWidget::UnbindController()
{
	if (UOverlayWidgetController* Old = BoundController.Get())
	{
		Old->OnObjectiveTextChanged.RemoveDynamic(this, &UDRPhaseObjectiveWidget::HandleObjectiveTextChanged);
		Old->OnObjectiveProgressTextChanged.RemoveDynamic(this, &UDRPhaseObjectiveWidget::HandleProgressTextChanged);
	}
	BoundController.Reset();
}

void UDRPhaseObjectiveWidget::HandleObjectiveTextChanged(const FText& ObjectiveTitle, const FText& /*ProgressText*/)
{
	LatestTitle = ObjectiveTitle;
}

void UDRPhaseObjectiveWidget::HandleProgressTextChanged(const FText& ProgressText)
{
	// 컨트롤러는 이것을 목표 문구 · 숫자 · 표시 여부 · 완료 연출 다음에 보낸다 — BP 가 숫자를 채운 위에 덮어쓴다
	LatestProgressText = ProgressText;
	ApplyProgressText();
}

void UDRPhaseObjectiveWidget::HandleCompleteAnimFinished()
{
	// BP 가 방금 대기 목표(제목 · 숫자)를 띄웠다 — 그 목표의 문구로 바꾼다
	ApplyProgressText();
}

void UDRPhaseObjectiveWidget::ApplyProgressText()
{
	if (!TextBlock_CurrentCount) return;

	// 화면 제목이 아직 예전 것이면 새 목표는 대기 중이다(완료 연출 뒤에 뜬다). 그동안 예전 목표의 문구를 지킨다 —
	// BP 는 새 목표의 숫자 칸 표시 여부를 대기 없이 바로 바꾸기 때문
	const bool bObjectivePending = TextBlock_Title && !TextBlock_Title->GetText().EqualTo(LatestTitle);
	const FText NewText = bObjectivePending ? ShownProgressText : LatestProgressText;

	if (NewText.IsEmpty())
	{
		if (!ShownProgressText.IsEmpty())
		{
			// 덮어쓰기를 끝내고 BP 가 이 목표에 정한 상태로 되돌린다 (숫자 글자는 BP 가 이미 새 목표 것으로 채웠다).
			// 라벨은 이 위젯이 건드리지 않으므로 BP 의 표시 결정 그대로다
			const ESlateVisibility RowVisibility = TextBlock_Objective ? TextBlock_Objective->GetVisibility() : ESlateVisibility::SelfHitTestInvisible;
			TextBlock_CurrentCount->SetVisibility(RowVisibility);
			if (TextBlock_Slicer) TextBlock_Slicer->SetVisibility(RowVisibility);
			if (TextBlock_MaxCount) TextBlock_MaxCount->SetVisibility(RowVisibility);
			ShownProgressText = FText::GetEmpty();
		}
		return;
	}

	TextBlock_CurrentCount->SetText(NewText);
	if (!TextBlock_CurrentCount->IsVisible())
	{
		TextBlock_CurrentCount->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
	if (TextBlock_Slicer) TextBlock_Slicer->SetVisibility(ESlateVisibility::Collapsed);
	if (TextBlock_MaxCount) TextBlock_MaxCount->SetVisibility(ESlateVisibility::Collapsed);
	ShownProgressText = NewText;
}

// Copyright DaeRune


#include "Sound/DRUIClickSoundSubsystem.h"
#include "Sound/DRHoverSoundTarget.h"
#include "Sound/DRSoundDataAsset.h"
#include "Blueprint/UserWidget.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Slate/SObjectWidget.h"
#include "Widgets/SViewport.h"

namespace
{
	// UMG UButton 이 만드는 Slate 위젯
	const FName ButtonWidgetType(TEXT("SButton"));

	// hover 음 대상 — 마우스를 올리면 모양이 바뀌는 기본 Slate 위젯 (UMG Button · CheckBox · Slider · SpinBox)
	const FName HoverWidgetTypes[] = { ButtonWidgetType, TEXT("SCheckBox"), TEXT("SSlider"), TEXT("SSpinBox") };

	// UUserWidget 이 만드는 Slate 위젯 — IDRHoverSoundTarget 을 붙인 위젯인지 여기서 본다
	const FName UserWidgetType(TEXT("SObjectWidget"));

	// 붙어 있는 대상을 빠르게 훑을 때 소리가 뭉치지 않게 하는 최소 간격(초)
	constexpr double HoverSoundMinInterval = 0.04;

	bool IsHoverSoundWidget(const SWidget& Widget)
	{
		const FName Type = Widget.GetType();
		for (const FName& HoverType : HoverWidgetTypes)
		{
			if (Type == HoverType) return true;
		}

		if (Type == UserWidgetType)
		{
			const UUserWidget* UserWidget = static_cast<const SObjectWidget&>(Widget).GetWidgetObject();
			if (!UserWidget || !UserWidget->GetClass()->ImplementsInterface(UDRHoverSoundTarget::StaticClass())) return false;

			// BP 로 붙인 인터페이스는 C++ 캐스트가 안 된다 — 늘 대상
			const IDRHoverSoundTarget* Target = Cast<const IDRHoverSoundTarget>(UserWidget);
			return !Target || Target->WantsHoverSound();
		}
		return false;
	}
}

/** 입력을 소비하지 않고 보기만 한다 — 모든 Handle* 는 false 를 돌려준다. */
class FDRUIClickSoundInputProcessor : public IInputProcessor
{
public:
	explicit FDRUIClickSoundInputProcessor(UGameInstance* InGameInstance)
		: GameInstance(InGameInstance)
	{
	}

	virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override {}

	virtual bool HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
	{
		HandlePointerPress(SlateApp, MouseEvent);
		return false;
	}

	virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
	{
		// Slate 는 두 번째 클릭을 ButtonDown 대신 DoubleClick 으로 보내고, SButton 은 그것도 누름으로 처리한다
		HandlePointerPress(SlateApp, MouseEvent);
		return false;
	}

	virtual bool HandleMouseMoveEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
	{
		// 실제 마우스 이동만 온다 (Slate 의 합성 이동은 전처리기를 거치지 않는다)
		UpdateHoverTarget(SlateApp, MouseEvent);
		return false;
	}

	virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override
	{
		// SButton::OnKeyDown 과 같은 조건 — 확인 키를 포커스된 버튼이 받는다
		if (InKeyEvent.IsRepeat() || SlateApp.GetNavigationActionFromKey(InKeyEvent) != EUINavigationAction::Accept)
		{
			return false;
		}

		const TSharedPtr<SWidget> Focused = SlateApp.GetUserFocusedWidget(InKeyEvent.GetUserIndex());
		if (Focused.IsValid() && Focused->GetType() == ButtonWidgetType && Focused->IsEnabled()
			&& IsInsideViewport(*Focused))
		{
			PlayClick();
		}
		return false;
	}

	virtual const TCHAR* GetDebugName() const override { return TEXT("DRUIClickSound"); }

private:
	void HandlePointerPress(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) const
	{
		if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton) return;

		// 캡처 중이면 Slate 는 커서 아래가 아니라 캡처한 위젯에 보낸다(게임 조작 중의 뷰포트, 누르고 있는 버튼) — 새 누름이 아니다
		if (SlateApp.HasUserMouseCapture(MouseEvent.GetUserIndex()) || SlateApp.IsDragDropping()) return;

		const TSharedPtr<SViewport> Viewport = GetViewportWidget();
		if (!Viewport.IsValid()) return;

		// Slate 가 누름을 보낼 경로를 같은 방법으로 찾는다 (비활성 위젯부터 안쪽은 경로에서 빠진다)
		const FWidgetPath Path = SlateApp.LocateWindowUnderMouse(MouseEvent.GetScreenSpacePosition(),
			SlateApp.GetInteractiveTopLevelWindows(), /*bIgnoreEnabledStatus*/ false, MouseEvent.GetUserIndex());
		if (!Path.ContainsWidget(Viewport.Get())) return;

		for (int32 Index = Path.Widgets.Num() - 1; Index >= 0; --Index)
		{
			if (Path.Widgets[Index].Widget->GetType() == ButtonWidgetType)
			{
				PlayClick();
				return;
			}
		}
	}

	void UpdateHoverTarget(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent)
	{
		// 캡처 중이면 커서 아래가 아니라 캡처한 위젯(게임 조작 중의 뷰포트, 끌고 있는 슬라이더)이 이동을 받는다 — 대상을 그대로 둔다.
		// 끌기를 마치고 같은 슬라이더 위에서 움직여도 다시 나지 않는다
		if (SlateApp.HasUserMouseCapture(MouseEvent.GetUserIndex()) || SlateApp.IsDragDropping()) return;

		TSharedPtr<SWidget> NewTarget;
		if (const TSharedPtr<SViewport> Viewport = GetViewportWidget())
		{
			const FWidgetPath Path = SlateApp.LocateWindowUnderMouse(MouseEvent.GetScreenSpacePosition(),
				SlateApp.GetInteractiveTopLevelWindows(), /*bIgnoreEnabledStatus*/ false, MouseEvent.GetUserIndex());

			// 이 게임 인스턴스의 뷰포트 안만 — 비활성 위젯부터 안쪽은 경로에 없으니 꺼진 버튼은 소리가 안 난다.
			// 가장 안쪽 대상을 고른다: 화면 전체를 덮는 닫기용 버튼이 있어도 그 위의 버튼마다 소리가 난다
			if (Path.ContainsWidget(Viewport.Get()))
			{
				for (int32 Index = Path.Widgets.Num() - 1; Index >= 0; --Index)
				{
					const TSharedRef<SWidget>& Widget = Path.Widgets[Index].Widget;
					if (&Widget.Get() == Viewport.Get()) break;
					if (IsHoverSoundWidget(*Widget))
					{
						NewTarget = Widget;
						break;
					}
				}
			}
		}

		if (NewTarget == HoverTarget.Pin()) return;
		HoverTarget = NewTarget;

		if (NewTarget.IsValid())
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - LastHoverSoundTime >= HoverSoundMinInterval)
			{
				LastHoverSoundTime = Now;
				if (const UGameInstance* GI = GameInstance.Get())
				{
					UDRSoundDataAsset::Play2D(GI, &UDRSoundDataAsset::UIHoverSound);
				}
			}
		}
	}

	bool IsInsideViewport(const SWidget& Widget) const
	{
		const TSharedPtr<SViewport> Viewport = GetViewportWidget();
		if (!Viewport.IsValid()) return false;

		for (TSharedPtr<SWidget> Cursor = Widget.GetParentWidget(); Cursor.IsValid(); Cursor = Cursor->GetParentWidget())
		{
			if (Cursor.Get() == Viewport.Get()) return true;
		}
		return false;
	}

	TSharedPtr<SViewport> GetViewportWidget() const
	{
		const UGameInstance* GI = GameInstance.Get();
		const UGameViewportClient* ViewportClient = GI ? GI->GetGameViewportClient() : nullptr;
		return ViewportClient ? ViewportClient->GetGameViewportWidget() : nullptr;
	}

	void PlayClick() const
	{
		if (const UGameInstance* GI = GameInstance.Get())
		{
			UDRSoundDataAsset::Play2D(GI, &UDRSoundDataAsset::UIButtonClickSound);
		}
	}

	TWeakObjectPtr<UGameInstance> GameInstance;

	// 지금 커서가 올라가 있는 hover 대상 (없으면 비어 있음)
	TWeakPtr<SWidget> HoverTarget;
	double LastHoverSoundTime = 0.0;
};

bool UDRUIClickSoundSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// 데디케이티드 서버에는 누를 버튼도 들을 사람도 없다
	return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UDRUIClickSoundSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	if (FSlateApplication::IsInitialized())
	{
		InputProcessor = MakeShared<FDRUIClickSoundInputProcessor>(GetGameInstance());
		FSlateApplication::Get().RegisterInputPreProcessor(InputProcessor);
	}
}

void UDRUIClickSoundSubsystem::Deinitialize()
{
	if (InputProcessor.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(InputProcessor);
	}
	InputProcessor.Reset();

	Super::Deinitialize();
}

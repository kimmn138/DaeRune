// Copyright DaeRune


#include "UI/Widget/DRCharacterSelectScreenWidget.h"
#include "AbilitySystem/DRAbilitySystemLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/BackgroundBlur.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Player/DRPlayerController.h"
#include "Player/DRPlayerState.h"
#include "UObject/ConstructorHelpers.h"

#define LOCTEXT_NAMESPACE "DRCharacterSelect"

namespace DRCharacterSelect
{
	// 1920x1080 기준 px (스테이지 선택 화면과 같은 값)
	constexpr float TitleTop = 86.9f;
	constexpr float TitlePx = 55.0f;
	constexpr float ArrowInset = 80.0f;				// 화면 가장자리 → 화살표 버튼 가운데
	constexpr float ArrowSize = 56.0f;
	constexpr float KeyIconHeight = 31.0f;
	constexpr float KeyHintBottom = 48.0f;			// 화면 아래 → 키 안내 세로 가운데 (정보창 아래 띠)
	constexpr float KeyHintRight = 73.2f;
	constexpr float KeyButtonGap = 14.6f;
	constexpr float BackPx = 23.0f;
	constexpr float SelectPx = 29.0f;
	constexpr float PagePx = 26.0f;
	const FMargin KeyButtonPadding(8.0f, 4.0f);

	// UMG 폰트 크기는 72dpi 포인트 — 시안 px ×0.75
	FSlateFontInfo MakeFont(UObject* FontObject, float Px)
	{
		FName Typeface = NAME_None;
		if (const UFont* Font = Cast<UFont>(FontObject))
		{
			if (const FCompositeFont* Composite = Font->GetCompositeFont())
			{
				if (Composite->DefaultTypeface.Fonts.Num() > 0)
				{
					Typeface = Composite->DefaultTypeface.Fonts[0].Name;
				}
			}
		}
		return FSlateFontInfo(FontObject, Px * 0.75f, Typeface);
	}

	FSlateBrush MakeRoundedBrush(const FLinearColor& Fill, float Radius)
	{
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.TintColor = FSlateColor(Fill);
		Brush.OutlineSettings = FSlateBrushOutlineSettings(FVector4(Radius, Radius, Radius, Radius), FSlateColor(FLinearColor::Transparent), 0.0f);
		Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		return Brush;
	}

	// 스테이지 선택 키 안내 버튼과 같은 모양 — 평소엔 안 보이고, 올리면 옅은 하늘색 둥근 판
	void StyleFlatButton(UButton* Button, const FMargin& Padding, float Radius)
	{
		FSlateBrush NoDraw;
		NoDraw.DrawAs = ESlateBrushDrawType::NoDrawType;

		FButtonStyle Style = Button->GetStyle();
		Style.SetNormal(NoDraw)
			.SetHovered(MakeRoundedBrush(FLinearColor(0.279f, 0.768f, 1.0f, 0.12f), Radius))
			.SetPressed(MakeRoundedBrush(FLinearColor(0.279f, 0.768f, 1.0f, 0.22f), Radius))
			.SetDisabled(NoDraw);
		Style.SetNormalPadding(Padding).SetPressedPadding(Padding);
		Button->SetStyle(Style);
		// 키보드 포커스는 화면이 갖는다 (버튼이 가져가면 ←/→ 가 버튼 이동으로 먹힌다).
		// InitIsFocusable 은 protected — 디자이너에서 체크를 끄는 것과 같게 반사로 넣는다 (Slate 위젯을 만들기 전이라 먹는다)
		if (FBoolProperty* FocusableProperty = FindFProperty<FBoolProperty>(UButton::StaticClass(), TEXT("IsFocusable")))
		{
			FocusableProperty->SetPropertyValue_InContainer(Button, false);
		}
	}

	FVector2D SizeForHeight(const UTexture2D* Texture, float Height)
	{
		if (!Texture || Texture->GetSizeY() <= 0) return FVector2D(Height, Height);
		return FVector2D(Height * Texture->GetSizeX() / Texture->GetSizeY(), Height);
	}
}

UDRCharacterSelectScreenWidget::UDRCharacterSelectScreenWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	static ConstructorHelpers::FObjectFinder<UObject> TitleFontFinder(
		TEXT("/Game/DaeRuneAssets/UI/Font/HakgyoansimUndongjangL_Title_Font.HakgyoansimUndongjangL_Title_Font"));
	static ConstructorHelpers::FObjectFinder<UObject> BodyFontFinder(
		TEXT("/Game/DaeRuneAssets/UI/Font/HakgyoansimUndongjangL_Font.HakgyoansimUndongjangL_Font"));
	static ConstructorHelpers::FObjectFinder<UTexture2D> KeyEscFinder(TEXT("/Game/DaeRuneAssets/UI/Settimgs/T_Key_ESC.T_Key_ESC"));
	static ConstructorHelpers::FObjectFinder<UTexture2D> KeyEnterFinder(TEXT("/Game/DaeRuneAssets/UI/Settimgs/T_Key_ENTER.T_Key_ENTER"));
	static ConstructorHelpers::FObjectFinder<UTexture2D> ArrowFinder(TEXT("/Game/DaeRuneAssets/UI/Settimgs/T_Icon_Arrow_Down.T_Icon_Arrow_Down"));

	TitleFont = TitleFontFinder.Object;
	BodyFont = BodyFontFinder.Object;
	KeyEscTexture = KeyEscFinder.Object;
	KeyEnterTexture = KeyEnterFinder.Object;
	ArrowTexture = ArrowFinder.Object;
}

void UDRCharacterSelectScreenWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// WBP 가 없으니 트리를 직접 만든다
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildTree();
	}
}

void UDRCharacterSelectScreenWidget::BuildTree()
{
	using namespace DRCharacterSelect;

	Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("CanvasPanel_Root"));
	WidgetTree->RootWidget = Root;

	auto AddToRoot = [this](UWidget* Widget, const FAnchors& Anchors, const FVector2D& Alignment, const FVector2D& Position, bool bAutoSize)
	{
		UCanvasPanelSlot* CanvasSlot = Root->AddChildToCanvas(Widget);
		CanvasSlot->SetAnchors(Anchors);
		CanvasSlot->SetAlignment(Alignment);
		CanvasSlot->SetOffsets(FMargin(Position.X, Position.Y, 0.0f, 0.0f));
		CanvasSlot->SetAutoSize(bAutoSize);
		return CanvasSlot;
	};
	const FAnchors Stretch(0.0f, 0.0f, 1.0f, 1.0f);

	// 1) 로비 화면을 흐리고 어둡게 덮는다 (스테이지 선택과 같다)
	UBackgroundBlur* Blur = WidgetTree->ConstructWidget<UBackgroundBlur>(UBackgroundBlur::StaticClass(), TEXT("Blur_Background"));
	Blur->SetBlurStrength(3.0f);
	Blur->SetVisibility(ESlateVisibility::HitTestInvisible);
	AddToRoot(Blur, Stretch, FVector2D::ZeroVector, FVector2D::ZeroVector, false);

	UImage* Dim = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Image_Dim"));
	Dim->SetColorAndOpacity(DimColor);
	// ★Visible★ — 화면 뒤의 게임 월드로 클릭이 새지 않게 막는다
	Dim->SetVisibility(ESlateVisibility::Visible);
	AddToRoot(Dim, Stretch, FVector2D::ZeroVector, FVector2D::ZeroVector, false);

	// 2) 가운데 정보창이 들어갈 자리는 RefreshView 가 채운다 (Dim 바로 위)

	// 3) 제목
	UTextBlock* Title = MakeText(TEXT("Txt_Title"), LOCTEXT("ScreenTitle", "캐릭터 선택"), TitleFont, TitlePx);
	Title->SetJustification(ETextJustify::Center);
	AddToRoot(Title, FAnchors(0.5f, 0.0f), FVector2D(0.5, 0.0), FVector2D(0.0, TitleTop), true);

	// 4) 좌우 화살표
	Btn_Prev = MakeArrowButton(TEXT("Btn_Prev"), true);
	AddToRoot(Btn_Prev, FAnchors(0.0f, 0.5f), FVector2D(0.5, 0.5), FVector2D(ArrowInset, 0.0), true);
	Btn_Next = MakeArrowButton(TEXT("Btn_Next"), false);
	AddToRoot(Btn_Next, FAnchors(1.0f, 0.5f), FVector2D(0.5, 0.5), FVector2D(-ArrowInset, 0.0), true);

	// 5) 아래 가운데 — 몇 번째 로봇인지 · 현재 캐릭터 표시
	UHorizontalBox* PageRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("HorizontalBox_Page"));
	PageRow->SetVisibility(ESlateVisibility::HitTestInvisible);
	Txt_Page = MakeText(TEXT("Txt_Page"), FText::GetEmpty(), BodyFont, PagePx);
	Cast<UHorizontalBoxSlot>(PageRow->AddChild(Txt_Page))->SetVerticalAlignment(VAlign_Center);
	Txt_Current = MakeText(TEXT("Txt_Current"), LOCTEXT("CurrentCharacter", "현재 캐릭터"), BodyFont, PagePx);
	Txt_Current->SetColorAndOpacity(FSlateColor(CurrentBadgeColor));
	if (UHorizontalBoxSlot* CurrentSlot = Cast<UHorizontalBoxSlot>(PageRow->AddChild(Txt_Current)))
	{
		CurrentSlot->SetVerticalAlignment(VAlign_Center);
		CurrentSlot->SetPadding(FMargin(24.0f, 0.0f, 0.0f, 0.0f));
	}
	AddToRoot(PageRow, FAnchors(0.5f, 1.0f), FVector2D(0.5, 0.5), FVector2D(0.0, -KeyHintBottom), true);

	// 6) 키 안내 — [ESC] BACK   [ENTER] SELECT (클릭도 된다)
	UHorizontalBox* KeyHints = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("HorizontalBox_KeyHints"));
	Btn_Back = MakeKeyHintButton(TEXT("Btn_Back"), KeyEscTexture, LOCTEXT("KeyHintBack", "BACK"), BackPx, 9.0f);
	Cast<UHorizontalBoxSlot>(KeyHints->AddChild(Btn_Back))->SetVerticalAlignment(VAlign_Center);
	Btn_Select = MakeKeyHintButton(TEXT("Btn_Select"), KeyEnterTexture, LOCTEXT("KeyHintSelect", "SELECT"), SelectPx, 10.0f);
	if (UHorizontalBoxSlot* SelectSlot = Cast<UHorizontalBoxSlot>(KeyHints->AddChild(Btn_Select)))
	{
		SelectSlot->SetVerticalAlignment(VAlign_Center);
		SelectSlot->SetPadding(FMargin(KeyButtonGap, 0.0f, 0.0f, 0.0f));
	}
	AddToRoot(KeyHints, FAnchors(1.0f, 1.0f), FVector2D(1.0, 0.5), FVector2D(-KeyHintRight, -KeyHintBottom), true);

	Btn_Prev->OnClicked.AddUniqueDynamic(this, &UDRCharacterSelectScreenWidget::HandlePrevClicked);
	Btn_Next->OnClicked.AddUniqueDynamic(this, &UDRCharacterSelectScreenWidget::HandleNextClicked);
	Btn_Select->OnClicked.AddUniqueDynamic(this, &UDRCharacterSelectScreenWidget::HandleSelectClicked);
	Btn_Back->OnClicked.AddUniqueDynamic(this, &UDRCharacterSelectScreenWidget::HandleBackClicked);
}

UTextBlock* UDRCharacterSelectScreenWidget::MakeText(FName Name, const FText& Text, UObject* Font, float Px)
{
	UTextBlock* TextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
	TextBlock->SetText(Text);
	if (Font)
	{
		TextBlock->SetFont(DRCharacterSelect::MakeFont(Font, Px));
	}
	TextBlock->SetColorAndOpacity(FSlateColor(TextColor));
	return TextBlock;
}

UButton* UDRCharacterSelectScreenWidget::MakeArrowButton(FName Name, bool bLeft)
{
	using namespace DRCharacterSelect;

	UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
	StyleFlatButton(Button, FMargin(10.0f), ArrowSize * 0.5f);

	UImage* Arrow = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), *(Name.ToString() + TEXT("_Icon")));
	if (ArrowTexture)
	{
		Arrow->SetBrushFromTexture(ArrowTexture);
	}
	Arrow->SetDesiredSizeOverride(FVector2D(ArrowSize, ArrowSize));
	Arrow->SetColorAndOpacity(TextColor);
	// 아래 화살표 → 왼쪽은 시계 방향 90°, 오른쪽은 반시계 90°
	Arrow->SetRenderTransformAngle(bLeft ? 90.0f : -90.0f);
	Arrow->SetVisibility(ESlateVisibility::HitTestInvisible);

	if (UButtonSlot* ContentSlot = Cast<UButtonSlot>(Button->SetContent(Arrow)))
	{
		ContentSlot->SetPadding(FMargin(0.0f));
	}
	return Button;
}

UButton* UDRCharacterSelectScreenWidget::MakeKeyHintButton(FName Name, UTexture2D* Icon, const FText& Label, float LabelPx, float LabelGap)
{
	using namespace DRCharacterSelect;

	UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
	StyleFlatButton(Button, KeyButtonPadding, 6.0f);

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), *(Name.ToString() + TEXT("_Row")));
	Row->SetVisibility(ESlateVisibility::HitTestInvisible);
	// 버튼 슬롯 기본 여백(4,2)을 없앤다 — 안쪽 여백은 스타일의 KeyButtonPadding 하나로
	if (UButtonSlot* ContentSlot = Cast<UButtonSlot>(Button->SetContent(Row)))
	{
		ContentSlot->SetPadding(FMargin(0.0f));
	}

	UImage* KeyIcon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), *(Name.ToString() + TEXT("_Key")));
	if (Icon)
	{
		KeyIcon->SetBrushFromTexture(Icon);
	}
	KeyIcon->SetDesiredSizeOverride(SizeForHeight(Icon, KeyIconHeight));
	Cast<UHorizontalBoxSlot>(Row->AddChild(KeyIcon))->SetVerticalAlignment(VAlign_Center);

	UTextBlock* Text = MakeText(*(Name.ToString() + TEXT("_Label")), Label, BodyFont, LabelPx);
	if (UHorizontalBoxSlot* TextSlot = Cast<UHorizontalBoxSlot>(Row->AddChild(Text)))
	{
		TextSlot->SetVerticalAlignment(VAlign_Center);
		TextSlot->SetPadding(FMargin(LabelGap, 0.0f, 0.0f, 0.0f));
	}
	return Button;
}

void UDRCharacterSelectScreenWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 화면이 FInputModeUIOnly 로 열리므로(ADRPlayerController::OpenScreen) 키 입력은 위젯이 직접 받아야 한다
	SetIsFocusable(true);
	SetKeyboardFocus();

	// 지금 쓰는 로봇부터 보여 준다
	ViewedClass = GetCurrentClass();
	RefreshView();
}

EPlayerCharacterClass UDRCharacterSelectScreenWidget::GetCurrentClass() const
{
	const ADRPlayerController* PC = Cast<ADRPlayerController>(GetOwningPlayer());
	if (!PC) return EPlayerCharacterClass::Gardener;

	// CachedSelectedClass 는 서버에서만 갱신되는 캐시 — 복제되는 PlayerState 값을 먼저 본다
	if (const ADRPlayerState* PS = PC->GetPlayerState<ADRPlayerState>())
	{
		return PS->GetSelectedPlayerClass();
	}
	return PC->GetCachedSelectedClass();
}

void UDRCharacterSelectScreenWidget::RefreshView()
{
	if (!Root) return;

	// 정보창 갈아 끼우기 — 로봇마다 WBP 가 다르다 (Tab 정보창과 같은 위젯)
	if (InfoWidget)
	{
		InfoWidget->RemoveFromParent();
		InfoWidget = nullptr;
	}

	if (const TSubclassOf<UUserWidget> InfoClass = UDRAbilitySystemLibrary::GetCharacterInfoWidgetClass(this, ViewedClass))
	{
		InfoWidget = CreateWidget<UUserWidget>(GetOwningPlayer(), InfoClass);
		if (InfoWidget)
		{
			// 정보창은 뷰포트 전체용 레이아웃이다 — 화면 전체에 늘린다. 클릭은 화면 버튼이 받는다
			InfoWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
			UCanvasPanelSlot* InfoSlot = Root->AddChildToCanvas(InfoWidget);
			InfoSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
			InfoSlot->SetOffsets(FMargin(0.0f));
			// 흐림 · 어둡게(0, 1) 바로 위, 제목 · 버튼 아래
			Root->ShiftChild(2, InfoWidget);
		}
	}

	constexpr int32 ClassCount = static_cast<int32>(EPlayerCharacterClass::Count);
	if (Txt_Page)
	{
		Txt_Page->SetText(FText::Format(LOCTEXT("PageFormat", "{0} / {1}"),
			FText::AsNumber(static_cast<int32>(ViewedClass) + 1), FText::AsNumber(ClassCount)));
	}

	const bool bIsCurrent = ViewedClass == GetCurrentClass();
	if (Txt_Current)
	{
		Txt_Current->SetVisibility(bIsCurrent ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (Btn_Select)
	{
		// 지금 쓰는 로봇이면 흐리게 (눌러도 닫기만 한다)
		Btn_Select->SetRenderOpacity(bIsCurrent ? 0.4f : 1.0f);
	}
}

void UDRCharacterSelectScreenWidget::MoveSelection(int32 Delta)
{
	constexpr int32 ClassCount = static_cast<int32>(EPlayerCharacterClass::Count);
	if (ClassCount <= 0 || Delta == 0) return;

	const int32 Next = ((static_cast<int32>(ViewedClass) + Delta) % ClassCount + ClassCount) % ClassCount;
	ViewedClass = static_cast<EPlayerCharacterClass>(Next);
	RefreshView();
}

void UDRCharacterSelectScreenWidget::ConfirmSelection()
{
	ADRPlayerController* PC = Cast<ADRPlayerController>(GetOwningPlayer());
	if (!PC) return;

	const EPlayerCharacterClass Selected = ViewedClass;
	const bool bChanged = Selected != GetCurrentClass();

	// 먼저 닫는다 — 입력 모드가 돌아온 뒤 서버가 새 몸으로 빙의시킨다
	PC->CloseCharacterSelectScreen();
	if (bChanged)
	{
		PC->RequestSelectClass(Selected);
	}
}

void UDRCharacterSelectScreenWidget::RequestClose()
{
	if (ADRPlayerController* PC = Cast<ADRPlayerController>(GetOwningPlayer()))
	{
		PC->CloseCharacterSelectScreen();
	}
}

FReply UDRCharacterSelectScreenWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	// Preview(터널링) 단계에서 받는다 — 버튼이 포커스를 가져가도 키가 먼저 여기로 온다
	const FKey Key = InKeyEvent.GetKey();

	if (Key == EKeys::Left || Key == EKeys::A || Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_LeftStick_Left)
	{
		MoveSelection(-1);
		return FReply::Handled();
	}
	if (Key == EKeys::Right || Key == EKeys::D || Key == EKeys::Gamepad_DPad_Right || Key == EKeys::Gamepad_LeftStick_Right)
	{
		MoveSelection(+1);
		return FReply::Handled();
	}
	if (Key == EKeys::Enter || Key == EKeys::SpaceBar || Key == EKeys::Gamepad_FaceButton_Bottom)
	{
		ConfirmSelection();
		return FReply::Handled();
	}
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right)
	{
		RequestClose();
		return FReply::Handled();
	}

	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

void UDRCharacterSelectScreenWidget::HandlePrevClicked()
{
	MoveSelection(-1);
}

void UDRCharacterSelectScreenWidget::HandleNextClicked()
{
	MoveSelection(+1);
}

void UDRCharacterSelectScreenWidget::HandleSelectClicked()
{
	ConfirmSelection();
}

void UDRCharacterSelectScreenWidget::HandleBackClicked()
{
	RequestClose();
}

#undef LOCTEXT_NAMESPACE

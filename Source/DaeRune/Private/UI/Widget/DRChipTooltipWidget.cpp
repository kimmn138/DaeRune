// Copyright DaeRune


#include "UI/Widget/DRChipTooltipWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Game/DRGameInstance.h"
#include "UI/DRUpgradeUIStyle.h"
#include "UObject/ConstructorHelpers.h"
#include "DaeRune/DRLogChannels.h"

namespace DRChipTooltip
{
	// ===== 배경 그림 px (시안 "설명" 584x334 — 시안 캡처(2.5배)를 ÷2.5 해서 잰 값) =====

	const FVector2D PanelSize(584.f, 334.f);

	// 보이는 틀 (12,49)~(571,284). 그 바깥은 그림자
	const FMargin FrameInset(12.f, 49.f, 13.f, 50.f);

	// 세로로 늘리는 띠 — 이 사이 행은 틀 · 구분선 · 칩 그림 오른쪽 회로선이 모두 세로선뿐이라 늘려도 티가 안 난다
	constexpr float StretchBandTop = 190.f;
	constexpr float StretchBandBottom = 234.f;

	// 칩 그림 안 아이콘 네모 (57,96)~(115,147) — 칩 카드(WBP_UpgradeChip)처럼 50x44 아이콘을 가운데에
	const FVector2D IconCenter(86.f, 121.5f);
	const FVector2D IconSize(50.f, 44.f);

	// 글자 영역 — 구분선 오른쪽. ContentTop = 제목 줄 상자 위
	constexpr float ContentLeft = 176.2f;
	constexpr float ContentTop = 76.9f;
	constexpr float ContentWidth = 345.f;
	// 마지막 내용(표) 아래 → 틀 아래 선 안쪽
	constexpr float ContentBottomGap = 22.f;

	// 제목 23px · 설명 14px / 줄 간격 20px (시안 잉크 높이 ÷ 학교안심 한글 잉크 비율 0.95)
	constexpr float TitlePx = 23.f;
	constexpr float DescriptionPx = 14.f;
	constexpr float DescriptionLineHeight = 20.f;
	// 제목 줄 상자 아래 → 설명 첫 줄 상자 위 / 설명 마지막 줄 상자 아래 → 표 위
	constexpr float TitleToDescription = 16.3f;
	constexpr float DescriptionToTable = 6.5f;

	// ===== 표 — 줄 그림 px (시안 "표 1단" 274x49). 시안은 이 그림을 0.58배로 이어 붙였다 =====

	constexpr float RowScale = 0.58f;
	const FVector2D RowImageSize(274.f, 49.f);
	// 9분할 — 왼쪽 = 왼 테두리 + 이름 칸 + 구분선(186~187열) / 오른쪽 = 오른 테두리. 늘어나는 건 수치 칸 안쪽뿐
	constexpr float RowLeftBlock = 188.f;
	constexpr float RowRightBorder = 3.f;
	constexpr float RowTopBorder = 2.f;
	constexpr float RowBottomBorder = 3.f;
	// 줄끼리 · 열끼리 테두리를 겹친다 (안 겹치면 선이 두 겹으로 굵어진다)
	constexpr float RowOverlap = 2.f;
	// 한 열에 4줄까지, 넘으면 오른쪽에 열을 더 (시안 8칸 = 4줄 x 2열)
	constexpr int32 MaxRowsPerColumn = 4;

	// 표 글자 19.5px(= 배경 px 11.3) — 이름은 왼쪽 정렬(길면 두 줄), 수치는 칸 가운데(길면 칸이 넓어지고, 표 폭을 넘으면 줄어든다)
	constexpr float CellTextPx = 19.5f;
	constexpr float LabelPaddingLeft = 14.f;
	constexpr float LabelPaddingRight = 8.f;
	// 이름이 두 줄일 때 줄 위아래 여백 (한 줄이면 줄 높이 49 안에 들어가 영향이 없다)
	constexpr float LabelPaddingY = 6.f;
	constexpr float ValuePaddingX = 9.f;

	// UMG 폰트 크기는 72dpi 포인트 — 시안 px x 0.75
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

	UOverlaySlot* AddToOverlay(UOverlay* Overlay, UWidget* Child, EHorizontalAlignment H, EVerticalAlignment V, const FMargin& Padding)
	{
		UOverlaySlot* OverlaySlot = Overlay->AddChildToOverlay(Child);
		OverlaySlot->SetHorizontalAlignment(H);
		OverlaySlot->SetVerticalAlignment(V);
		OverlaySlot->SetPadding(Padding);
		return OverlaySlot;
	}

	UVerticalBoxSlot* AddToVBox(UVerticalBox* Box, UWidget* Child, EHorizontalAlignment H, const FMargin& Padding)
	{
		UVerticalBoxSlot* BoxSlot = Box->AddChildToVerticalBox(Child);
		BoxSlot->SetHorizontalAlignment(H);
		BoxSlot->SetPadding(Padding);
		return BoxSlot;
	}

	template <typename T>
	T* NewWidget(UWidgetTree* Tree, FName Name = NAME_None)
	{
		return Tree->ConstructWidget<T>(T::StaticClass(), Name);
	}
}

UDRChipTooltipWidget::UDRChipTooltipWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 세 글꼴 모두 다른 WBP 들이 쓰는 에셋이라 쿡에 이미 들어간다
	static ConstructorHelpers::FObjectFinder<UObject> TitleFontFinder(
		TEXT("/Game/DaeRuneAssets/UI/Font/HakgyoansimUndongjangL_Title_Font.HakgyoansimUndongjangL_Title_Font"));
	static ConstructorHelpers::FObjectFinder<UObject> BodyFontFinder(
		TEXT("/Game/DaeRuneAssets/UI/Font/HakgyoansimUndongjangL_Font.HakgyoansimUndongjangL_Font"));
	static ConstructorHelpers::FObjectFinder<UObject> TableFontFinder(
		TEXT("/Game/DaeRuneAssets/UI/Font/Pretendard-SemiBold__1__Font.Pretendard-SemiBold__1__Font"));

	TitleFont = TitleFontFinder.Object;
	BodyFont = BodyFontFinder.Object;
	TableFont = TableFontFinder.Object;
}

void UDRChipTooltipWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// WBP 가 없으니 트리를 직접 만든다
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildTree();
	}
	ApplyStyle();
}

const UDRUpgradeUIStyle* UDRChipTooltipWidget::GetStyle() const
{
	const UDRGameInstance* GI = GetGameInstance<UDRGameInstance>();
	return GI ? GI->GetUpgradeUIStyle() : nullptr;
}

void UDRChipTooltipWidget::BuildTree()
{
	using namespace DRChipTooltip;

	// 배경 px 로 짓고 배율(스타일 TooltipScale)은 맨 바깥 ScaleBox 가 한 번에 건다.
	// 설명창 전체가 마우스를 받지 않는다 — 밑의 칩 · 슬롯이 그대로 hover · 드래그를 받는다
	ScaleBox_Root = NewWidget<UScaleBox>(WidgetTree, TEXT("ScaleBox_Root"));
	ScaleBox_Root->SetStretch(EStretch::UserSpecified);
	ScaleBox_Root->SetVisibility(ESlateVisibility::HitTestInvisible);
	WidgetTree->RootWidget = ScaleBox_Root;

	// 폭은 배경 그림 그대로, 높이는 내용이 길면 늘어난다
	USizeBox* PanelBox = NewWidget<USizeBox>(WidgetTree, TEXT("SizeBox_Panel"));
	PanelBox->SetWidthOverride(PanelSize.X);
	PanelBox->SetMinDesiredHeight(PanelSize.Y);
	ScaleBox_Root->SetContent(PanelBox);

	UOverlay* Overlay = NewWidget<UOverlay>(WidgetTree, TEXT("Overlay_Panel"));
	PanelBox->SetContent(Overlay);

	// 배경 밑에 같은 그림 한 겹 (스타일 TooltipBackingOpacity) — 뒤의 칩 카드 글자가 비치지 않게
	Image_PanelBacking = NewWidget<UImage>(WidgetTree, TEXT("Image_PanelBacking"));
	AddToOverlay(Overlay, Image_PanelBacking, HAlign_Fill, VAlign_Fill, FMargin(0.f));

	Image_Panel = NewWidget<UImage>(WidgetTree, TEXT("Image_Panel"));
	AddToOverlay(Overlay, Image_Panel, HAlign_Fill, VAlign_Fill, FMargin(0.f));

	// 1) 칩 그림 네모 안의 아이콘
	USizeBox* IconBox = NewWidget<USizeBox>(WidgetTree, TEXT("SizeBox_Icon"));
	IconBox->SetWidthOverride(IconSize.X);
	IconBox->SetHeightOverride(IconSize.Y);
	AddToOverlay(Overlay, IconBox, HAlign_Left, VAlign_Top,
		FMargin(IconCenter.X - IconSize.X * 0.5f, IconCenter.Y - IconSize.Y * 0.5f, 0.f, 0.f));
	Image_Icon = NewWidget<UImage>(WidgetTree, TEXT("Image_Icon"));
	IconBox->SetContent(Image_Icon);

	// 2) 이름 · 설명 · 표 — 아래 여백(그림자 + 틀 안쪽)까지 이 슬롯이 정하므로 내용이 길면 창이 길어진다
	UVerticalBox* Content = NewWidget<UVerticalBox>(WidgetTree, TEXT("VerticalBox_Content"));
	AddToOverlay(Overlay, Content, HAlign_Left, VAlign_Top,
		FMargin(ContentLeft, ContentTop, 0.f, FrameInset.Bottom + ContentBottomGap));

	// 줄바꿈 폭은 AutoWrap 대신 고정값 — AutoWrap 은 지난 프레임 폭으로 높이를 재서 처음 뜬 프레임의 창 높이가 틀린다
	Text_Title = NewWidget<UTextBlock>(WidgetTree, TEXT("Text_Title"));
	Text_Title->SetFont(MakeFont(TitleFont, TitlePx));
	Text_Title->SetWrapTextAt(ContentWidth);
	AddToVBox(Content, Text_Title, HAlign_Left, FMargin(0.f));

	Text_Description = NewWidget<UTextBlock>(WidgetTree, TEXT("Text_Description"));
	Text_Description->SetFont(MakeFont(BodyFont, DescriptionPx));
	Text_Description->SetWrapTextAt(ContentWidth);
	Text_Description->SetLineHeightPercentage(DescriptionLineHeight / DescriptionPx);
	AddToVBox(Content, Text_Description, HAlign_Left, FMargin(0.f, TitleToDescription, 0.f, 0.f));

	// 3) 효과 표 — 줄 그림 px 로 짓고 0.58배로 줄인다 (테두리 선 굵기가 시안과 같아진다)
	ScaleBox_Table = NewWidget<UScaleBox>(WidgetTree, TEXT("ScaleBox_Table"));
	ScaleBox_Table->SetStretch(EStretch::UserSpecified);
	ScaleBox_Table->SetUserSpecifiedScale(RowScale);
	AddToVBox(Content, ScaleBox_Table, HAlign_Left, FMargin(0.f, DescriptionToTable, 0.f, 0.f));

	// 수치가 길어 줄이 넓어져도 글자 영역 폭을 넘지 않는다 (넘치는 만큼 수치 글자가 줄어든다)
	USizeBox* TableBox = NewWidget<USizeBox>(WidgetTree, TEXT("SizeBox_Table"));
	TableBox->SetMaxDesiredWidth(ContentWidth / RowScale);
	ScaleBox_Table->SetContent(TableBox);

	Box_TableColumns = NewWidget<UHorizontalBox>(WidgetTree, TEXT("HorizontalBox_TableColumns"));
	TableBox->SetContent(Box_TableColumns);
}

bool UDRChipTooltipWidget::ApplyStyle()
{
	using namespace DRChipTooltip;

	const UDRUpgradeUIStyle* Style = GetStyle();
	bStyleReady = Style && Style->TooltipPanel && Style->TooltipStatRow && ScaleBox_Root;
	if (!bStyleReady)
	{
		UE_LOG(LogDR, Warning,
			TEXT("[Upgrade] 칩 설명창 그림이 없습니다 — DA_UpgradeUIStyle 의 Tooltip(TooltipPanel · TooltipStatRow)을 지정할 것. 설명창을 띄우지 않습니다."));
		return false;
	}

	Scale = Style->TooltipScale;
	ScaleBox_Root->SetUserSpecifiedScale(Scale);
	TextColor = Style->TooltipText;
	DrawbackColor = Style->TooltipDrawbackText;

	// Box 그리기의 여백 크기는 텍스처 px 다 — 띠 위(0~190) · 아래(234~334)는 원래 크기 그대로, 띠만 늘어난다
	FSlateBrush PanelBrush;
	PanelBrush.SetResourceObject(Style->TooltipPanel);
	PanelBrush.ImageSize = PanelSize;
	PanelBrush.DrawAs = ESlateBrushDrawType::Box;
	PanelBrush.Margin = FMargin(0.f, StretchBandTop / PanelSize.Y, 0.f, (PanelSize.Y - StretchBandBottom) / PanelSize.Y);
	Image_Panel->SetBrush(PanelBrush);
	Image_PanelBacking->SetBrush(PanelBrush);
	Image_PanelBacking->SetRenderOpacity(Style->TooltipBackingOpacity);
	Image_PanelBacking->SetVisibility(Style->TooltipBackingOpacity > 0.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);

	RowBrush = FSlateBrush();
	RowBrush.SetResourceObject(Style->TooltipStatRow);
	RowBrush.ImageSize = RowImageSize;
	RowBrush.DrawAs = ESlateBrushDrawType::Box;
	RowBrush.Margin = FMargin(
		RowLeftBlock / RowImageSize.X, RowTopBorder / RowImageSize.Y,
		RowRightBorder / RowImageSize.X, RowBottomBorder / RowImageSize.Y);

	Text_Title->SetColorAndOpacity(FSlateColor(TextColor));
	Text_Description->SetColorAndOpacity(FSlateColor(TextColor));
	return true;
}

bool UDRChipTooltipWidget::IsStyleReady() const
{
	return bStyleReady;
}

FMargin UDRChipTooltipWidget::GetFrameInset() const
{
	return DRChipTooltip::FrameInset * Scale;
}

void UDRChipTooltipWidget::SetChip(const FDRChipViewModel& Chip)
{
	// 스타일(GameInstance)이 나중에 준비됐을 수도 있다
	if (!bStyleReady && !ApplyStyle())
	{
		return;
	}

	if (Chip.Icon)
	{
		Image_Icon->SetBrushFromTexture(Chip.Icon, false);
		Image_Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	else
	{
		Image_Icon->SetVisibility(ESlateVisibility::Hidden);
	}

	Text_Title->SetText(Chip.DisplayName);

	// "간단한 설명" — 요약(EffectSummary) 줄 다음에 설명(Description).
	// 요약을 빼면 안 된다: 공용 돌파 칩은 핵심 효과가 요약에만 있고 설명은 조건 · 단점만 적었다
	// (동조 링크: 요약 "근처 팀원과 함께 공격 +10%, 방어 +10%" / 설명 "3m 안에 팀원이 없으면 …"). 공용 스탯 칩은 설명이 비어 요약만 나온다
	FText Description = Chip.EffectSummary;
	if (!Chip.Description.IsEmpty())
	{
		Description = Chip.EffectSummary.IsEmpty()
			? Chip.Description
			: FText::Format(FTextFormat::FromString(TEXT("{0}\n{1}")), Chip.EffectSummary, Chip.Description);
	}
	Text_Description->SetText(Description);
	Text_Description->SetVisibility(Description.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);

	// 설명이 없으면 표가 제목 바로 밑에 온다 — 제목 → 설명 간격을 그대로 쓴다
	if (UVerticalBoxSlot* TableSlot = Cast<UVerticalBoxSlot>(ScaleBox_Table->Slot))
	{
		const float TableGap = Description.IsEmpty() ? DRChipTooltip::TitleToDescription : DRChipTooltip::DescriptionToTable;
		TableSlot->SetPadding(FMargin(0.f, TableGap, 0.f, 0.f));
	}

	RebuildTable(Chip.StatRows);
}

void UDRChipTooltipWidget::RebuildTable(const TArray<FDRChipStatRow>& Rows)
{
	using namespace DRChipTooltip;

	Box_TableColumns->ClearChildren();
	ScaleBox_Table->SetVisibility(Rows.Num() > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (Rows.Num() == 0)
	{
		return;
	}

	// 세로로 먼저 채운다 — 장점이 앞, 단점이 뒤에 오는 순서가 열 단위로 읽힌다
	const int32 NumColumns = FMath::DivideAndRoundUp(Rows.Num(), MaxRowsPerColumn);
	const int32 RowsPerColumn = FMath::DivideAndRoundUp(Rows.Num(), NumColumns);

	for (int32 Column = 0; Column < NumColumns; ++Column)
	{
		UVerticalBox* ColumnBox = NewWidget<UVerticalBox>(WidgetTree);
		if (UHorizontalBoxSlot* ColumnSlot = Box_TableColumns->AddChildToHorizontalBox(ColumnBox))
		{
			// 열은 같은 폭으로 나눈다 · 이웃 열과 테두리를 겹친다
			ColumnSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			ColumnSlot->SetPadding(FMargin(Column > 0 ? -RowOverlap : 0.f, 0.f, 0.f, 0.f));
		}

		const int32 First = Column * RowsPerColumn;
		const int32 Last = FMath::Min(First + RowsPerColumn, Rows.Num());
		for (int32 Index = First; Index < Last; ++Index)
		{
			// 줄은 열 폭을 꽉 채운다 → 모든 줄의 수치 칸이 가장 긴 수치에 맞춰 같은 폭이 된다
			AddToVBox(ColumnBox, MakeStatRow(Rows[Index]), HAlign_Fill,
				FMargin(0.f, Index > First ? -RowOverlap : 0.f, 0.f, 0.f));
		}
	}
}

UWidget* UDRChipTooltipWidget::MakeStatRow(const FDRChipStatRow& Row)
{
	using namespace DRChipTooltip;

	auto MakeCellText = [this](const FText& Text, const FLinearColor& Color)
	{
		UTextBlock* TextBlock = NewWidget<UTextBlock>(WidgetTree);
		TextBlock->SetFont(MakeFont(TableFont, CellTextPx));
		TextBlock->SetColorAndOpacity(FSlateColor(Color));
		TextBlock->SetText(Text);
		return TextBlock;
	};

	// 칸보다 긴 수치만 줄인다 (짧은 글자는 원래 크기)
	auto MakeShrinkBox = [this](UWidget* Content)
	{
		UScaleBox* ShrinkBox = NewWidget<UScaleBox>(WidgetTree);
		ShrinkBox->SetStretch(EStretch::ScaleToFit);
		ShrinkBox->SetStretchDirection(EStretchDirection::DownOnly);
		ShrinkBox->SetContent(Content);
		return ShrinkBox;
	};

	// 줄 그림 원래 크기 이상 — 폭은 수치가 길면 수치 칸만, 높이는 이름이 두 줄이면 그 줄만 넓어진다
	USizeBox* RowBox = NewWidget<USizeBox>(WidgetTree);
	RowBox->SetMinDesiredHeight(RowImageSize.Y);
	RowBox->SetMinDesiredWidth(RowImageSize.X);

	UOverlay* Overlay = NewWidget<UOverlay>(WidgetTree);
	RowBox->SetContent(Overlay);

	UImage* Background = NewWidget<UImage>(WidgetTree);
	Background->SetBrush(RowBrush);
	AddToOverlay(Overlay, Background, HAlign_Fill, VAlign_Fill, FMargin(0.f));

	UHorizontalBox* Cells = NewWidget<UHorizontalBox>(WidgetTree);
	AddToOverlay(Overlay, Cells, HAlign_Fill, VAlign_Fill, FMargin(0.f));

	// 이름 칸 — 구분선까지 고정 폭(시안 비율). 긴 이름은 줄이지 않고 두 줄로 내린다
	// (영어 "No Water Cannon damage" 를 한 줄에 맞추면 글자가 절반 크기가 됐다)
	USizeBox* LabelCell = NewWidget<USizeBox>(WidgetTree);
	LabelCell->SetWidthOverride(RowLeftBlock);
	UTextBlock* LabelText = MakeCellText(Row.Label, TextColor);
	LabelText->SetWrapTextAt(RowLeftBlock - LabelPaddingLeft - LabelPaddingRight);
	LabelCell->SetContent(LabelText);
	if (USizeBoxSlot* LabelSlot = Cast<USizeBoxSlot>(LabelText->Slot))
	{
		LabelSlot->SetPadding(FMargin(LabelPaddingLeft, LabelPaddingY, LabelPaddingRight, LabelPaddingY));
		LabelSlot->SetHorizontalAlignment(HAlign_Left);
		LabelSlot->SetVerticalAlignment(VAlign_Center);
	}
	if (UHorizontalBoxSlot* LabelCellSlot = Cells->AddChildToHorizontalBox(LabelCell))
	{
		LabelCellSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		LabelCellSlot->SetVerticalAlignment(VAlign_Fill);
	}

	// 수치 칸 — 나머지 폭의 가운데 (단점은 경고색)
	UWidget* ValueShrink = MakeShrinkBox(MakeCellText(Row.Value, Row.bIsDrawback ? DrawbackColor : TextColor));
	if (UHorizontalBoxSlot* ValueSlot = Cells->AddChildToHorizontalBox(ValueShrink))
	{
		ValueSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ValueSlot->SetHorizontalAlignment(HAlign_Center);
		ValueSlot->SetVerticalAlignment(VAlign_Center);
		ValueSlot->SetPadding(FMargin(ValuePaddingX, 0.f, ValuePaddingX + RowRightBorder, 0.f));
	}

	return RowBox;
}

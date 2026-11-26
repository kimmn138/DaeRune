// Copyright DaeRune


#include "UI/Widget/DamageTextComponent.h"

#include "Blueprint/UserWidget.h"
#include "Components/TextBlock.h"

void UDamageTextComponent::SetDamageTextColor(const FLinearColor& Color)
{
	if (UUserWidget* DamageWidget = GetUserWidgetObject())
	{
		if (UTextBlock* Text = Cast<UTextBlock>(DamageWidget->GetWidgetFromName(TEXT("Text_Damage"))))
		{
			Text->SetColorAndOpacity(FSlateColor(Color));
		}
	}
}

// Copyright DaeRune


#include "Actor/DRCharacterSelectStation.h"
#include "Components/BoxComponent.h"
#include "Player/DRPlayerController.h"

#define LOCTEXT_NAMESPACE "DRInteraction"

ADRCharacterSelectStation::ADRCharacterSelectStation()
{
	StationMesh = CreateStationRootMesh(TEXT("StationMesh"));

	// 콘솔 앞에 서면 닿는 범위 (콘솔 책상 ≈ 330x140)
	InteractionBox->SetBoxExtent(FVector(200.0f, 160.0f, 100.0f));

	PromptText = LOCTEXT("CharacterSelect", "캐릭터 선택하기");
	UnavailablePromptText = LOCTEXT("CharacterSelectUnavailable", "지금은 캐릭터를 바꿀 수 없습니다");
}

bool ADRCharacterSelectStation::CanUseStation() const
{
	return OverlappingLocalController && OverlappingLocalController->CanChangeCharacterInLobby();
}

void ADRCharacterSelectStation::OpenStationScreen(ADRPlayerController* PC)
{
	PC->OpenCharacterSelectScreen();
}

#undef LOCTEXT_NAMESPACE

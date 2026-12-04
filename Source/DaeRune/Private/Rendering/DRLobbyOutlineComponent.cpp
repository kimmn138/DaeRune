// Copyright DaeRune

#include "Rendering/DRLobbyOutlineComponent.h"

#include "Engine/World.h"
#include "Game/DRLobbyGameState.h"

UDRLobbyOutlineComponent::UDRLobbyOutlineComponent()
{
	// 각 머신이 로비 상태로 정한다 — 서버 값을 받을 필요가 없다
	SetIsReplicatedByDefault(false);
}

void UDRLobbyOutlineComponent::BeginPlay()
{
	Super::BeginPlay();

	// 클라이언트의 레벨 액터는 GameState 가 복제된 뒤에 BeginPlay 한다
	ADRLobbyGameState* GS = GetWorld() ? GetWorld()->GetGameState<ADRLobbyGameState>() : nullptr;
	if (!GS) return;

	LobbyGameState = GS;
	GS->OnLobbyStateChanged.AddDynamic(this, &UDRLobbyOutlineComponent::HandleLobbyStateChanged);
	HandleLobbyStateChanged(GS->GetLobbyState());
}

void UDRLobbyOutlineComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ADRLobbyGameState* GS = LobbyGameState.Get())
	{
		GS->OnLobbyStateChanged.RemoveDynamic(this, &UDRLobbyOutlineComponent::HandleLobbyStateChanged);
	}

	Super::EndPlay(EndPlayReason);
}

void UDRLobbyOutlineComponent::HandleLobbyStateChanged(ELobbyState NewState)
{
	SetHighlightedLocally(NewState == ELobbyState::FreeRoam);
}

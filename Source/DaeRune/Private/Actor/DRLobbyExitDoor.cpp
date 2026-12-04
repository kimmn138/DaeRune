// Copyright DaeRune


#include "Actor/DRLobbyExitDoor.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "Player/DRPlayerController.h"
#include "Rendering/DRLobbyOutlineComponent.h"

#define LOCTEXT_NAMESPACE "DRInteraction"

ADRLobbyExitDoor::ADRLobbyExitDoor()
{
	PrimaryActorTick.bCanEverTick = false;

	// 상호작용이 전부 로컬이라 복제할 상태가 없다
	bReplicates = false;

	// 시점 광선(Visibility)만 맞는 판 — 이동은 레벨의 BlockingVolume 이 막는다
	TraceBox = CreateDefaultSubobject<UBoxComponent>(TEXT("TraceBox"));
	RootComponent = TraceBox;
	TraceBox->SetBoxExtent(FVector(10.0f, 230.0f, 190.0f));
	TraceBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TraceBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	TraceBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	TraceBox->SetGenerateOverlapEvents(false);
	TraceBox->SetCanEverAffectNavigation(false);

	OutlineHighlight = CreateDefaultSubobject<UDRLobbyOutlineComponent>(TEXT("OutlineHighlight"));

	PromptText = LOCTEXT("LobbyExitDoor", "메인 메뉴로 돌아가기");
	HostPromptText = LOCTEXT("LobbyExitDoorHost", "메인 메뉴로 돌아가기 (방이 닫힙니다)");
}

FText ADRLobbyExitDoor::GetInteractionPromptText(const ADRCharacter* Interactor, bool& bOutUsable) const
{
	bOutUsable = true;

	// 리슨 서버 = 호스트 (이 액터는 복제되지 않아 머신마다 따로 있다 — 권한은 서버에만 있다)
	const UWorld* World = GetWorld();
	const bool bIsHost = World && World->GetNetMode() == NM_ListenServer;
	return bIsHost ? HostPromptText : PromptText;
}

void ADRLobbyExitDoor::UseDoor(ADRPlayerController* PC)
{
	if (PC)
	{
		PC->LeaveToMainMenu();
	}
}

#undef LOCTEXT_NAMESPACE

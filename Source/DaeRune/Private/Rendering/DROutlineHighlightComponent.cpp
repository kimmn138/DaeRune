// Copyright DaeRune

#include "Rendering/DROutlineHighlightComponent.h"

#include "Components/MeshComponent.h"
#include "Components/WidgetComponent.h"
#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"

UDROutlineHighlightComponent::UDROutlineHighlightComponent()
{
	PrimaryComponentTick.bCanEverTick = false;

	SetIsReplicatedByDefault(true);
}

void UDROutlineHighlightComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UDROutlineHighlightComponent, bHighlighted);
}

void UDROutlineHighlightComponent::BeginPlay()
{
	Super::BeginPlay();

	for (const TSoftObjectPtr<AActor>& LevelActor : LevelOutlineActors)
	{
		if (AActor* Actor = LevelActor.Get())
		{
			LinkedActors.AddUnique(Actor);
		}
	}

	// 복제가 BeginPlay 보다 먼저 도착했을 수 있다 (서버/클라 공통)
	ApplyAll();
}

void UDROutlineHighlightComponent::SetHighlighted(bool bNewHighlighted)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority()) return;

	// 리슨 서버에서도 보이도록 바로 적용한다
	SetHighlightedLocally(bNewHighlighted);
}

void UDROutlineHighlightComponent::SetHighlightedLocally(bool bNewHighlighted)
{
	if (bHighlighted == bNewHighlighted) return;

	bHighlighted = bNewHighlighted;
	ApplyAll();
}

void UDROutlineHighlightComponent::OnRep_bHighlighted()
{
	ApplyAll();
}

void UDROutlineHighlightComponent::AddLinkedActor(AActor* Actor)
{
	if (!IsValid(Actor)) return;

	LinkedActors.AddUnique(Actor);
	ApplyTo(Actor, bHighlighted);
}

void UDROutlineHighlightComponent::ApplyAll()
{
	if (bOutlineOwnerMeshes)
	{
		ApplyTo(GetOwner(), bHighlighted);
	}

	for (const TWeakObjectPtr<AActor>& Linked : LinkedActors)
	{
		ApplyTo(Linked.Get(), bHighlighted);
	}
}

void UDROutlineHighlightComponent::ApplyTo(AActor* Actor, bool bOn)
{
	if (!IsValid(Actor)) return;

	Actor->ForEachComponent<UMeshComponent>(false, [bOn](UMeshComponent* Mesh)
	{
		// 위젯 컴포넌트도 메시 컴포넌트다 — 적 · 클렌저사이트 체력바에 사각형 테두리가 생긴다
		if (Mesh->IsA<UWidgetComponent>()) return;

		Mesh->SetRenderCustomDepth(bOn);
		Mesh->SetCustomDepthStencilValue(bOn ? StencilValue : 0);
	});
}

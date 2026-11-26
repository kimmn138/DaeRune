// Copyright DaeRune

#include "Actor/Stage2/DRS2Barrier.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "DaeRune/DRLogChannels.h"

ADRS2Barrier::ADRS2Barrier()
{
	// 홀로그램이 나타나고 사라지는 동안만 켠다 (StartHoloFade)
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	bReplicates = true;

	BlockBox = CreateDefaultSubobject<UBoxComponent>(TEXT("BlockBox"));
	SetRootComponent(BlockBox);

	// Pawn 만 Block. 열차/투사체는 통과시켜 주행과 사격을 방해하지 않는다.
	BlockBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BlockBox->SetCollisionObjectType(ECC_WorldStatic);
	BlockBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	BlockBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	BlockBox->SetBoxExtent(FVector(100.f, 500.f, 300.f));

	HoloMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HoloMesh"));
	HoloMesh->SetupAttachment(BlockBox);
	HoloMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HoloMesh->SetGenerateOverlapEvents(false);
	HoloMesh->SetCastShadow(false);
	HoloMesh->SetCanEverAffectNavigation(false);
	HoloMesh->bReceivesDecals = false;
	HoloMesh->SetHiddenInGame(true);
	// Plane 의 법선(+Z)을 액터 앞(+X)으로 — 평면 X 축이 위(+Z), Y 축이 좌우(+Y)가 된다
	HoloMesh->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
}

void ADRS2Barrier::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ADRS2Barrier, bEnabled);
}

void ADRS2Barrier::BeginPlay()
{
	Super::BeginPlay();

	// 기본 비활성
	BlockBox->SetCollisionEnabled(bEnabled ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);

	FitHologramToPassage();
	StartHoloFade(/*bInstant*/ true);

	OnBarrierEnabledChanged(bEnabled);
}

void ADRS2Barrier::FitHologramToPassage()
{
	if (!HoloMesh || !HoloMesh->GetStaticMesh() || GetNetMode() == NM_DedicatedServer) return;

	const FVector Extent = BlockBox->GetScaledBoxExtent();
	const FVector Center = BlockBox->GetComponentLocation();
	const FVector Right = BlockBox->GetRightVector();
	const FVector Up = FVector::UpVector;

	// 스테이지 메시는 단순 충돌이 없어 complex 로 쏜다 (벽은 BlockingVolume, 천장은 메시). 폰 · 열차는 Camera 를 무시하거나 걸러진다
	FCollisionQueryParams Params(SCENE_QUERY_STAT(S2BarrierHolo), /*bTraceComplex*/ true, this);
	auto DistanceTo = [&](const FVector& Dir, float MaxDistance, float Fallback)
	{
		FHitResult Hit;
		if (GetWorld()->LineTraceSingleByChannel(Hit, Center, Center + Dir * MaxDistance, ECC_Camera, Params) && !Hit.bStartPenetrating)
		{
			return FMath::Max(0.f, Hit.Distance - HoloInset);
		}
		return Fallback;
	};

	const float RightDist = DistanceTo(Right, Extent.Y, Extent.Y);
	const float LeftDist = DistanceTo(-Right, Extent.Y, Extent.Y);
	const float DownDist = DistanceTo(-Up, Extent.Z, Extent.Z);
	const float UpDist = FMath::Min(DistanceTo(Up, Extent.Z, Extent.Z), HoloMaxHeight - DownDist);

	const float Width = LeftDist + RightDist;
	const float Height = DownDist + UpDist;
	if (Width < 10.f || Height < 10.f) return;

	// 평면 중심 = 통로 단면 중심 (액터 기준 Y · Z). Plane 은 100x100
	const FVector LocalCenter(0.f, (RightDist - LeftDist) * 0.5f, (UpDist - DownDist) * 0.5f);
	HoloMesh->SetWorldLocation(BlockBox->GetComponentTransform().TransformPositionNoScale(LocalCenter));
	HoloMesh->SetWorldScale3D(FVector(Height / 100.f, Width / 100.f, 1.f));

	// 머티리얼이 무늬 크기를 uu 로 맞추도록 실제 크기를 넘긴다
	HoloMesh->SetCustomPrimitiveDataFloat(0, Width);
	HoloMesh->SetCustomPrimitiveDataFloat(1, Height);
}

void ADRS2Barrier::StartHoloFade(bool bInstant)
{
	HoloRevealTarget = bEnabled ? 1.f : 0.f;
	if (bInstant || !HoloMesh || !HoloMesh->GetStaticMesh())
	{
		HoloReveal = HoloRevealTarget;
		ApplyHoloReveal();
		SetActorTickEnabled(false);
		return;
	}
	if (!FMath::IsNearlyEqual(HoloReveal, HoloRevealTarget))
	{
		SetActorTickEnabled(true);
	}
}

void ADRS2Barrier::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	HoloReveal = FMath::FInterpConstantTo(HoloReveal, HoloRevealTarget, DeltaSeconds, 1.f / HoloFadeDuration);
	ApplyHoloReveal();
	if (FMath::IsNearlyEqual(HoloReveal, HoloRevealTarget))
	{
		SetActorTickEnabled(false);
	}
}

void ADRS2Barrier::ApplyHoloReveal()
{
	if (!HoloMesh) return;
	HoloMesh->SetHiddenInGame(HoloReveal <= 0.f || !HoloMesh->GetStaticMesh());
	HoloMesh->SetCustomPrimitiveDataFloat(2, HoloReveal);
}

void ADRS2Barrier::SetBarrierEnabled(bool bNewEnabled)
{
	if (!HasAuthority() || bEnabled == bNewEnabled) return;

	bEnabled = bNewEnabled;
	OnRep_bEnabled();
}

void ADRS2Barrier::OnRep_bEnabled()
{
	BlockBox->SetCollisionEnabled(bEnabled ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);

	// ★런타임 코드가 바꾸는 것은 CollisionEnabled 뿐이고, 채널 응답은 BP 에 직렬화된 값을 그대로 쓴다.
	//   BP 에서 콜리전 프리셋을 건드리면 배리어를 켜도 플레이어가 그냥 통과한다.
	if (bEnabled && BlockBox->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block)
	{
		UE_LOG(LogDR, Error,
			TEXT("[S2Barrier] %s: BlockBox 의 Pawn 응답이 Block 이 아니라 플레이어를 막지 못합니다. ")
			TEXT("BP_S2Barrier 의 콜리전 프리셋을 확인하세요."), *GetName());
	}

	StartHoloFade(/*bInstant*/ !HasActorBegunPlay());

	OnBarrierEnabledChanged(bEnabled);
}

// Copyright DaeRune

#include "Actor/Stage2/DRS2TeleportGate.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Character/DRCharacter.h"
#include "CollisionQueryParams.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Game/DRGameStateBase.h"
#include "GameFramework/Pawn.h"
#include "Interaction/CombatInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "DaeRune/DRLogChannels.h"

namespace DRGuideArrow
{
	// Custom Primitive Data 칸 — MI_GateGuideArrow 의 Length / Width / Reveal 파라미터와 맞춘다
	constexpr int32 LengthIndex = 0;
	constexpr int32 WidthIndex = 1;
	constexpr int32 RevealIndex = 2;
}

ADRS2TeleportGate::ADRS2TeleportGate()
{
	// 바닥 화살표가 켜지고 꺼지는 동안만 켠다 (StartGuideArrowFade)
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	bReplicates = true;

	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	GateMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("GateMesh"));
	GateMesh->SetupAttachment(SceneRoot);
	GateMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	GateMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	// 길 안내 강조는 오버레이 머티리얼인데, UE 5.5 Nanite 프록시는 오버레이를 그리지 않는다 → 일반 메시로 그린다
	// (문 메시가 수십 개 삼각형이라 비용 차이는 없다)
	GateMesh->bDisallowNanite = true;

	TriggerBox = CreateDefaultSubobject<UBoxComponent>(TEXT("TriggerBox"));
	TriggerBox->SetupAttachment(SceneRoot);
	TriggerBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TriggerBox->SetCollisionObjectType(ECC_WorldStatic);
	TriggerBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	TriggerBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	TriggerBox->SetBoxExtent(FVector(120.f, 120.f, 120.f));
	TriggerBox->SetGenerateOverlapEvents(true);

	DefaultDestination = CreateDefaultSubobject<USceneComponent>(TEXT("DefaultDestination"));
	DefaultDestination->SetupAttachment(SceneRoot);

	// 위치 · 크기는 BeginPlay 에서 문 앞 바닥에 맞춘다 (PlaceGuideArrow)
	GuideArrowMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("GuideArrowMesh"));
	GuideArrowMesh->SetupAttachment(SceneRoot);
	GuideArrowMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GuideArrowMesh->SetGenerateOverlapEvents(false);
	GuideArrowMesh->SetCastShadow(false);
	GuideArrowMesh->SetCanEverAffectNavigation(false);
	GuideArrowMesh->bReceivesDecals = false;
	GuideArrowMesh->bVisibleInRayTracing = false;
	GuideArrowMesh->SetHiddenInGame(true);
}

void ADRS2TeleportGate::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ADRS2TeleportGate, bActive);
	DOREPLIFETIME(ADRS2TeleportGate, bGuideHighlight);
}

void ADRS2TeleportGate::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority())
	{
		bActive = bStartActive;
		TriggerBox->OnComponentBeginOverlap.AddDynamic(this, &ADRS2TeleportGate::HandleBeginOverlap);
	}

	// 강조 오버레이는 여기서 한 번만 걸고 이후엔 파라미터(0/1)로만 켜고 끈다.
	// 켤 때 SetOverlayMaterial 을 하면 프록시가 다시 만들어지는데, 패키지 빌드는 새 PSO 가 컴파일될 때까지
	// 프록시 생성을 미뤄(r.PSOPrecache.ProxyCreationWhenPSOReady) 그동안 문이 사라진다. 지금은 로딩 화면 중이다.
	if (GuideHighlightMaterial)
	{
		GuideHighlightMID = UMaterialInstanceDynamic::Create(GuideHighlightMaterial, this);
		GateMesh->SetOverlayMaterial(GuideHighlightMID);
	}

	PlaceGuideArrow();

	// 초기 발광 상태 반영 (서버/클라 공통)
	OnGateActiveChanged(bActive);
	RefreshGuideHighlight();
}

void ADRS2TeleportGate::PlaceGuideArrow()
{
	if (!GuideArrowMesh || !GuideArrowMesh->GetStaticMesh() || !GateMesh->GetStaticMesh() || GetNetMode() == NM_DedicatedServer) return;

	// 문 법선 = 문 메시의 가장 얇은 수평 축 (문 메시는 맵에서 떼어 온 판이라 로컬 축에 맞춰져 있다)
	const FVector LocalExtent = GateMesh->GetStaticMesh()->GetBoundingBox().GetExtent();
	const FVector Scale = GateMesh->GetComponentScale().GetAbs();
	const bool bThinAlongX = LocalExtent.X * Scale.X < LocalExtent.Y * Scale.Y;
	const float HalfThickness = FMath::Min(LocalExtent.X * Scale.X, LocalExtent.Y * Scale.Y);

	FVector Front = GateMesh->GetComponentTransform().TransformVectorNoScale(bThinAlongX ? FVector::XAxisVector : FVector::YAxisVector);
	Front.Z = 0.f;
	if (!Front.Normalize()) return;

	// 앞 = 판정 박스(문 앞에서 플레이어가 들어서는 곳) 쪽
	const FVector DoorCenter = GateMesh->Bounds.Origin;
	if (FVector::DotProduct(TriggerBox->GetComponentLocation() - DoorCenter, Front) < 0.f)
	{
		Front = -Front;
	}

	const FVector ArrowCenter = DoorCenter + Front * (HalfThickness + GuideArrowDoorGap + GuideArrowLength * 0.5f);

	// 바닥 높이: 화살표 꼬리 · 가운데 · 끝을 위에서 쏴서 가장 높은 곳 (스테이지 메시는 단순 충돌이 없어 complex 로).
	// 트리거 박스는 Camera 채널을 무시하고, 폰은 거른다
	const double DoorBottomZ = DoorCenter.Z - GateMesh->Bounds.BoxExtent.Z;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(S2GateGuideArrow), /*bTraceComplex*/ true, this);
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		Params.AddIgnoredActor(*It);
	}

	bool bFoundFloor = false;
	double FloorZ = -UE_BIG_NUMBER;
	for (const float Along : { -0.5f, 0.f, 0.5f })
	{
		const FVector Probe = ArrowCenter + Front * (GuideArrowLength * Along * 0.9f);
		FHitResult Hit;
		if (GetWorld()->LineTraceSingleByChannel(Hit, FVector(Probe.X, Probe.Y, DoorBottomZ + 150.f), FVector(Probe.X, Probe.Y, DoorBottomZ - 300.f), ECC_Camera, Params)
			&& !Hit.bStartPenetrating)
		{
			bFoundFloor = true;
			FloorZ = FMath::Max(FloorZ, Hit.ImpactPoint.Z);
		}
	}
	if (!bFoundFloor)
	{
		UE_LOG(LogDR, Warning, TEXT("[S2Gate] %s: 문 앞 바닥을 찾지 못해 길 안내 화살표를 놓지 않습니다."), *GetName());
		return;
	}

	// Plane 의 +X(U 가 커지는 쪽)가 문을 향하게 — 머티리얼은 U 가 큰 쪽을 화살표 끝으로 그린다
	GuideArrowMesh->SetWorldLocationAndRotation(FVector(ArrowCenter.X, ArrowCenter.Y, FloorZ + GuideArrowFloorOffset), (-Front).Rotation());
	GuideArrowMesh->SetWorldScale3D(FVector(GuideArrowLength / 100.f, GuideArrowWidth / 100.f, 1.f));

	// 머티리얼이 무늬 크기를 uu 로 맞추도록 실제 크기를 넘긴다
	GuideArrowMesh->SetCustomPrimitiveDataFloat(DRGuideArrow::LengthIndex, GuideArrowLength);
	GuideArrowMesh->SetCustomPrimitiveDataFloat(DRGuideArrow::WidthIndex, GuideArrowWidth);

	bGuideArrowPlaced = true;
}

void ADRS2TeleportGate::StartGuideArrowFade(bool bShow, bool bInstant)
{
	GuideArrowRevealTarget = bShow ? 1.f : 0.f;
	if (bInstant || !bGuideArrowPlaced)
	{
		GuideArrowReveal = GuideArrowRevealTarget;
		ApplyGuideArrowReveal();
		SetActorTickEnabled(false);
		return;
	}
	if (!FMath::IsNearlyEqual(GuideArrowReveal, GuideArrowRevealTarget))
	{
		SetActorTickEnabled(true);
	}
}

void ADRS2TeleportGate::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const float Duration = GuideArrowRevealTarget > GuideArrowReveal ? GuideArrowShowDuration : GuideArrowHideDuration;
	GuideArrowReveal = FMath::FInterpConstantTo(GuideArrowReveal, GuideArrowRevealTarget, DeltaSeconds, 1.f / Duration);
	ApplyGuideArrowReveal();
	if (FMath::IsNearlyEqual(GuideArrowReveal, GuideArrowRevealTarget))
	{
		SetActorTickEnabled(false);
	}
}

void ADRS2TeleportGate::ApplyGuideArrowReveal()
{
	if (!GuideArrowMesh) return;

	// 숨김/보임 전환은 켜짐 0 경계에서만 — 메시 · 머티리얼 PSO 는 등록(로딩) 때 이미 프리캐시된다
	GuideArrowMesh->SetHiddenInGame(!bGuideArrowPlaced || GuideArrowReveal <= 0.f);
	GuideArrowMesh->SetCustomPrimitiveDataFloat(DRGuideArrow::RevealIndex, GuideArrowReveal);
}

void ADRS2TeleportGate::SetGateActive(bool bNewActive)
{
	if (!HasAuthority() || bActive == bNewActive) return;

	bActive = bNewActive;

	// 리슨 서버에서도 연출이 돌도록 수동 호출
	OnRep_bActive();
}

void ADRS2TeleportGate::OnRep_bActive()
{
	OnGateActiveChanged(bActive);
	RefreshGuideHighlight();
}

void ADRS2TeleportGate::SetGuideHighlight(bool bNewHighlight)
{
	if (!HasAuthority() || bGuideHighlight == bNewHighlight) return;

	bGuideHighlight = bNewHighlight;

	// 리슨 서버에서도 보이도록 수동 호출
	OnRep_bGuideHighlight();

	UE_LOG(LogDR, Log, TEXT("[S2Gate] %s 길 안내 강조 %s"), *GetName(), bGuideHighlight ? TEXT("켬") : TEXT("끔"));
}

void ADRS2TeleportGate::OnRep_bGuideHighlight()
{
	RefreshGuideHighlight();
}

void ADRS2TeleportGate::RefreshGuideHighlight()
{
	// 꺼진 게이트가 빛나면 못 쓰는 문으로 안내하게 되므로 활성일 때만 켠다
	const bool bShow = bActive && bGuideHighlight;
	if (GuideHighlightMID)
	{
		GuideHighlightMID->SetScalarParameterValue(GuideHighlightParameterName, bShow ? 1.f : 0.f);
	}

	// 바닥 화살표도 같은 조건. BeginPlay 전(첫 복제 · 늦게 들어온 클라)에는 깜빡임 연출 없이 바로
	StartGuideArrowFade(bShow, /*bInstant*/ !HasActorBegunPlay());
}

void ADRS2TeleportGate::SetEntryRule(ES2GateEntryRule NewRule)
{
	if (!HasAuthority()) return;

	EntryRule = NewRule;

	UE_LOG(LogDR, Verbose, TEXT("[S2Gate] %s 진입 규칙 변경: %s"),
		*GetName(), NewRule == ES2GateEntryRule::CarrierOnly ? TEXT("CarrierOnly") : TEXT("Anyone"));
}

void ADRS2TeleportGate::HandleBeginOverlap(UPrimitiveComponent* /*OverlappedComponent*/, AActor* OtherActor,
	UPrimitiveComponent* /*OtherComp*/, int32 /*OtherBodyIndex*/, bool /*bFromSweep*/, const FHitResult& /*SweepResult*/)
{
	// 위치 이동은 서버 권한으로만. 비활성 상태에서는 오버랩을 무시한다.
	if (!HasAuthority() || !bActive) return;

	ADRCharacter* Character = Cast<ADRCharacter>(OtherActor);
	if (!Character) return;

	// IsDead 는 ICombatInterface 의 BlueprintNativeEvent 이므로 Execute_ 로 호출한다.
	if (ICombatInterface::Execute_IsDead(Character)) return;

	// 진입 자격 검사
	if (EntryRule == ES2GateEntryRule::CarrierOnly && !Character->IsCarryingPart())
	{
		OnEntryDenied(Character);
		return;
	}

	if (Mode == ES2GateMode::TeamOnCarrier && Character->IsCarryingPart())
	{
		// 부품 소지자가 통과하면 생존자 전원을 목적지로 회수한다.
		const ADRGameStateBase* DRGameState = GetWorld() ? GetWorld()->GetGameState<ADRGameStateBase>() : nullptr;
		TArray<ADRCharacter*> AlivePlayers;
		if (DRGameState)
		{
			AlivePlayers = DRGameState->GetAlivePlayers();
		}

		// 회수 대상에 진입자가 빠지는 일이 없도록 방어
		AlivePlayers.AddUnique(Character);

		for (int32 Index = 0; Index < AlivePlayers.Num(); ++Index)
		{
			TeleportOne(AlivePlayers[Index], Index, AlivePlayers.Num());
		}

		UE_LOG(LogDR, Log, TEXT("[S2Gate] %s: 부품 소지자 통과 -> 생존자 %d명 회수"), *GetName(), AlivePlayers.Num());

		OnTeamRecalled.Broadcast();
	}
	else
	{
		TeleportOne(Character, 0, 1);
		OnGateUsed.Broadcast(Character);
	}

	if (bDeactivateOnUse)
	{
		SetGateActive(false);
	}
}

void ADRS2TeleportGate::GetDestinationTransform(FVector& OutLocation, FRotator& OutRotation) const
{
	if (IsValid(DestinationOverride))
	{
		OutLocation = DestinationOverride->GetActorLocation();
		OutRotation = DestinationOverride->GetActorRotation();
		return;
	}

	OutLocation = DefaultDestination->GetComponentLocation();
	OutRotation = DefaultDestination->GetComponentRotation();
}

void ADRS2TeleportGate::TeleportOne(ADRCharacter* Character, int32 SlotIndex, int32 SlotTotal)
{
	if (!IsValid(Character)) return;

	FVector DestLocation;
	FRotator DestRotation;
	GetDestinationTransform(DestLocation, DestRotation);

	// 여러 명이 동시에 이동하면 같은 지점에 겹치므로 원형으로 분산한다.
	if (SlotTotal > 1 && DestinationSpreadRadius > 0.f)
	{
		const float Angle = (2.f * PI * SlotIndex) / SlotTotal;
		DestLocation += FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * DestinationSpreadRadius;
	}

	Character->SetActorLocationAndRotation(DestLocation, DestRotation, false, nullptr, ETeleportType::TeleportPhysics);

	if (AController* Controller = Character->GetController())
	{
		Controller->SetControlRotation(DestRotation);
	}

	Multicast_PlayTeleportFX(Character);
}

void ADRS2TeleportGate::Multicast_PlayTeleportFX_Implementation(ADRCharacter* Who)
{
	OnTeleportFX(Who);
}

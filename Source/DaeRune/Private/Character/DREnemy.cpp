// Copyright DaeRune


#include "Character/DREnemy.h"
#include "AbilitySystem/DRAbilitySystemComponent.h"
#include "AbilitySystem/DRAbilitySystemLibrary.h"
#include "AbilitySystem/DREnemyAttributeSet.h"
#include "AbilitySystem/Data/GameBalanceConfig.h"
#include "UI/Widget/DRBillboardWidgetComponent.h"
#include "UI/Widget/DRUserWidget.h"
#include "DRGameplayTags.h"
#include "AI/DRAIController.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Character/DRCharacter.h"
#include "Player/DRPlayerState.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "Engine/OverlapResult.h"
#include "Components/CapsuleComponent.h"
#include "Components/ShapeComponent.h"
#include "DRAbilityTypes.h"
#include "Game/DRGameStateBase.h"
#include "DaeRune/DaeRune.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Misc/DataValidation.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/DecalComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "Combat/DRHitFeedbackSubsystem.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "NavigationSystem.h"
#include "Engine/CollisionProfile.h"
#include "DaeRune/DRLogChannels.h"

ADREnemy::ADREnemy()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	// 메시 가시성 충돌 설정
	GetMesh()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);

	// 폰 기본값(3.0)이면 적 100마리가 플레이어와 동순위로 경쟁 - 낮춰서 대역폭 포화 시 플레이어 갱신 보호
	NetPriority = 2.0f;
	SetNetUpdateFrequency(30.0f);
	SetMinNetUpdateFrequency(15.0f);

	// GAS 컴포넌트 초기화 - 리슨서버용 최소 리플리케이션
	AbilitySystemComponent = CreateDefaultSubobject<UDRAbilitySystemComponent>("AbilitySystemComponent");
	AbilitySystemComponent->SetIsReplicated(true);
	AbilitySystemComponent->SetReplicationMode(EGameplayEffectReplicationMode::Minimal);

	// AI 회전 설정 - 직접 회전 제어 (CharacterMovement 회전 비활성화)
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;
	bUseControllerRotationYaw = false;
	GetCharacterMovement()->bOrientRotationToMovement = false;
	GetCharacterMovement()->bUseControllerDesiredRotation = false;  // 회전은 직접 처리
	GetCharacterMovement()->RotationRate = FRotator(0.f, 500.f, 0.f);

	// 클라이언트 네트워크 스무딩 설정 (위치/회전)
	GetCharacterMovement()->NetworkSimulatedSmoothLocationTime = 0.1f;
	GetCharacterMovement()->NetworkSimulatedSmoothRotationTime = 0.1f;
	GetCharacterMovement()->NetworkSmoothingMode = ENetworkSmoothingMode::Exponential;

	// RVO Avoidance - 적들이 같은 지점으로 몰릴 때 서로 비켜서 지나가도록
	GetCharacterMovement()->bUseRVOAvoidance = true;
	GetCharacterMovement()->AvoidanceConsiderationRadius = 500.f;
	GetCharacterMovement()->AvoidanceWeight = 0.5f;

	// 적 전용 어트리뷰트셋
	AttributeSets = CreateDefaultSubobject<UDREnemyAttributeSet>("EnemyAttributeSet");

	// 부품 메시 컴포넌트 생성 (선택적)
	PartMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>("PartMesh");
	PartMeshComponent->SetupAttachment(GetMesh(), "PartSocket");
	PartMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PartMeshComponent->SetGenerateOverlapEvents(false);
	PartMeshComponent->SetVisibility(false); // 기본적으로 숨김
	PartMeshComponent->SetIsReplicated(true);

	HealthBar = CreateDefaultSubobject<UDRBillboardWidgetComponent>("HealthBar");
	HealthBar->SetupAttachment(GetRootComponent());
	// 월드 공간 위젯이라 매 프레임 렌더 타깃에 다시 그렸다 — 웨이브(적 17마리)에서 게임 · 렌더 · 작업 스레드를 합쳐 1ms 넘게 들었다.
	// 초당 30 번이면 피격 뒤 잔상 바(WBP_ProgressBar 의 InterpGhostBar)도 자연스럽다
	HealthBar->SetRedrawTime(1.f / 30.f);
	// 체력바는 보이기만 한다. 위젯 기본 충돌(UI 프로필 · 겹침 이벤트)이면 카메라를 향해 돌 때마다 겹침 검사를 했다
	HealthBar->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	HealthBar->SetGenerateOverlapEvents(false);

	// 작게 · 멀리 보이는 적은 애니메이션 갱신 빈도를 낮춘다(URO). 가까운 적은 매 프레임 그대로
	GetMesh()->bEnableUpdateRateOptimizations = true;

	BaseWalkSpeed = 250.f;

	// 피격 번쩍임 오버레이 — 모든 적이 같이 쓴다 (폴더가 DirectoriesToAlwaysCook 에 있어 패키지에도 들어간다)
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> HitFlashOverlay(
		TEXT("/Game/Blueprints/VFX/HitFlash/M_HitFlashOverlay.M_HitFlashOverlay"));
	if (HitFlashOverlay.Succeeded())
	{
		HitFlashOverlayMaterial = HitFlashOverlay.Object;
	}

	// 처치 연출 기본 이펙트 (DRFX/Systems 도 DirectoriesToAlwaysCook)
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> DeathBurst(TEXT("/Game/Blueprints/VFX/DRFX/Systems/NS_DRFX_DeathBurst.NS_DRFX_DeathBurst"));
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> CorpsePoof(TEXT("/Game/Blueprints/VFX/DRFX/Systems/NS_DRFX_CorpseDust.NS_DRFX_CorpseDust"));
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> WaterOrb(TEXT("/Game/Blueprints/VFX/DRFX/Systems/NS_DRFX_WaterOrb.NS_DRFX_WaterOrb"));
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> WaterPop(TEXT("/Game/Blueprints/VFX/DRFX/Systems/NS_DRFX_WaterPop.NS_DRFX_WaterPop"));
	DeathBurstVFX = DeathBurst.Object;
	CorpsePoofVFX = CorpsePoof.Object;
	WaterRewardOrbVFX = WaterOrb.Object;
	WaterRewardPopVFX = WaterPop.Object;

	// 포효 버프 표시 — 어느 적이든 받을 수 있다(아르마딜로 · 잠자리 BP 는 BP_EnemyBase 를 거치지 않는다)
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> RoarBuffed(TEXT("/Game/Blueprints/VFX/DRFX/Systems/NS_DRFX_RoarBuffed.NS_DRFX_RoarBuffed"));
	RoarBuffedVFX = RoarBuffed.Object;
}

FVector ADREnemy::GetBodyCenter() const
{
	const USkeletalMeshComponent* MeshComp = GetMesh();
	return (MeshComp && MeshComp->IsRegistered()) ? MeshComp->Bounds.Origin : GetActorLocation();
}

void ADREnemy::MulticastHandleDeath_Implementation(const FVector& DeathImpulse)
{
	// 공중에서 죽었는지는 부모가 이동을 끄기(MOVE_None · 속도 0) 전에 본다. 이미 죽은 상태면 부모가 아무것도 안 하므로 건드리지 않는다
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	const bool bFallAfterDeath = bFallWhenKilledInAir && !bDead && MoveComp
		&& MoveComp->MovementMode != MOVE_None && !MoveComp->IsMovingOnGround() && MoveComp->GravityScale > 0.f;
	const FVector AirVelocity = bFallAfterDeath ? MoveComp->Velocity : FVector::ZeroVector;

	Super::MulticastHandleDeath_Implementation(DeathImpulse);

	// 포효 오라 범위는 어빌리티가 끝나며 서버가 끄지만, 죽는 화면에서는 바로 지운다
	UpdateRoarAuraVFX();

	if (bFallAfterDeath)
	{
		// 넉백 · 띄우기 궤적은 이어 가고(속도 유지) 중력으로 떨어진다. 위치는 서버 복제가 맞춘다
		MoveComp->SetMovementMode(MOVE_Falling);
		MoveComp->Velocity = AirVelocity;

		// 부모가 NoCollision 으로 꺼 둔 캡슐을 바닥 · 벽(BlockingVolume = WorldStatic)에만 다시 막히게 — 플레이어 · 적 · 투사체는 통과
		if (UCapsuleComponent* Capsule = GetCapsuleComponent())
		{
			Capsule->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Capsule->SetCollisionResponseToAllChannels(ECR_Ignore);
			Capsule->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
		}

		if (HasAuthority() && DRAIController)
		{
			DRAIController->StopMovement();
		}

		LandedDelegate.AddUniqueDynamic(this, &ADREnemy::OnDeathFallLanded);
	}

	// 머신마다 한 번만 — 복제되는 bDead 대신 자기 플래그로 거른다(bDead 가 멀티캐스트보다 먼저 와도 폭발은 난다)
	if (bDeathBurstPlayed || !DeathBurstVFX || IsNetMode(NM_DedicatedServer)) return;
	bDeathBurstPlayed = true;
	if (!UDRHitFeedbackSubsystem::IsEnabled()) return;

	// 몸 한가운데에 띄우면 불투명한 몸에 가려 별 · 판이 안 보인다 → 이 머신 카메라 쪽 몸 바깥으로 당긴다.
	// 캡슐 반지름만큼으로는 모자랐다(개 머리 상자가 캡슐보다 앞으로 나와 있다) → 메시 바운드 박스의 그 방향 두께만큼
	FVector Location = GetBodyCenter();
	const USkeletalMeshComponent* MeshComp = GetMesh();
	const APlayerController* LocalPC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (LocalPC && LocalPC->PlayerCameraManager && MeshComp)
	{
		const FVector ToCamera = (LocalPC->PlayerCameraManager->GetCameraLocation() - Location).GetSafeNormal();
		const FVector& Extent = MeshComp->Bounds.BoxExtent;
		const float Depth = FMath::Abs(ToCamera.X) * Extent.X + FMath::Abs(ToCamera.Y) * Extent.Y + FMath::Abs(ToCamera.Z) * Extent.Z;
		Location += ToCamera * (Depth + 5.f);
	}

	UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, DeathBurstVFX, Location, FRotator::ZeroRotator,
		FVector::OneVector, true, true, ENCPoolMethod::AutoRelease);
}

void ADREnemy::OnDeathFallLanded(const FHitResult& Hit)
{
	if (!bDead) return;
	LandedDelegate.RemoveDynamic(this, &ADREnemy::OnDeathFallLanded);

	// 땅에 닿으면 부모 사망 처리와 같은 상태로 — 그 자리에 고정, 캡슐 충돌 없음
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
		MoveComp->DisableMovement();
	}
	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void ADREnemy::LifeSpanExpired()
{
	// 시체가 그냥 툭 사라지지 않게 — 모두에게 "펑"을 알리고(먼지 + 몸 줄이기) 그만큼 뒤에 지운다.
	// 잠자리처럼 떨어진 뒤 수명을 다시 거는 적도 있어 시각은 각 머신이 재지 않고 서버가 정한다
	if (HasAuthority() && bDead && !bCorpsePoofSent && CorpsePoofDuration > 0.f)
	{
		bCorpsePoofSent = true;
		MulticastCorpsePoof();
		SetLifeSpan(CorpsePoofDuration);
		return;
	}
	Super::LifeSpanExpired();
}

void ADREnemy::MulticastCorpsePoof_Implementation()
{
	if (IsNetMode(NM_DedicatedServer)) return;

	UWorld* World = GetWorld();
	UDRHitFeedbackSubsystem* Subsystem = World ? World->GetSubsystem<UDRHitFeedbackSubsystem>() : nullptr;
	if (!Subsystem || !UDRHitFeedbackSubsystem::IsEnabled()) return;

	if (CorpsePoofVFX)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, CorpsePoofVFX, GetBodyCenter(), FRotator::ZeroRotator,
			FVector::OneVector, true, true, ENCPoolMethod::AutoRelease);
	}
	Subsystem->PlayCorpseShrink(this, CorpsePoofDuration);
}

void ADREnemy::MulticastPlayWaterReward_Implementation(const TArray<APawn*>& Recipients)
{
	if (IsNetMode(NM_DedicatedServer) || !WaterRewardOrbVFX) return;

	UWorld* World = GetWorld();
	UDRHitFeedbackSubsystem* Subsystem = World ? World->GetSubsystem<UDRHitFeedbackSubsystem>() : nullptr;
	if (!Subsystem || !UDRHitFeedbackSubsystem::IsEnabled()) return;

	const FVector Source = GetBodyCenter();
	const int32 Count = WaterRewardOrbCount * (bIsBoss ? 2 : 1);
	for (APawn* Recipient : Recipients)
	{
		Subsystem->PlayWaterReward(Source, Recipient, Count, WaterRewardOrbVFX, WaterRewardPopVFX);
	}
}

void ADREnemy::PreRegisterAllComponents()
{
	Super::PreRegisterAllComponents();

	// 피격 번쩍임 오버레이는 ★등록 전에★ 건다. 등록된 메시에 SetOverlayMaterial 을 하면 프록시를 다시 만드는데,
	// 패키지 빌드는 새 PSO 가 준비될 때까지 프록시 생성을 미뤄(r.PSOPrecache.ProxyCreationWhenPSOReady) 그동안 적이 사라진다
	// (Stage2 문 강조와 같은 문제). 여기서 걸면 처음 PSO 프리캐시에 같이 들어간다. 게임 월드만 — 에디터 레벨에 저장되지 않게
	if (!HitFlashOverlayMaterial) return;
	const UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld()) return;

	ForEachComponent<USkeletalMeshComponent>(false, [this](USkeletalMeshComponent* MeshComp)
	{
		if (MeshComp && !MeshComp->GetOverlayMaterial())
		{
			MeshComp->SetOverlayMaterial(HitFlashOverlayMaterial);
			MeshComp->SetOverlayMaterialMaxDrawDistance(HitFlashMaxDrawDistance);
		}
	});
}

void ADREnemy::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// 사망 상태 또는 튜토리얼 더미는 회전 처리하지 않음
	if (bDead || bIsTutorialDummy) return;

	// 기절 중에는 어떤 포커스(도발 · 첫 공격자 포함)로도 돌지 않는다
	if (HasAuthority() && !bIsStunned)
	{
		// 서버: ControlRotation(AI 포커스 — 전투 대상은 ADRAIController 가 기본 포커스로 건다)을 향해 직접 회전
		// (클라이언트는 ReplicatedMovement의 Rotation + CharacterMovement 회전 스무딩으로 따라가므로 별도 복제 불필요)
		const float CurrentYaw = GetActorRotation().Yaw;
		const float DeltaYaw = FMath::FindDeltaAngleDegrees(CurrentYaw, GetControlRotation().Yaw);

		// 예전 RInterpTo 와 같은 비례 회전에 초당 상한만 건다
		float Step = DeltaYaw * FMath::Clamp(DeltaTime * RotationInterpSpeed, 0.f, 1.f);
		if (MaxTurnRate > 0.f)
		{
			const float MaxStep = MaxTurnRate * DeltaTime;
			Step = FMath::Clamp(Step, -MaxStep, MaxStep);
		}
		// 이미 목표를 보고 있으면 돌리지 않는다 — SetActorRotation 은 캡슐 · 메시 물리 바디 · 히트박스 · 체력바를 모두 옮기고
		// 겹침 검사를 다시 해서, 웨이브의 적 수십 마리가 매 프레임 0 도씩 돌던 것이 게임 스레드에 쌓였다
		if (FMath::Abs(Step) > MinRotationStepDegrees)
		{
			SetActorRotation(FRotator(0.f, FRotator::NormalizeAxis(CurrentYaw + Step), 0.f));
		}
	}
}

bool ADREnemy::IsCommittedToAttack() const
{
	if (!AbilitySystemComponent) return false;

	const FDRGameplayTags& GameplayTags = FDRGameplayTags::Get();
	return AbilitySystemComponent->HasMatchingGameplayTag(GameplayTags.Abilities_Attack)
		|| AbilitySystemComponent->HasMatchingGameplayTag(GameplayTags.Abilities_Skill1)
		|| AbilitySystemComponent->HasMatchingGameplayTag(GameplayTags.Abilities_Skill2);
}

bool ADREnemy::ShouldFaceCombatTarget() const
{
	return !bDead && !bIsTutorialDummy && !bIsStunned && !IsCommittedToAttack();
}

void ADREnemy::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ADREnemy, bIsAggroed);
	DOREPLIFETIME(ADREnemy, bCarriesPart);
	DOREPLIFETIME_CONDITION(ADREnemy, WaveOutlineLevel, COND_InitialOnly);
	DOREPLIFETIME(ADREnemy, RoarAuraRadius);
}

void ADREnemy::SetCarriesPart(bool bNewCarriesPart)
{
	if (!HasAuthority()) return;
	if (bCarriesPart == bNewCarriesPart) return;

	bCarriesPart = bNewCarriesPart;

	// 서버에서 즉시 가시화/숨김 (OnRep는 클라이언트에서만 호출됨)
	if (PartMeshComponent)
	{
		PartMeshComponent->SetVisibility(bCarriesPart);
	}

	// 블랙보드에 부품 보유 상태 반영
	if (DRAIController && DRAIController->GetBlackboardComponent())
	{
		DRAIController->GetBlackboardComponent()->SetValueAsBool(DRBlackboardKeys::HasPart, bCarriesPart);
	}
}

void ADREnemy::BecomePartCarrier(TSubclassOf<AActor> InPartActorClass)
{
	if (!HasAuthority() || bCarriesPart) return;

	// PartActorClass 주입 (DropPart()에서 사용)
	if (InPartActorClass)
	{
		PartActorClass = InPartActorClass;
	}

	// bCarriesPart=true + PartMesh 가시화 (서버 즉시 + OnRep로 클라이언트 동기화)
	SetCarriesPart(true);

	// 부품 운반자는 이동속도 50% 감속. MoveSpeed 어트리뷰트 베이스를 직접 조정하면
	// UDRAttributeSet::PostAttributeChange에서 CharacterMovement::MaxWalkSpeed가 자동 동기화됨.
	// ★현재값(일시 버프·감속 포함)이 아니라 베이스값을 절반으로 한다 — 그 순간 걸려 있던 효과가 베이스에 굳지 않게
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		const FGameplayAttribute MoveSpeedAttr = UDRAttributeSet::GetMoveSpeedAttribute();
		ASC->SetNumericAttributeBase(MoveSpeedAttr, ASC->GetNumericAttributeBase(MoveSpeedAttr) * PartCarrierMoveSpeedRatio);
	}
}

void ADREnemy::OnRep_bCarriesPart()
{
	// 클라이언트: 메시 가시화 동기화
	if (PartMeshComponent)
	{
		PartMeshComponent->SetVisibility(bCarriesPart);
	}
}

void ADREnemy::SetWaveOutlineLevel(uint8 NewLevel)
{
	if (!HasAuthority()) return;

	WaveOutlineLevel = FMath::Clamp<uint8>(NewLevel, 0, 5);
	ApplyWaveOutline();
}

void ADREnemy::OnRep_WaveOutlineLevel()
{
	ApplyWaveOutline();
}

void ADREnemy::ApplyWaveOutline()
{
	USkeletalMeshComponent* MeshComp = GetMesh();
	if (!MeshComp) return;

	if (WaveOutlineLevel > 0)
	{
		MeshComp->SetRenderCustomDepth(true);
		MeshComp->SetCustomDepthStencilValue(static_cast<int32>(WaveOutlineLevel));
	}
	else
	{
		MeshComp->SetRenderCustomDepth(false);
	}
}

void ADREnemy::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	// 서버에서만 AI 초기화
	if (!HasAuthority()) return;
	DRAIController = Cast<ADRAIController>(NewController);

	if (!DRAIController || !BehaviorTree || !BehaviorTree->BlackboardAsset) return;

	// 튜토리얼 더미는 AI를 실행하지 않음 (이동/공격 비활성화)
	if (bIsTutorialDummy) return;

	// 블랙보드 초기화 및 비헤이비어 트리 실행
	DRAIController->GetBlackboardComponent()->InitializeBlackboard(*BehaviorTree->BlackboardAsset);
	DRAIController->RunBehaviorTree(BehaviorTree);
	// 초기 AI 상태 설정
	DRAIController->GetBlackboardComponent()->SetValueAsBool(DRBlackboardKeys::HitReacting, false);
	DRAIController->GetBlackboardComponent()->SetValueAsBool(DRBlackboardKeys::RangedAttacker, CharacterClass != ECharacterClass::Warrior);
	DRAIController->GetBlackboardComponent()->SetValueAsVector(DRBlackboardKeys::HomeLocation, GetActorLocation());
}

int32 ADREnemy::GetPlayerLevel_Implementation()
{
	return Level;
}

void ADREnemy::Die(const FVector& DeathImpulse)
{
	// 죽을 때 부품 자동 드랍
	if (HasPart())
	{
		DropPart();
	}

	// Death Ability 발동
	if (HasAuthority())
	{
		ActivateDeathAbilities();
	}

	// 사망 처리 - 일정 시간 후 소멸
	SetLifeSpan(LifeSpan);
	// AI 상태 업데이트
	if (DRAIController)
	{
		// 튜토리얼 더미 등 BT 를 돌리지 않는 적은 블랙보드가 없다
		if (UBlackboardComponent* BB = DRAIController->GetBlackboardComponent())
		{
			BB->SetValueAsBool(DRBlackboardKeys::Dead, true);
		}
		// AI Focus 해제 - 사망 후 플레이어 방향 추적 중지
		DRAIController->ClearFocus(EAIFocusPriority::Gameplay);
	}

	// 사망 후 Tick 비활성화 - 불필요한 회전 처리 차단
	SetActorTickEnabled(false);

	// 사망시 플레이어들에게 물 보상 지급
	if (HasAuthority())
	{
		GrantWaterToPlayers();
	}

	Super::Die(DeathImpulse);
}

void ADREnemy::SetCombatTarget_Implementation(AActor* InCombatTarget)
{
	CombatTarget = InCombatTarget;
}

AActor* ADREnemy::GetCombatTarget_Implementation() const
{
	return CombatTarget;
}

UBlackboardComponent* ADREnemy::GetBlackboardComponent() const
{
	if (DRAIController)
	{
		return DRAIController->GetBlackboardComponent();
	}
	return nullptr;
}

void ADREnemy::OnAttackExecuted()
{
	if (!HasAuthority()) return;

	// 공격 횟수 증가 및 물 보상 감소
	AttackCount++;
	ReduceWaterReward();
}

void ADREnemy::HitReactTagChanged(const FGameplayTag CallbackTag, int32 NewCount)
{
	bHitReacting = NewCount > 0;
	GetCharacterMovement()->MaxWalkSpeed = bHitReacting ? HitReactingMoveSpeed : GetMoveSpeed();

	// GAS 상태 태그 관리
	if (AbilitySystemComponent)
	{
		const FDRGameplayTags& GameplayTags = FDRGameplayTags::Get();
		if (bHitReacting)
		{
			AbilitySystemComponent->AddLooseGameplayTag(GameplayTags.State_HitReacting);
		}
		else
		{
			AbilitySystemComponent->RemoveLooseGameplayTag(GameplayTags.State_HitReacting);
		}
	}

	// AI 블랙보드 상태 업데이트
	if (DRAIController && DRAIController->GetBlackboardComponent())
	{
		DRAIController->GetBlackboardComponent()->SetValueAsBool(DRBlackboardKeys::HitReacting, bHitReacting);
	}
}

void ADREnemy::ActivateDeathAbilities()
{
	if (!AbilitySystemComponent) return;

	const FDRGameplayTags& GameplayTags = FDRGameplayTags::Get();

	// "Ability.Death" 태그를 가진 모든 어빌리티 발동
	FGameplayTagContainer DeathTags;
	DeathTags.AddTag(GameplayTags.Abilities_Death);

	AbilitySystemComponent->TryActivateAbilitiesByTag(DeathTags);
}

void ADREnemy::ReduceWaterReward()
{
	// 꺼져 있으면(기본) 아무 일도 하지 않는다 — 밸런스 설정에서 켠다
	if (!bReduceWaterRewardOnAttack || !HasAuthority() || !WaterReductionEffectClass) return;

	// 현재 물이 없으면 감소시키지 않음
	const UDRAttributeSet* DRAS = Cast<UDRAttributeSet>(AttributeSets);
	if (!DRAS || DRAS->GetWater() <= 0.f) return;

	FGameplayEffectSpecHandle SpecHandle = UDRAbilitySystemLibrary::CreateEffectSpec(
		AbilitySystemComponent, WaterReductionEffectClass, this);
	if (SpecHandle.IsValid())
	{
		UDRAbilitySystemLibrary::ApplyEffectSpecWithSetByCaller(
			AbilitySystemComponent, SpecHandle, FDRGameplayTags::Get().Water_SetByCaller_Reduction, WaterReductionPerAttack);
	}
}

void ADREnemy::SetKnockbackState(bool bInKnockback)
{
	bIsBeingKnockedBack = bInKnockback;
}

void ADREnemy::BeginKnockback(float MaxDuration)
{
	SetKnockbackState(true);

	// ★멤버 타이머★ — 지역 핸들이면 연속 넉백 때 첫 타이머가 두 번째 넉백을 일찍 풀었고,
	// 원시 포인터 람다는 적이 파괴된 뒤 불릴 수 있었다 (멤버 함수 바인딩은 파괴 시 함께 정리된다)
	GetWorldTimerManager().SetTimer(KnockbackEndTimerHandle,
		FTimerDelegate::CreateUObject(this, &ADREnemy::SetKnockbackState, false), MaxDuration, false);
}

bool ADREnemy::DropPart()
{
	if (!HasAuthority() || !bCarriesPart || bPartDropped || !PartActorClass)
		return false;

	// 부품 메시 숨기기
	if (PartMeshComponent)
	{
		PartMeshComponent->SetVisibility(false);
	}

	// 실제 부품 액터 스폰
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

	// 시작점: PartMesh 위치(가능 시) 또는 액터 위치
	FVector SpawnLocation = GetActorLocation();
	if (PartMeshComponent)
	{
		SpawnLocation = PartMeshComponent->GetComponentLocation();
	}

	// 잠자리처럼 공중에서 죽는 경우 대비: 지면으로 라인트레이스 후 그 지점에 스폰
	{
		const FVector TraceStart = SpawnLocation + FVector(0.f, 0.f, 50.f);
		const FVector TraceEnd = SpawnLocation - FVector(0.f, 0.f, 5000.f);
		FHitResult GroundHit;
		FCollisionQueryParams QueryParams;
		QueryParams.AddIgnoredActor(this);
		FVector Ground;
		if (GetWorld()->LineTraceSingleByChannel(GroundHit, TraceStart, TraceEnd, ECC_Visibility, QueryParams))
		{
			Ground = GroundHit.ImpactPoint;
		}
		else
		{
			// 지면을 못 찾으면 액터 발 밑(캡슐 하단)으로 폴백
			const UCapsuleComponent* Capsule = GetCapsuleComponent();
			Ground = GetActorLocation() - FVector(0.f, 0.f, Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.f);
		}

		SpawnLocation = FindReachablePartDropGround(Ground) + FVector(0.f, 0.f, 80.f);
	}

	AActor* DroppedPart = GetWorld()->SpawnActor<AActor>(
		PartActorClass,
		SpawnLocation,
		GetActorRotation(),
		SpawnParams);

	bPartDropped = true;
	bCarriesPart = false;

	// 블랙보드 업데이트
	if (DRAIController && DRAIController->GetBlackboardComponent())
	{
		DRAIController->GetBlackboardComponent()->SetValueAsBool(DRBlackboardKeys::HasPart, false);
	}

	return true;
}

FVector ADREnemy::FindReachablePartDropGround(const FVector& Ground) const
{
	// ★걸을 수 있는 바닥(내비메시)에만 놓는다★ — 등에 진 부품이 몸 밖으로 나와 있어서, 오르막 옆 단차처럼
	// 플레이어가 못 들어가는 좁은 틈 위에서 죽으면 바닥 트레이스가 그 틈 바닥에 닿아 부품을 영영 못 줍는다 (Stage1 통로)
	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!NavSys) return Ground;

	// ① 바로 그 자리가 걸을 수 있는 바닥이면 거기 (내비메시 위로 붙인다)
	FNavLocation NavLocation;
	if (NavSys->ProjectPointToNavigation(Ground, NavLocation, PartDropNavExtent))
	{
		return NavLocation.Location;
	}

	// ② 아니면 몸 위치에서 가장 가까운 걸을 수 있는 바닥 — 죽기 직전까지 몸이 서 있던 곳이라 닿을 수 있다
	if (NavSys->ProjectPointToNavigation(GetActorLocation(), NavLocation, PartDropNavSearchExtent))
	{
		UE_LOG(LogDR, Log, TEXT("[Part] %s 의 부품 자리 (%.0f, %.0f, %.0f) 가 걸을 수 있는 바닥이 아니라 (%.0f, %.0f, %.0f) 로 옮깁니다."),
			*GetName(), Ground.X, Ground.Y, Ground.Z, NavLocation.Location.X, NavLocation.Location.Y, NavLocation.Location.Z);
		return NavLocation.Location;
	}

	// 내비메시가 없는 맵 — 예전처럼 트레이스 결과 그대로
	return Ground;
}

void ADREnemy::TriggerEnrage()
{
	if (!HasAuthority() || bIsEnraged || !bIsPhase3Enemy) return;

	bIsEnraged = true;

	// GAS 상태 태그 추가
	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->AddLooseGameplayTag(FDRGameplayTags::Get().State_Enraged);
	}

	// 블랙보드에 광폭화 상태 설정
	if (ADRAIController* AIController = Cast<ADRAIController>(GetController()))
	{
		if (UBlackboardComponent* BB = AIController->GetBlackboardComponent())
		{
			BB->SetValueAsBool(DRBlackboardKeys::IsEnraged, true);

			float CurrentAttackSpeed = BB->GetValueAsFloat(DRBlackboardKeys::AttackSpeed);
			BB->SetValueAsFloat(DRBlackboardKeys::AttackSpeed, CurrentAttackSpeed * EnrageAttackSpeedMultiplier);

			float CurrentEliteAttackSpeed = BB->GetValueAsFloat(DRBlackboardKeys::EliteAttackSpeed);
			BB->SetValueAsFloat(DRBlackboardKeys::EliteAttackSpeed, CurrentEliteAttackSpeed * EnrageAttackSpeedMultiplier);
		}
	}

	// 이동속도 증가 GE 적용 (헬퍼 함수 사용)
	if (EnrageMovementSpeedGE && AbilitySystemComponent)
	{
		UDRAbilitySystemLibrary::CreateAndApplyEffectSpec(
			AbilitySystemComponent, EnrageMovementSpeedGE, this);
	}
}

void ADREnemy::BeginPlay()
{
	Super::BeginPlay();

	// Tick 은 서버의 바라보기 회전만 한다 — 클라는 복제된 회전을 따라가므로 적 수(최대 100)만큼의 빈 Tick 을 끈다.
	// (적 BP 들에는 Event Tick 로직이 없다. 타임라인 · 이동 · 메시 등 컴포넌트 Tick 은 영향 없음)
	if (!HasAuthority())
	{
		SetActorTickEnabled(false);
	}

	// 화면에 안 보이는 적은 몽타주(공격 · 피격 — 노티파이 포함)만 돌리고 애니메이션 그래프 갱신은 건너뛴다.
	// BP 들이 AlwaysTickPose 로 저장돼 있어 생성자 기본값으로는 바뀌지 않으므로 여기서 덮는다
	GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickMontagesWhenNotRendered;
	// URO 가 평가를 건너뛴 프레임에는 물리 바디 · 바운드도 옮기지 않는다 (평가한 프레임에만 따라간다)
	GetMesh()->bSkipKinematicUpdateWhenInterpolating = true;
	GetMesh()->bSkipBoundsUpdateWhenInterpolating = true;

	// 움직이는 적마다 붙은 컴포넌트의 쓸데없는 비용을 덜어 낸다 (웨이브 적 90마리 트레이스, 2026-12-08).
	// 생성자 기본값을 BP 가 덮었을 수 있어 여기서 다시 맞춘다.
	// - 체력바: 충돌 없음. 카메라를 향해 돌 때마다 겹침 검사(UI 프로필)를 했다
	// - 메시가 없는 무기 컴포넌트(개 등): 틱할 일이 없다
	if (HealthBar)
	{
		HealthBar->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		HealthBar->SetGenerateOverlapEvents(false);
	}
	if (Weapon && !Weapon->GetSkeletalMeshAsset())
	{
		Weapon->SetComponentTickEnabled(false);
	}

	// 커스텀 히트박스 자동 수집 및 콜리전 설정
	SetupHitboxComponents();

	// 웨이브 외곽선 적용 (서버는 SetWaveOutlineLevel에서, 클라는 OnRep에서 호출되지만
	// 컴포넌트 초기화 타이밍 이슈 방지용으로 BeginPlay에서도 한 번 재적용)
	ApplyWaveOutline();

	// GameBalanceConfig에서 밸런스 값 적용 (서버에서만)
	if (HasAuthority())
	{
		if (const UGameBalanceConfig* BalanceConfig = UDRAbilitySystemLibrary::GetGameBalanceConfig(this))
		{
			// 적 전투 설정
			HitReactingMoveSpeed = BalanceConfig->EnemyCombat.HitReactingMoveSpeed;
			LifeSpan = BalanceConfig->EnemyCombat.LifeSpan;
			PartDropForce = BalanceConfig->EnemyCombat.PartDropForce;

			// 광폭화 설정
			EnrageHealthThreshold = BalanceConfig->EnemyEnrage.EnrageHealthThreshold;
			EnrageAttackSpeedMultiplier = BalanceConfig->EnemyEnrage.EnrageAttackSpeedMultiplier;

			// 벽 스턴 설정
			MinSpeedForStun = BalanceConfig->WallStun.MinSpeedForStun;
			WallStunDuration = BalanceConfig->WallStun.WallStunDuration;
			StunImmunityDuration = BalanceConfig->WallStun.StunImmunityDuration;

			// 물 시스템 설정
			WaterReductionPerAttack = BalanceConfig->GetWaterReductionAmount();
			bReduceWaterRewardOnAttack = BalanceConfig->WaterSystem.bReduceWaterRewardOnAttack;
			WaterExplosionRadius = BalanceConfig->WaterSystem.WaterExplosionRadius;
		}
	}

	// GAS 초기화
	InitAbilityActorInfo();
	// 서버에서만 시작 어빌리티 부여
	if (HasAuthority())
	{
		UDRAbilitySystemLibrary::GiveStartupAbilities(this, AbilitySystemComponent, CharacterClass);

		// CharacterClassInfo에서 DeathAbilities 정보 가져오기
		if (UCharacterClassInfo* CharacterClassInfo = UDRAbilitySystemLibrary::GetCharacterClassInfo(this))
		{
			const FCharacterClassDefaultInfo& ClassInfo = CharacterClassInfo->GetClassDefaultInfo(CharacterClass);
			DeathAbilities = ClassInfo.DeathAbilities;
		}
	}

	if (UDRUserWidget* DRUserWidget = Cast<UDRUserWidget>(HealthBar->GetUserWidgetObject()))
	{
		DRUserWidget->SetWidgetController(this);
}

	// 어트리뷰트 변화 이벤트 바인딩
	if (const UDRAttributeSet* DRAS = Cast<UDRAttributeSet>(AttributeSets))
	{
// 체력 변화 델리게이트 바인딩
		AbilitySystemComponent->GetGameplayAttributeValueChangeDelegate(DRAS->GetHealthAttribute()).AddLambda(
			[this](const FOnAttributeChangeData& Data)
			{
				OnHealthChanged.Broadcast(Data.NewValue);
			}
		);
		AbilitySystemComponent->GetGameplayAttributeValueChangeDelegate(DRAS->GetMaxHealthAttribute()).AddLambda(
			[this](const FOnAttributeChangeData& Data)
			{
				OnMaxHealthChanged.Broadcast(Data.NewValue);
			}
		);

		// 히트 리액션 태그 이벤트 바인딩
		AbilitySystemComponent->RegisterGameplayTagEvent(FDRGameplayTags::Get().Effects_HitReact, EGameplayTagEventType::NewOrRemoved).AddUObject(
			this,
			&ADREnemy::HitReactTagChanged
		);

		// 초기값 브로드캐스트
		OnHealthChanged.Broadcast(DRAS->GetHealth());
		OnMaxHealthChanged.Broadcast(DRAS->GetMaxHealth());
	}

	// 물리 충돌 이벤트 바인딩 (넉백 처리용)
	if (GetCapsuleComponent())
	{
		GetCapsuleComponent()->OnComponentHit.AddDynamic(this, &ADREnemy::OnHit);
		GetCapsuleComponent()->SetNotifyRigidBodyCollision(true);
	}

	// 부품 운반자인 경우 설정
	if (bCarriesPart)
	{
		if (PartMeshComponent)
		{
			PartMeshComponent->SetVisibility(true);
		}

		// 블랙보드에 부품 보유 상태 설정
		if (HasAuthority() && DRAIController && DRAIController->GetBlackboardComponent())
		{
			DRAIController->GetBlackboardComponent()->SetValueAsBool(DRBlackboardKeys::HasPart, true);
		}
	}
}

void ADREnemy::InitAbilityActorInfo()
{
	// GAS 초기화
	AbilitySystemComponent->InitAbilityActorInfo(this, this);
	// AbilityActorInfoSet(플레이어 HUD 용 콜백)은 묶지 않는다 — 적 ASC 에는 듣는 UI 가 없다
	// 스턴 태그 이벤트 바인딩
	AbilitySystemComponent->RegisterGameplayTagEvent(FDRGameplayTags::Get().Debuff_Stun, EGameplayTagEventType::NewOrRemoved).AddUObject(this, &ADREnemy::StunTagChanged);
	// 도발 표시 — 태그가 Minimal 복제로 클라에도 오므로 모든 머신에서 바인딩한다
	AbilitySystemComponent->RegisterGameplayTagEvent(FDRGameplayTags::Get().Debuff_Taunted, EGameplayTagEventType::NewOrRemoved).AddUObject(this, &ADREnemy::TauntedTagChanged);
	// 포효 버프 표시 — 도발과 같다 (태그 Minimal 복제)
	AbilitySystemComponent->RegisterGameplayTagEvent(FDRGameplayTags::Get().Buff_Elite_Roar, EGameplayTagEventType::NewOrRemoved).AddUObject(this, &ADREnemy::RoarBuffTagChanged);

	// 서버에서만 기본 어트리뷰트 초기화
	if (HasAuthority())
	{
		InitializeDefaultAttributes();
	}
	OnAscRegistered.Broadcast(AbilitySystemComponent);
}

void ADREnemy::InitializeDefaultAttributes() const
{
	// 캐릭터 클래스와 레벨에 따른 기본 어트리뷰트 초기화
	UDRAbilitySystemLibrary::InitializeDefaultAttributes(this, CharacterClass, Level, AbilitySystemComponent);
}

void ADREnemy::TauntedTagChanged(const FGameplayTag CallbackTag, int32 NewCount)
{
	RefreshTagDrivenVFX();
}

void ADREnemy::RefreshTagDrivenVFX()
{
	if (GetNetMode() == NM_DedicatedServer) return;

	const bool bTaunted = !bDead && AbilitySystemComponent &&
		AbilitySystemComponent->HasMatchingGameplayTag(FDRGameplayTags::Get().Debuff_Taunted);

	if (bTaunted)
	{
		if (!TauntedVFXComponent && TauntedVFX)
		{
			// 소켓이 있으면 메시 소켓, 없으면 캡슐 꼭대기 — 적마다 스켈레톤이 달라 캡슐이 공통 기준이다
			const bool bUseSocket = !TauntedVFXSocket.IsNone() && GetMesh() && GetMesh()->DoesSocketExist(TauntedVFXSocket);
			USceneComponent* AttachTo = bUseSocket ? static_cast<USceneComponent*>(GetMesh()) : GetCapsuleComponent();
			const float BaseZ = (!bUseSocket && GetCapsuleComponent()) ? GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight() : 0.f;

			TauntedVFXComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(
				TauntedVFX, AttachTo, bUseSocket ? TauntedVFXSocket : NAME_None,
				FVector(0.f, 0.f, BaseZ + TauntedVFXHeightOffset), FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset,
				/*bAutoDestroy*/ false, /*bAutoActivate*/ false);
			// ★TauntEnemy_NS 이미터는 Local Space 여야 머리를 따라다닌다(월드 공간이면 처음 위치에 남는다).
			//   크기는 에셋의 스프라이트 크기로 정한다 — 나이아가라 스프라이트는 컴포넌트 스케일을 따르지 않는다.
		}
		if (TauntedVFXComponent && !TauntedVFXComponent->IsActive())
		{
			TauntedVFXComponent->Activate(true);
		}
	}
	else if (TauntedVFXComponent && TauntedVFXComponent->IsActive())
	{
		TauntedVFXComponent->Deactivate();
	}

	// 포효 버프 표시 — 캡슐 바닥(발밑)에 붙인다. 적마다 몸 크기가 달라 캡슐 크기를 User 값으로 넘긴다
	const bool bRoarBuffed = !bDead && AbilitySystemComponent &&
		AbilitySystemComponent->HasMatchingGameplayTag(FDRGameplayTags::Get().Buff_Elite_Roar);
	UCapsuleComponent* Capsule = GetCapsuleComponent();
	if (bRoarBuffed && Capsule)
	{
		if (!RoarBuffedVFXComponent && RoarBuffedVFX)
		{
			RoarBuffedVFXComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(
				RoarBuffedVFX, Capsule, NAME_None,
				FVector(0.f, 0.f, -Capsule->GetUnscaledCapsuleHalfHeight()), FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset,
				/*bAutoDestroy*/ false, /*bAutoActivate*/ false);
			if (RoarBuffedVFXComponent)
			{
				// 크기는 User 값으로 정한다 — 액터 스케일이 입자 위치에만 들어가 크기와 어긋나지 않게 컴포넌트 스케일은 1
				RoarBuffedVFXComponent->SetUsingAbsoluteScale(true);
				RoarBuffedVFXComponent->SetWorldScale3D(FVector::OneVector);
				RoarBuffedVFXComponent->SetVariableFloat(TEXT("BodyRadius"), Capsule->GetScaledCapsuleRadius());
				RoarBuffedVFXComponent->SetVariableFloat(TEXT("BodyHeight"), Capsule->GetScaledCapsuleHalfHeight() * 2.f);
			}
		}
		if (RoarBuffedVFXComponent && !RoarBuffedVFXComponent->IsActive())
		{
			RoarBuffedVFXComponent->Activate(true);
		}
	}
	else if (RoarBuffedVFXComponent && RoarBuffedVFXComponent->IsActive())
	{
		RoarBuffedVFXComponent->Deactivate();
	}
}

void ADREnemy::RoarBuffTagChanged(const FGameplayTag CallbackTag, int32 NewCount)
{
	RefreshTagDrivenVFX();
}

void ADREnemy::SetRoarAuraRadius(float Radius)
{
	if (!HasAuthority()) return;

	RoarAuraRadius = FMath::Max(Radius, 0.f);
	OnRep_RoarAuraRadius();		// 리슨 서버 화면
	ForceNetUpdate();
}

void ADREnemy::OnRep_RoarAuraRadius()
{
	UpdateRoarAuraVFX();
}

void ADREnemy::UpdateRoarAuraVFX()
{
	if (GetNetMode() == NM_DedicatedServer) return;

	UCapsuleComponent* Capsule = GetCapsuleComponent();
	const bool bOn = RoarAuraRadius > 0.f && !bDead && Capsule;
	if (bOn)
	{
		const FVector Feet(0.f, 0.f, -Capsule->GetUnscaledCapsuleHalfHeight());

		// 범위 데칼 — 가운데에서 고리까지 퍼진 뒤(ExpandMode) 머문다. 고리 = UV 반경 RingUV → 데칼 반 크기 = 반경 / RingUV
		if (!RoarAuraDecal && RoarAuraDecalMaterial)
		{
			constexpr float RingUV = 0.97f;
			const float HalfSize = RoarAuraRadius / RingUV;
			RoarAuraDecal = UGameplayStatics::SpawnDecalAttached(RoarAuraDecalMaterial,
				FVector(RoarAuraDecalDepth, HalfSize, HalfSize), Capsule, NAME_None,
				Feet, FRotator(-90.f, 0.f, 0.f), EAttachLocation::KeepRelativeOffset);
			if (RoarAuraDecal)
			{
				// 크기는 반경으로만 — 액터 스케일이 데칼에 곱해지지 않게
				RoarAuraDecal->SetUsingAbsoluteScale(true);
				RoarAuraDecal->SetWorldScale3D(FVector::OneVector);
				if (UMaterialInstanceDynamic* MID = RoarAuraDecal->CreateDynamicMaterialInstance())
				{
					MID->SetScalarParameterValue(TEXT("RingRadius"), RingUV);
					MID->SetScalarParameterValue(TEXT("WarnStartTime"), GetWorld()->GetTimeSeconds());
					MID->SetScalarParameterValue(TEXT("WarnDuration"), FMath::Max(RoarAuraExpandTime, 0.01f));
				}
			}
		}

		// 경계 불티
		if (!RoarAuraVFXComponent && RoarAuraVFX)
		{
			RoarAuraVFXComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(RoarAuraVFX, Capsule, NAME_None,
				Feet, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, /*bAutoDestroy*/ false, /*bAutoActivate*/ false);
			if (RoarAuraVFXComponent)
			{
				RoarAuraVFXComponent->SetUsingAbsoluteScale(true);
				RoarAuraVFXComponent->SetWorldScale3D(FVector::OneVector);
			}
		}
		if (RoarAuraVFXComponent)
		{
			RoarAuraVFXComponent->SetVariableFloat(TEXT("AuraRadius"), RoarAuraRadius);
			if (!RoarAuraVFXComponent->IsActive())
			{
				RoarAuraVFXComponent->Activate(true);
			}
		}
	}
	else
	{
		// 데칼은 스스로 옅어지며 지워지게 놓아 준다(소유 액터는 그대로 — DestroyOwnerAfterFade false). 다시 켜면 새로 만든다
		if (RoarAuraDecal)
		{
			RoarAuraDecal->SetFadeOut(0.f, FMath::Max(RoarAuraFadeOutTime, 0.01f), false);
			RoarAuraDecal = nullptr;
		}
		if (RoarAuraVFXComponent && RoarAuraVFXComponent->IsActive())
		{
			RoarAuraVFXComponent->Deactivate();
		}
	}
}

void ADREnemy::StunTagChanged(const FGameplayTag CallbackTag, int32 NewCount)
{
	Super::StunTagChanged(CallbackTag, NewCount);

	// AI 블랙보드에 스턴 상태 업데이트
	if (DRAIController && DRAIController->GetBlackboardComponent())
	{
		UBlackboardComponent* BB = DRAIController->GetBlackboardComponent();
		BB->SetValueAsBool(DRBlackboardKeys::Stunned, bIsStunned);

		// 스턴 시 타겟 정보 초기화 (어그로 리셋)
		if (bIsStunned)
		{
			BB->ClearValue(DRBlackboardKeys::FirstAttacker);
			BB->SetValueAsBool(DRBlackboardKeys::HasFirstAttacker, false);
			BB->ClearValue(DRBlackboardKeys::TargetToFollow);
		}
	}
}

void ADREnemy::OnHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit)
{
	// 서버에서만 넉백 처리
	// 공중에서 죽어 떨어지는 시체도 캡슐이 벽에 부딪힌다 — 기절은 산 적만
	if (!HasAuthority() || bDead) return;

	// 넉백 상태가 아니거나 스턴 면역이면 무시
	if (!bIsBeingKnockedBack || bIsStunImmune) return;

	// 벽인지 확인
	if (!OtherActor) return;

	FString ActorName = OtherActor->GetName();

	// Floor는 무시
	if (ActorName.Contains(TEXT("Floor"))) return;

	// StaticMeshActor인지 확인 (벽)
	if (!ActorName.Contains(TEXT("StaticMeshActor"))) return;

	// 속도 체크 (Impact가 0이므로 속도로 판단)
	FVector Velocity = GetVelocity();
	float Speed = Velocity.Size();

	// 속도 임계값 체크
	if (Speed > MinSpeedForStun)  // MinSpeedForStun = 50.f
	{
		ApplyWallStun();
	}
}

void ADREnemy::ApplyWallStun()
{
	if (bIsStunImmune || !AbilitySystemComponent) return;

	const FDRGameplayTags& GameplayTags = FDRGameplayTags::Get();

	// AttributeSet에서 GE 클래스 가져오기
	UDRAttributeSet* DRAS = Cast<UDRAttributeSet>(AttributeSets);
	if (!DRAS) return;

	TSubclassOf<UGameplayEffect>* StunEffectClass = DRAS->DebuffEffectMap.Find(GameplayTags.Debuff_Stun);
	if (!StunEffectClass || !(*StunEffectClass)) return;

	// 헬퍼 함수로 Spec 생성
	FGameplayEffectSpecHandle SpecHandle = UDRAbilitySystemLibrary::CreateEffectSpec(
		AbilitySystemComponent, *StunEffectClass, this);

	if (!SpecHandle.IsValid()) return;

	SpecHandle.Data->SetDuration(WallStunDuration, true);

	// 적용
	AbilitySystemComponent->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());

	// 넉백 해제 및 면역 설정
	bIsBeingKnockedBack = false;
	bIsStunImmune = true;

	float TotalImmunityTime = WallStunDuration + StunImmunityDuration;
	GetWorld()->GetTimerManager().SetTimer(
		StunImmunityTimerHandle,
		this,
		&ADREnemy::EndStunImmunity,
		TotalImmunityTime,
		false
	);
}

void ADREnemy::EndStunImmunity()
{
	bIsStunImmune = false;
}

void ADREnemy::SetupHitboxComponents()
{
	// "Hitbox" 태그가 달린 ShapeComponent 자동 수집
	TArray<UShapeComponent*> AllShapeComponents;
	GetComponents<UShapeComponent>(AllShapeComponents);

	for (UShapeComponent* Comp : AllShapeComponents)
	{
		if (Comp && Comp->ComponentHasTag(TEXT("Hitbox")))
		{
			HitboxComponents.Add(Comp);
		}
	}

	if (HitboxComponents.Num() == 0) return;

	bUseCustomHitbox = true;

	// CapsuleComponent에서 피격 판정 비활성화 (이동 전용으로 전환)
	UCapsuleComponent* Capsule = GetCapsuleComponent();
	Capsule->SetCollisionResponseToChannel(ECC_Projectile, ECR_Ignore);
	Capsule->SetCollisionResponseToChannel(ECC_Target, ECR_Ignore);

	// Mesh에서도 피격 판정 비활성화 (커스텀 히트박스가 대체)
	GetMesh()->SetCollisionResponseToChannel(ECC_Projectile, ECR_Ignore);

	// 커스텀 히트박스 - 피격 판정 전용 (Query Only, 물리 충돌 없음)
	for (UShapeComponent* Hitbox : HitboxComponents)
	{
		Hitbox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Hitbox->SetCollisionObjectType(ECC_Pawn);
		Hitbox->SetCollisionResponseToAllChannels(ECR_Ignore);
		Hitbox->SetCollisionResponseToChannel(ECC_Projectile, ECR_Overlap);
		Hitbox->SetCollisionResponseToChannel(ECC_Target, ECR_Overlap);
		Hitbox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Hitbox->SetGenerateOverlapEvents(true);
	}
}

void ADREnemy::GrantWaterToPlayers()
{
	if (!HasAuthority() || !WaterGrantEffectClass) return;

	const UDRAttributeSet* DRAS = Cast<UDRAttributeSet>(AttributeSets);
	if (!DRAS) return;

	const float CurrentWater = DRAS->GetWater();
	// 일반 적은 물이 없으면 지급하지 않음, 보스는 항상 지급
	if (CurrentWater <= 0.f && !bIsBoss) return;

	TArray<AActor*> PlayersToGrant;

	if (bIsBoss)
	{
		// 보스: 맵 전체 플레이어에게 지급 (월드 전체 액터 순회 대신 GameState 플레이어 목록 사용)
		if (const ADRGameStateBase* GS = GetWorld()->GetGameState<ADRGameStateBase>())
		{
			for (ADRCharacter* Player : GS->GetAlivePlayers())
			{
				PlayersToGrant.Add(Player);
			}
		}
	}
	else
	{
		// 일반 적: 폭발 반경 내 플레이어에게만 지급
		TArray<FOverlapResult> OverlapResults;
		FCollisionQueryParams QueryParams;
		QueryParams.AddIgnoredActor(this);

		GetWorld()->OverlapMultiByChannel(
			OverlapResults,
			GetActorLocation(),
			FQuat::Identity,
			ECC_Pawn,
			FCollisionShape::MakeSphere(WaterExplosionRadius),
			QueryParams
		);

		for (const FOverlapResult& Result : OverlapResults)
		{
			if (ADRCharacter* Player = Cast<ADRCharacter>(Result.GetActor()))
			{
				PlayersToGrant.AddUnique(Player);
			}
		}
	}

	// 각 플레이어에게 물 지급 GameplayEffect 적용
	const FDRGameplayTags& GameplayTags = FDRGameplayTags::Get();

	// 실제로 물을 받은 플레이어 — 끝에서 물방울 연출로 보낸다
	TArray<APawn*> Rewarded;

	for (AActor* Player : PlayersToGrant)
	{
		UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Player);
		if (!TargetASC) continue;

		const UDRAttributeSet* TargetAS = Cast<UDRAttributeSet>(
			TargetASC->GetAttributeSet(UDRAttributeSet::StaticClass())
		);
		if (!TargetAS) continue;

		// 헬퍼 함수로 Spec 생성
		FGameplayEffectSpecHandle SpecHandle = UDRAbilitySystemLibrary::CreateEffectSpec(
			AbilitySystemComponent, WaterGrantEffectClass, this);

		if (SpecHandle.IsValid())
		{
			float WaterAmount = CurrentWater;

			if (bIsBoss)
			{
				// 보스는 MaxWater까지 채워주기
				WaterAmount = TargetAS->GetMaxWater() - TargetAS->GetWater();
			}

			// 업그레이드 칩의 "물 획득량" 배율 (대상 플레이어별로 다르다)
			if (const APawn* TargetPawn = Cast<APawn>(Player))
			{
				if (const ADRPlayerState* TargetPS = TargetPawn->GetPlayerState<ADRPlayerState>())
				{
					WaterAmount = FMath::Max(0.f,
						TargetPS->GetUpgradeRuntime().Apply(EDRUpgradeStat::WaterGain, WaterAmount));
				}
			}

			// SetByCaller로 지급량 설정
			SpecHandle.Data.Get()->SetSetByCallerMagnitude(
				GameplayTags.Water_SetByCaller_Grant,
				WaterAmount
			);

			// 타겟에게 효과 적용
			TargetASC->ApplyGameplayEffectSpecToTarget(
				*SpecHandle.Data.Get(),
				TargetASC
			);

			if (WaterAmount > 0.f)
			{
				if (APawn* RewardedPawn = Cast<APawn>(Player))
				{
					Rewarded.Add(RewardedPawn);
				}
			}
		}
	}

	if (Rewarded.Num() > 0)
	{
		MulticastPlayWaterReward(Rewarded);
	}
}

#if WITH_EDITOR
EDataValidationResult ADREnemy::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult Result = Super::IsDataValid(Context);
	if (!TauntedVFX)
	{
		Context.AddWarning(FText::FromString(TEXT("TauntedVFX 가 비어 있다 — 도발당해도 머리 위 표시가 안 나온다 (TauntEnemy_NS 지정)")));
	}
	return Result;
}
#endif

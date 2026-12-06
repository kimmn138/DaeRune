// Copyright DaeRune


#include "Character/DRCharacter.h"
#include "Character/DRCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "AbilitySystemComponent.h"
#include "DRGameplayTags.h"
#include "AbilitySystem/DRAbilitySystemComponent.h"
#include "AbilitySystem/DRAbilitySystemLibrary.h"
#include "AbilitySystem/Data/GameBalanceConfig.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Player/DRPlayerController.h"
#include "Player/DRPlayerState.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "AbilitySystem/Debuff/DebuffNiagaraComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "UI/HUD/DRHUD.h"
#include "AbilitySystem/DRPlayerAttributeSet.h"
#include "Actor/DRCleanserPart.h"
#include "Actor/DRCleanserSite.h"
#include "Net/UnrealNetwork.h"
#include "Game/DRGameUserSettings.h"
#include "UObject/UObjectIterator.h"
#include "Components/WidgetComponent.h"
#include "Game/DRLobbyGameState.h"
#include "Game/DRTutorialGameMode.h"
#include "Character/DRFacialExpressionComponent.h"
#include "AbilitySystem/DRSynergyAuraComponent.h"
#include "Character/DRRobotVacuumCharacter.h"
#include "Actor/Stage2/DRS2TrainCar.h"
#include "DRAbilityTypes.h"
#include "DRAssetManager.h"
#include "Sound/DRSoundDataAsset.h"
#include "Kismet/GameplayStatics.h"
#include "Components/AudioComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Game/DRGameInstance.h"
#include "Game/DRCosmeticCatalog.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "DaeRune/DRLogChannels.h"
#include "Misc/ScopeExit.h"
#include "NiagaraSystem.h"
#include "Combat/DRWaterCannonVFXComponent.h"
#include "Components/PointLightComponent.h"
#include "Misc/DataValidation.h"

ADRCharacter::ADRCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UDRCharacterMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	// 아군 판정용 액터 태그 — UDRAbilitySystemLibrary::IsNotFriend가 "Player" 태그 쌍으로 아군을 판정한다.
	// BP마다 수동 추가에 의존하면 새 클래스(BP_DRVacuumCleaner 등)에서 누락 시 아군 오사(誤射)가 발생 (Plan3 §15.4)
	Tags.AddUnique(FName("Player"));

	// 이동 방향으로 회전 설정
	GetCharacterMovement()->bOrientRotationToMovement = false;
	GetCharacterMovement()->RotationRate = FRotator(0.f, 400.f, 0.f);
	GetCharacterMovement()->bConstrainToPlane = true;
	GetCharacterMovement()->bSnapToPlaneAtStart = true;

	// Pawn 간 겹침 시 밀어내기 속도 제한 (튕김 방지)
	GetCharacterMovement()->MaxDepenetrationWithPawn = 10.f;

	// 공중 조작 — 엔진 기본값 0.05 로는 제자리 점프 뒤 방향키를 눌러도 거의 안 움직여 착지 후에야 이동했다.
	// 0.35 = UE 3인칭 템플릿 값. 플레이어 BP 4종은 이 값을 덮어쓰지 않는다 (튜닝 시트 AirControl 로 조절 가능)
	// 달리기 점프 뒤 방향 전환은 이 값이 아니라 UDRCharacterMovementComponent::bInstantAirTurnWhileJumping 이 맡는다
	GetCharacterMovement()->AirControl = 0.35f;

	// 카메라 붐 설정
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(GetCapsuleComponent());
	CameraBoom->SetRelativeLocation(FVector(30.f, 0.f, 50.f));
	CameraBoom->TargetArmLength = 0.f;
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bDoCollisionTest = false;

	// 따라다니는 카메라 설정
	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	// 1인칭 메쉬 설정
	FirstPersonMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("FirstPersonMesh"));
	FirstPersonMesh->SetupAttachment(FollowCamera); 
	FirstPersonMesh->SetOnlyOwnerSee(true);
	FirstPersonMesh->bCastDynamicShadow = false;
	FirstPersonMesh->CastShadow = false;
	FirstPersonMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// 뷰모델 depth 압축 머티리얼(WPO)이 정점을 카메라 쪽으로 당기므로,
	// 원래 bounds 기준으로 프러스텀 컬링되면 카메라 회전 시 메시가 사라진다(pop).
	// bounds를 넉넉히 키워 컬링을 방지한다.
	FirstPersonMesh->BoundsScale = 4.f;

	// 3인칭 메시 설정
	GetMesh()->SetOwnerNoSee(true);

	// 물대포 물줄기 · 착탄 이펙트 (정원사만 켠다 — 꺼져 있는 동안은 틱도 없다)
	WaterCannonVFX = CreateDefaultSubobject<UDRWaterCannonVFXComponent>(TEXT("WaterCannonVFX"));

	// 호스트(Listen Server)에서 simulated/autonomous proxy의 AnimBP가 항상 평가되고 본도 갱신되도록 강제.
	// AlwaysTickPose만으로는 본 갱신이 가시성 판정에 게이팅되어 시각적으로 안 보일 수 있음.
	// AlwaysTickPoseAndRefreshBones는 가시성/거리와 무관하게 매 프레임 본까지 새로고침.
	GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

	// URO(Update Rate Optimizations) 비활성화 — 거리 기반 tick 스로틀링으로 인한 누락 방지.
	// 코옵 PvE 게임이라 동시 플레이어 수가 적어 성능 영향 미미.
	GetMesh()->bEnableUpdateRateOptimizations = false;

	// 1인칭 부품 메시 생성 (픽업 전에는 비활성)
	FirstPersonPartMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FirstPersonPartMesh"));
	FirstPersonPartMesh->SetupAttachment(FirstPersonMesh, FName("TestPartHand"));
	FirstPersonPartMesh->SetOnlyOwnerSee(true);
	FirstPersonPartMesh->bCastDynamicShadow = false;
	FirstPersonPartMesh->CastShadow = false;
	FirstPersonPartMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FirstPersonPartMesh->SetVisibility(false);
	// FirstPersonMesh와 동일한 이유(뷰모델 depth 압축 WPO)로 bounds 확장
	FirstPersonPartMesh->BoundsScale = 4.f;

	// 3인칭 부품 메시 생성 (픽업 전에는 비활성)
	ThirdPersonPartMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ThirdPersonPartMesh"));
	ThirdPersonPartMesh->SetupAttachment(GetMesh(), FName("TestPartHand"));
	ThirdPersonPartMesh->SetOwnerNoSee(true);
	ThirdPersonPartMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ThirdPersonPartMesh->SetVisibility(false);

	// 컨트롤러 회전 설정
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;
	bUseControllerRotationYaw = true;

	// 표정 컴포넌트 생성
	FacialExpressionComponent = CreateDefaultSubobject<UDRFacialExpressionComponent>(TEXT("FacialExpression"));

	// 시너지 오라 컴포넌트 (Plan3(공용칩) §17.7).
	// 항상 붙여 두되 칩이 없으면 타이머가 아예 돌지 않으므로 비용이 0 이다.
	SynergyAuraComponent = CreateDefaultSubobject<UDRSynergyAuraComponent>(TEXT("SynergyAura"));

	// 부품 시스템 초기화
	bIsCarryingPart = false;
	CarriedPart = nullptr;
}

void ADRCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ADRCharacter, bIsCarryingPart);
	DOREPLIFETIME(ADRCharacter, CarriedPart);
	DOREPLIFETIME(ADRCharacter, PlayerCharacterClass);
	DOREPLIFETIME(ADRCharacter, DisplaySkinIds);	// 대기실 디스플레이 전용 (Plan(옷장) M5)

	// 탑승 시스템 (라이더 측)
	DOREPLIFETIME(ADRCharacter, MountedOn);

	// 열차 좌석 (Plan6 §5.7)
	DOREPLIFETIME(ADRCharacter, SeatedOn);

	// WaterPump 3P 빔 리플리케이트
	DOREPLIFETIME(ADRCharacter, bWaterPumpActive);
	DOREPLIFETIME_CONDITION(ADRCharacter, WaterPumpBeamEndPoint, COND_SkipOwner);
	DOREPLIFETIME(ADRCharacter, WaterPumpWeaponRange);

	// 사망 몽타주 인덱스 (서버 결정, 모든 클라이언트 동일 인덱스 재생)
	DOREPLIFETIME(ADRCharacter, DeathMontageIndex);

	// 공속 버프 스택 · 한도 — 다른 클라의 3인칭 발사구 조명 단계용 (GE 스택은 소유 클라에만 온다)
	DOREPLIFETIME(ADRCharacter, AttackSpeedBuffStacks);
	DOREPLIFETIME(ADRCharacter, AttackSpeedBuffMaxStacks);
}

void ADRCharacter::OnRep_MountedOn()
{
	// 클라이언트 보정: 액터 attach는 AttachmentReplication으로 복제되지만
	// CMC를 가진 Character는 클라 CMC가 위치를 덮어쓸 수 있어 이동모드/attach를 직접 맞춘다 (Plan3 §5.2)
	if (MountedOn)
	{
		GetCharacterMovement()->SetMovementMode(MOVE_None);
		GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);

		if (GetAttachParentActor() != MountedOn)
		{
			AttachToMountSocket(MountedOn);
		}
	}
	else
	{
		if (GetAttachParentActor())
		{
			DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
		}

		GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);

		// 하차 후 이동 복구 (서버는 DismountRider에서 MOVE_Falling 설정)
		if (GetCharacterMovement()->MovementMode == MOVE_None)
		{
			GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		}
	}
}

void ADRCharacter::AttachToMountSocket(ADRRobotVacuumCharacter* Mount)
{
	if (!Mount || !Mount->GetMesh()) return;

	if (!Mount->GetMesh()->DoesSocketExist(Mount->RideSocketName))
	{
		UE_LOG(LogDR, Warning, TEXT("ADRCharacter::AttachToMountSocket: 마운트 메시에 '%s' 소켓이 없습니다 — 메시 루트에 부착됩니다."),
			*Mount->RideSocketName.ToString());
	}

	// 부모 = 청소기 캡슐(루트). 캐릭터 캡슐은 요만 돌고 절대 기울지 않으므로
	// 본 소켓을 부모로 삼을 때처럼 애니메이션 회전이 라이더 자세에 새어들 수 없다.
	// 지상과 동일하게 bUseControllerRotationYaw가 몸의 좌우 회전을 소유한다.
	AttachToComponent(Mount->GetCapsuleComponent(), FAttachmentTransformRules::KeepWorldTransform);

	// 탑승 자세 초기화: 피치/롤 제거, 요만 유지 (똑바로 서기)
	SetActorRotation(FRotator(0.f, GetActorRotation().Yaw, 0.f));

	// 발이 소켓 위에 오도록 초기 위치 세팅 — 이후는 청소기 Tick이 매 프레임 소켓 위치로 갱신
	SetActorLocation(Mount->GetMesh()->GetSocketLocation(Mount->RideSocketName) + FVector(0.f, 0.f, GetMountZOffset()));
}

float ADRCharacter::GetMountZOffset() const
{
	// 정렬 소켓이 있으면 그 소켓의 액터 공간 높이로 탑승 높이 결정 (예: 발바닥 소켓 Z=-88 → 88만큼 올림).
	// XY는 무시 — 회전축(캡슐 수직축)이 항상 좌석 위에 있어야 제자리 회전이 된다.
	if (GetMesh() && !MountAlignSocketName.IsNone() && GetMesh()->DoesSocketExist(MountAlignSocketName))
	{
		return -GetMesh()->GetSocketTransform(MountAlignSocketName, RTS_Actor).GetLocation().Z;
	}
	return GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
}

void ADRCharacter::PropagateSharedDamage(float Damage, const FGameplayEffectContextHandle& SourceContext)
{
	if (!HasAuthority() || Damage <= 0.f) return;

	// 재전파 방지: 이미 마운트 공유로 들어온 데미지는 다시 퍼뜨리지 않는다 (Plan3 §5.4)
	if (UDRAbilitySystemLibrary::GetSourceAbilityTags(SourceContext).HasTag(FDRGameplayTags::Get().Damage_MountShared))
	{
		return;
	}

	// 전파 대상 = 직접 연결된 위/아래 1홉 (내가 탄 청소기 + 내 위의 라이더)
	TArray<ADRCharacter*> LinkedCharacters;
	if (IsValid(MountedOn))
	{
		LinkedCharacters.Add(MountedOn);
	}
	if (const ADRRobotVacuumCharacter* SelfVacuum = Cast<ADRRobotVacuumCharacter>(this))
	{
		if (IsValid(SelfVacuum->RiderOnTop))
		{
			LinkedCharacters.Add(SelfVacuum->RiderOnTop);
		}
	}
	// ★Plan5(탑승칩)★ GE 적용부는 ApplyMountSharedDamageTo 로 뽑았다 — ② 이전분도 같은 함수를 지난다 (D-91). 동작은 그대로
	for (ADRCharacter* Linked : LinkedCharacters)
	{
		ApplyMountSharedDamageTo(Linked, Damage);
	}
}

bool ADRCharacter::ApplyMountSharedDamageTo(ADRCharacter* Target, float Damage)
{
	if (!HasAuthority() || !IsValid(Target) || Target->bDead) return false;
	if (Damage <= 0.f) return true;

	if (!MountSharedDamageEffectClass)
	{
		UE_LOG(LogDR, Warning, TEXT("PropagateSharedDamage: MountSharedDamageEffectClass 미설정 (%s BP에서 GE_Damage 지정 필요)"), *GetName());
		return false;
	}

	UAbilitySystemComponent* SelfASC = GetAbilitySystemComponent();
	UAbilitySystemComponent* TargetASC = Target->GetAbilitySystemComponent();
	if (!SelfASC || !TargetASC) return false;

	// Source = 넘겨주는 사람 ASC (플레이어→플레이어라 물 보상/킬크레딧 왜곡 없음).
	// 주는 피해 배율은 ExecCalc 가 MountShared 를 보고 건너뛴다 (Plan5 D-82)
	const FDRGameplayTags& DRTags = FDRGameplayTags::Get();
	FDamageEffectParams Params;
	Params.WorldContextObject = this;
	Params.DamageGameplayEffectClass = MountSharedDamageEffectClass;
	Params.SourceAbilitySystemComponent = SelfASC;
	Params.TargetAbilitySystemComponent = TargetASC;
	Params.BaseDamage = Damage;
	Params.DamageType = DRTags.Damage_Physical;
	Params.SourceAbilityTags.AddTag(DRTags.Damage_MountShared);   // ★필수★ — 빠지면 탑 안에서 무한 반복 (Plan5 T-74)

	UDRAbilitySystemLibrary::ApplyDamageEffect(Params);
	return true;
}

void ADRCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	// 서버에서 GAS 초기화 및 어트리뷰트 적용
	InitAbilityActorInfo();

	// UPlayerCharacterClassInfo 기반으로 어빌리티 부여
	// 튜토리얼 모드에서는 자동 부여를 건너뛴다 (튜토리얼 매니저가 목표별로 순차 부여)
	if (HasAuthority())
	{
		const bool bIsTutorial = GetWorld() && Cast<ADRTutorialGameMode>(GetWorld()->GetAuthGameMode()) != nullptr;
		if (!bIsTutorial)
		{
			UDRAbilitySystemLibrary::GivePlayerStartupAbilities(this, AbilitySystemComponent, PlayerCharacterClass);
		}
	}

	InitializeMoveSpeedBinding();
	InitializeHealSoundBinding();

	// 대기실 상태이면 카메라 자동 관리 비활성화 (Possess로 인한 ViewTarget 자동 전환 방지)
	if (ADRPlayerController* DRPC = Cast<ADRPlayerController>(NewController))
	{
		if (DRPC->bIsInWaitingRoom)
		{
			DRPC->bAutoManageActiveCameraTarget = false;
		}
	}

	// 입고 있는 옷 — PlayerState 가 폰보다 먼저 와 있던 경우의 치유 경로 (서버 · 리슨 호스트, Plan(옷장) M3)
	ApplyCosmeticsFromPlayerState();
}

void ADRCharacter::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();

	// 클라이언트에서 GAS 초기화
	InitAbilityActorInfo();
	InitializeMoveSpeedBinding();
	InitializeHealSoundBinding();

	// 클라이언트 쪽 같은 치유 경로 — 다른 플레이어의 폰도 여기로 온다 (Plan(옷장) M3)
	ApplyCosmeticsFromPlayerState();
}

void ADRCharacter::ApplyCosmeticsFromPlayerState()
{
	if (const ADRPlayerState* DRPS = GetPlayerState<ADRPlayerState>())
	{
		ApplyCosmeticSkins(DRPS->GetEquippedSkinIds());
	}
}

void ADRCharacter::SetDisplaySkinIds(const TArray<FName>& InSkinIds)
{
	if (!HasAuthority()) return;

	DisplaySkinIds = InSkinIds;
	ApplyCosmeticSkins(DisplaySkinIds);	// 리슨 호스트 화면 (Plan(옷장) T-23)
}

void ADRCharacter::OnRep_DisplaySkinIds()
{
	ApplyCosmeticSkins(DisplaySkinIds);
}

void ADRCharacter::OnRep_Stunned()
{
	if (UDRAbilitySystemComponent* DRASC = Cast<UDRAbilitySystemComponent>(AbilitySystemComponent))
	{
		const FDRGameplayTags& GameplayTags = FDRGameplayTags::Get();
		// 입력 차단 태그들 설정
		FGameplayTagContainer BlockedTags;
		BlockedTags.AddTag(GameplayTags.Player_Block_InputHeld);
		BlockedTags.AddTag(GameplayTags.Player_Block_InputPressed);
		BlockedTags.AddTag(GameplayTags.Player_Block_InputReleased);
		if (bIsStunned)
		{
			// 스턴 시작: 입력 차단 + 스턴 이펙트 활성화
			DRASC->AddLooseGameplayTags(BlockedTags);
			StunDebuffComponent->Activate();
		}
		else
		{
			// 스턴 종료: 입력 복구 + 스턴 이펙트 비활성화
			DRASC->RemoveLooseGameplayTags(BlockedTags);
			StunDebuffComponent->Deactivate();
		}
	}
}

void ADRCharacter::OnRep_Burned()
{
	if (bIsBurned)
	{
		BurnDebuffComponent->Activate();
	}
	else
	{
		BurnDebuffComponent->Deactivate();
	}
}

void ADRCharacter::RefreshNearbyInteractions()
{
	if (!IsLocallyControlled()) return;

	TArray<AActor*> Overlapping;
	GetOverlappingActors(Overlapping, ADRCleanserSite::StaticClass());
	for (AActor* Actor : Overlapping)
	{
		if (!IsValid(Actor)) continue;
		if (ADRCleanserSite* Site = Cast<ADRCleanserSite>(Actor))
		{
			Site->RefreshOverlapStateFor(this);
		}
	}

	Overlapping.Reset();
	GetOverlappingActors(Overlapping, ADRCleanserPart::StaticClass());
	for (AActor* Actor : Overlapping)
	{
		if (!IsValid(Actor)) continue;
		if (ADRCleanserPart* Part = Cast<ADRCleanserPart>(Actor))
		{
			Part->RefreshOverlapStateFor(this);
		}
	}

	// 청소기 탑승 감지 — 로비 슬롯 · 시작 지점에서 청소기 옆(300 안)에 나란히 스폰되면
	// 오버랩 시작 때 아직 컨트롤러가 없어 감지가 안 켜졌다 (범위를 나갔다 와야 F 가 먹혔다)
	Overlapping.Reset();
	GetOverlappingActors(Overlapping, ADRRobotVacuumCharacter::StaticClass());
	for (AActor* Actor : Overlapping)
	{
		if (ADRRobotVacuumCharacter* Mount = Cast<ADRRobotVacuumCharacter>(Actor); IsValid(Mount) && Mount != this)
		{
			Mount->RefreshMountOverlapStateFor(this);
		}
	}
}

bool ADRCharacter::PickupPart(ADRCleanserPart* Part)
{
	if (!HasAuthority() || !Part || bIsCarryingPart) return false;

	// 부품 획득 처리
	Part->PickupPart(this);

	SetCarryingState(true, Part);

	// 획득 시간 기록
	LastPartPickupTime = GetWorld()->GetTimeSeconds();

	// PlayerController에게 UI 표시 요청
	if (ADRPlayerController* PC = Cast<ADRPlayerController>(GetController()))
	{
		PC->ClientShowPartPickupUI();
	}

	return true;
}

void ADRCharacter::InstallCarriedPart()
{
	if (!HasAuthority() || !bIsCarryingPart || !CarriedPart) return;

	// 부품 설치 처리
	CarriedPart->InstallPart();

	SetCarryingState(false);
}

void ADRCharacter::DropCarriedPart()
{
	// 서버에서만 실행
	if (!HasAuthority()) return;

	// 부품을 들고 있지 않으면 무시
	if (!bIsCarryingPart || !CarriedPart) return;

	// 쿨다운 체크
	const float CurrentTime = GetWorld()->GetTimeSeconds();
	const float TimeSincePickup = CurrentTime - LastPartPickupTime;
	if (TimeSincePickup < PartDropCooldown) return;

	DoDropCarriedPart();
}

bool ADRCharacter::CanDropCarriedPartNow() const
{
	const UWorld* World = GetWorld();
	return bIsCarryingPart && World && World->GetTimeSeconds() - LastPartPickupTime >= PartDropCooldown;
}

void ADRCharacter::ForceDropCarriedPart()
{
	// 서버 권한에서만 실행
	if (!HasAuthority()) return;

	// 부품을 들고 있지 않으면 무시
	if (!bIsCarryingPart || !CarriedPart) return;

	// 피격으로 인한 강제 드롭은 쿨다운을 무시한다
	DoDropCarriedPart();
}

void ADRCharacter::DoDropCarriedPart()
{
	// 부품에게 떨어지라고 요청
	CarriedPart->DropFromCarrier();

	SetCarryingState(false);
}

void ADRCharacter::SetCarryingState(bool bNewCarrying, ADRCleanserPart* Part)
{
	if (!HasAuthority()) return;

	bIsCarryingPart = bNewCarrying;
	CarriedPart = bNewCarrying ? Part : nullptr;

	// State.Carrying 태그 토글 (서버 측. 클라 측은 OnRep_bIsCarryingPart 에서)
	// LooseGameplayTag는 카운트가 누적되므로 현재 태그 보유 여부를 확인 후 토글
	if (UDRAbilitySystemComponent* DRASC = Cast<UDRAbilitySystemComponent>(GetAbilitySystemComponent()))
	{
		const FGameplayTag CarryingTag = FDRGameplayTags::Get().State_Carrying;
		const bool bHasTag = DRASC->HasMatchingGameplayTag(CarryingTag);
		if (bNewCarrying && !bHasTag)
		{
			DRASC->AddLooseGameplayTag(CarryingTag);
		}
		else if (!bNewCarrying && bHasTag)
		{
			DRASC->RemoveLooseGameplayTag(CarryingTag);
		}
	}

	RefreshCarriedPartVisuals();

	// 리슨 서버 로컬 캐릭터: OnRep이 호출되지 않으므로 여기서 즉시 재평가
	RefreshNearbyInteractions();
}

void ADRCharacter::UpdateMeshVisibility()
{
	// 로컬 플레이어인지 확인
	const bool bIsLocalPlayer = IsLocallyControlled();

	if (bIsLocalPlayer)
	{
		// 로컬 플레이어: 1인칭 메쉬 보임, 3인칭 메쉬 숨김
		if (FirstPersonMesh)
		{
			FirstPersonMesh->SetVisibility(true);
		}
		GetMesh()->SetVisibility(false);
		if (Weapon)
		{
			Weapon->SetVisibility(false);
		}
	}
	else
	{
		// 다른 플레이어: 3인칭 메쉬 보임, 1인칭 메쉬 숨김
		if (FirstPersonMesh)
		{
			FirstPersonMesh->SetVisibility(false);
		}
		GetMesh()->SetVisibility(true);
		if (Weapon)
		{
			Weapon->SetVisibility(true);
		}
	}

	// 부착물도 부모 메시와 같은 가시성 규칙을 따르게 한다
	SyncCosmeticVisibility();
}

void ADRCharacter::ShowFirstPersonPart(UStaticMesh* InPartMesh)
{
	if (!FirstPersonPartMesh || !InPartMesh) return;
	if (!IsLocallyControlled()) return;

	FirstPersonPartMesh->SetStaticMesh(InPartMesh);
	FirstPersonPartMesh->SetVisibility(true);
}

void ADRCharacter::HideFirstPersonPart()
{
	if (!FirstPersonPartMesh) return;

	FirstPersonPartMesh->SetVisibility(false);
	FirstPersonPartMesh->SetStaticMesh(nullptr);
}

void ADRCharacter::ShowThirdPersonPart(UStaticMesh* InPartMesh)
{
	if (!ThirdPersonPartMesh || !InPartMesh) return;

	ThirdPersonPartMesh->SetStaticMesh(InPartMesh);
	ThirdPersonPartMesh->SetVisibility(!IsLocallyControlled());
}

void ADRCharacter::HideThirdPersonPart()
{
	if (!ThirdPersonPartMesh) return;

	ThirdPersonPartMesh->SetVisibility(false);
	ThirdPersonPartMesh->SetStaticMesh(nullptr);
}

void ADRCharacter::RefreshCarriedPartVisuals()
{
	UStaticMesh* CarriedStaticMesh = nullptr;

	if (CarriedPart)
	{
		if (UStaticMeshComponent* PMesh = CarriedPart->GetPartMesh())
		{
			CarriedStaticMesh = PMesh->GetStaticMesh();
		}
	}

	if (CarriedStaticMesh)
	{
		ShowFirstPersonPart(CarriedStaticMesh);
		ShowThirdPersonPart(CarriedStaticMesh);
	}
	else
	{
		HideFirstPersonPart();
		HideThirdPersonPart();
	}
}

void ADRCharacter::SetWaitingRoomVisibility(bool bInWaitingRoom)
{
	if (bInWaitingRoom)
	{
		// 1P 메시 숨기기 (고정 카메라에서 불필요)
		if (FirstPersonMesh)
		{
			FirstPersonMesh->SetVisibility(false);
		}

		// 3P 메시 보이기 (자기 자신도 3인칭으로 보여야 함)
		GetMesh()->SetVisibility(true);
		GetMesh()->SetOwnerNoSee(false);

		if (Weapon)
		{
			Weapon->SetVisibility(true);
			Weapon->SetOwnerNoSee(false);
		}

		// 1인칭 부품 메시도 숨기기 (대기실에서는 불필요)
		if (FirstPersonPartMesh)
		{
			FirstPersonPartMesh->SetVisibility(false);
		}
		if (ThirdPersonPartMesh)
		{
			ThirdPersonPartMesh->SetVisibility(false);
		}

		// 부착물도 3인칭 규칙(주인도 보임)으로 맞춘다
		SyncCosmeticVisibility();

		// 대기실에서는 오버헤드 닉네임 숨김 (WBP_PlayerSlot UI에서 표시)
		SetOverheadWidgetVisibility(false);
	}
	else
	{
		// 일반 FPS 모드 복원
		UpdateMeshVisibility();
		GetMesh()->SetOwnerNoSee(true);
		if (Weapon)
		{
			Weapon->SetOwnerNoSee(true);
		}

		RefreshCarriedPartVisuals();

		// FreeRoam부터 오버헤드 닉네임 표시 복원
		SetOverheadWidgetVisibility(true);
	}
}

void ADRCharacter::SetOverheadWidgetVisibility(bool bVisible)
{
	// BeginPlay에서 1회 수집한 캐시 사용 (호출마다 컴포넌트 검색 방지)
	for (const TObjectPtr<UWidgetComponent>& WidgetComp : CachedOverheadWidgets)
	{
		if (WidgetComp)
		{
			WidgetComp->SetVisibility(bVisible);
		}
	}
}

void ADRCharacter::MulticastTeleportToSlot_Implementation(FVector Location, FRotator Rotation)
{
	// CMC와 무관하게 모든 네트워크 엔드포인트에서 직접 위치/회전 설정
	SetActorLocationAndRotation(Location, Rotation, false, nullptr, ETeleportType::ResetPhysics);

	// 잔여 velocity 초기화
	if (UCharacterMovementComponent* CMC = GetCharacterMovement())
	{
		CMC->StopMovementImmediately();
	}
}

// ========== 자판기 사운드 동기화 (Plan2.md §3.3) ==========

void ADRCharacter::MulticastPlayVendingCoinShot_Implementation(FVector_NetQuantize Location)
{
	UDRSoundDataAsset::PlayAtLocation(this, &UDRSoundDataAsset::VendingCoinShotSound, Location);
}

void ADRCharacter::MulticastPlayVendingCapsuleShot_Implementation(uint8 CapsuleTier, FVector_NetQuantize Location)
{
	const UDRSoundDataAsset* SoundData = UDRSoundDataAsset::Get();
	if (!SoundData) return;

	// 1) Pop 사운드: 모든 Tier 공통
	if (SoundData->VendingJackpotPopSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, SoundData->VendingJackpotPopSound, Location);
	}

	// 2) Tier별 보상 사운드 (Bronze=0은 Pop만 재생)
	USoundBase* TierSound = nullptr;
	switch (CapsuleTier)
	{
	case 1: TierSound = SoundData->VendingGainSilverSound; break;
	case 2: TierSound = SoundData->VendingGainGoldSound;   break;
	default: break;
	}
	if (TierSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, TierSound, Location);
	}
}

void ADRCharacter::MulticastPlayVendingSkillUse_Implementation(uint8 NewStacks)
{
	// 공속 버프 표정 트리거 (스킬 사용 시점에 직접 호출)
	if (FacialExpressionComponent)
	{
		FacialExpressionComponent->SetExpression(EFacialExpression::IncreasedAttackSpeed, 2.f);
	}

	USoundBase* SkillUseSound = UDRSoundDataAsset::Find(&UDRSoundDataAsset::VendingSkillUseSound);
	if (!SkillUseSound) return;

	// 1.0(1스택) → 1.6(7스택) 정도가 자연스러움.
	const float Pitch = 1.0f + 0.1f * FMath::Max(0, static_cast<int32>(NewStacks) - 1);

	UAudioComponent* Comp = UGameplayStatics::SpawnSoundAttached(
		SkillUseSound,
		GetRootComponent(),
		NAME_None,
		FVector::ZeroVector,
		EAttachLocation::SnapToTarget,
		true);
	if (Comp)
	{
		Comp->SetPitchMultiplier(Pitch);
	}
}

void ADRCharacter::BeginPlay()
{
	Super::BeginPlay();

	// 블루프린트에서 추가된 오버헤드 WidgetComponent 1회 수집 (SetOverheadWidgetVisibility에서 사용)
	{
		TArray<UWidgetComponent*> WidgetComponents;
		GetComponents<UWidgetComponent>(WidgetComponents);
		CachedOverheadWidgets.Reset(WidgetComponents.Num());
		for (UWidgetComponent* WidgetComp : WidgetComponents)
		{
			CachedOverheadWidgets.Add(WidgetComp);
		}
	}

	// 메쉬 가시성 업데이트
	UpdateMeshVisibility();

	// 표정 시스템 초기화 (3P 메시에 적용)
	if (FacialExpressionComponent)
	{
		FacialExpressionComponent->InitializeFaceMaterial(GetMesh());
	}

	// 대기실이면 오버헤드 닉네임 위젯 숨김
	if (UWorld* World = GetWorld())
	{
		ADRLobbyGameState* LGS = World->GetGameState<ADRLobbyGameState>();
		if (LGS && (LGS->GetLobbyState() == ELobbyState::WaitingRoom
				 || LGS->GetLobbyState() == ELobbyState::Transitioning))
		{
			SetOverheadWidgetVisibility(false);
		}
	}
}

void ADRCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 탑승 중 레벨 전환/파괴 시 마운트 링크 정리 (Plan3 §5.5)
	if (HasAuthority() && IsMounted() && IsValid(MountedOn))
	{
		MountedOn->DismountRider(false);
	}

	// 접속 종료로 폰이 파괴되면 들고 있던 부품을 그 자리에 내려놓는다 (사망은 Die 가 이미 내려놓았다).
	// 안 그러면 부품이 "들린 채 · 숨김" 상태로 남아 아무도 줍지 못한다 (스테이지2 방4 예외 B 가 이 부품을 문 앞으로 옮긴다)
	if (HasAuthority() && EndPlayReason == EEndPlayReason::Destroyed)
	{
		ForceDropCarriedPart();
	}

	if (WaterCannonVFX)
	{
		WaterCannonVFX->StopBeam();
	}

	Super::EndPlay(EndPlayReason);
}

void ADRCharacter::OnRep_WaterPumpActive()
{
	// 소유 클라이언트는 WaterPump 어빌리티가 1P 물줄기를 직접 켠다.
	// 여기는 다른 사람 화면의 3P (리슨 서버 호스트는 어빌리티가 수동 호출)
	if (IsLocallyControlled() || !WaterCannonVFX) return;

	if (bWaterPumpActive)
	{
		// 조준점은 서버가 복제하는 WaterPumpBeamEndPoint — 컴포넌트가 매 프레임 읽어 보간한다
		WaterCannonVFX->StartBeam(GetMesh(), WaterPumpMuzzleSocket, false, WaterPumpWeaponRange);
	}
	else
	{
		WaterCannonVFX->StopBeam();
	}
}

void ADRCharacter::OnRep_bIsCarryingPart()
{
	// 주운 시각 — 서버는 PickupPart 에서 잰다. 클라는 화면 안내의 떨어뜨리기 쿨다운(CanDropCarriedPartNow)용으로 여기서 잰다
	if (bIsCarryingPart && !HasAuthority())
	{
		LastPartPickupTime = GetWorld()->GetTimeSeconds();
	}

	// 클라이언트(소유 컨트롤러)에서 부품 보유 상태가 바뀐 직후 주변 상호작용 UI 재평가
	RefreshNearbyInteractions();

	// 클라 측 ASC 의 owned tag 컨테이너에 직접 State.Carrying 토글
	// (서버는 SetCarryingState 에서 이미 처리. 클라는 ReplicatedLoose 의
	//  RepNotify 경로가 RegisterGameplayTagEvent 를 100% 보장하지 않아 명시 토글 필요)
	if (UDRAbilitySystemComponent* DRASC = Cast<UDRAbilitySystemComponent>(GetAbilitySystemComponent()))
	{
		const FGameplayTag CarryingTag = FDRGameplayTags::Get().State_Carrying;
		const bool bHasTag = DRASC->HasMatchingGameplayTag(CarryingTag);
		if (bIsCarryingPart && !bHasTag)
		{
			DRASC->AddLooseGameplayTag(CarryingTag);
		}
		else if (!bIsCarryingPart && bHasTag)
		{
			DRASC->RemoveLooseGameplayTag(CarryingTag);
		}
	}
}

void ADRCharacter::OnRep_CarriedPart()
{
	RefreshCarriedPartVisuals();
}

void ADRCharacter::InitializeDefaultAttributes() const
{
	// UPlayerCharacterClassInfo 데이터 에셋 기반 초기화 (EPlayerCharacterClass 타입)
	UDRAbilitySystemLibrary::InitializePlayerDefaultAttributes(this, PlayerCharacterClass, Level, AbilitySystemComponent);
}

void ADRCharacter::RefreshUpgradeEffects()
{
	if (!AbilitySystemComponent) return;

	const ADRPlayerState* DRPS = GetPlayerState<ADRPlayerState>();
	if (!DRPS) return;

	const FDRUpgradeRuntime& Runtime = DRPS->GetUpgradeRuntime();

	// ===== 1) 컨테이너 체력 (모든 머신) =====
	// 플레이어 체력은 컨테이너 시스템이라 MaxHealth 를 직접 올리면 컨테이너 인덱스 계산과
	// 오염 해제 로직(NumContainers * ContainerHealth)이 깨진다. 칸 용량 자체를 올린다. (Plan2.md 2.2)
	// 칸 크기는 AttributeSet 이 최대 체력 / 칸 수 로 따라가므로(UI 와 같은 규칙), 여기서는 칩이 더할 최대 체력만 구한다.
	// 기준은 밸런스 설정의 칸 크기가 아니라 ★클래스 기본 최대 체력 / 칸 수★ 다 — 둘이 다르면(예: 기본 300 vs 4×100)
	// 칸 크기와 최대 체력이 어긋나 회복이 엉뚱한 칸 경계에서 멈춘다.
	UDRPlayerAttributeSet* ContainerAS = Cast<UDRPlayerAttributeSet>(AttributeSets);
	const float BaseMaxHealth = ContainerAS ? ContainerAS->GetBaseMaxHealthWithoutModifiers() : NumContainers * ContainerHealth;
	const float BaseContainerHealth = (NumContainers > 0 && BaseMaxHealth > 0.f)
		? BaseMaxHealth / static_cast<float>(NumContainers) : ContainerHealth;

	// ★Plan3(공용칩)★ EDRUpgradeStat::MaxHealth 는 "총 HP" 단위 스탯이다.
	// 불변식(MaxHealth = NumContainers × ContainerHealth)을 지키려면 총량을 칸 수로 나눠
	// "칸 용량 증가분"으로 환산해 넣어야 한다. 이렇게 해야 칸 수가 4에서 바뀌어도
	// 카탈로그에 적은 "+100" 이 계속 정확히 +100 이다. (Plan3(공용칩) §7.1 D-3)
	const float MaxHealthBonusTotal = Runtime.GetGlobalStat(EDRUpgradeStat::MaxHealth).Flat;
	const float PerContainerBonus = (NumContainers > 0)
		? MaxHealthBonusTotal / static_cast<float>(NumContainers) : 0.f;

	const float UpgradedContainerHealth = FMath::Max(
		1.f, Runtime.Apply(EDRUpgradeStat::ContainerHealth, BaseContainerHealth + PerContainerBonus));

	// 평소에는 아래 칩 GE 가 최대 체력을 바꿀 때 칸 크기가 따라 바뀐다. 오염 중에는 최대 체력이 100 으로 고정이라
	// 해제 때 되돌릴 칸 크기(= 업그레이드 반영값)를 여기서 직접 넣는다.
	if (ContainerAS)
	{
		ContainerAS->SetContainerInfo(NumContainers, UpgradedContainerHealth);
	}

	// ===== 1-2) 시너지 오라 (Plan3(공용칩) §17.7) =====
	// ★반드시 아래 조기 return 들보다 앞에 둔다.★
	// 시너지 칩은 모디파이어가 없어 Runtime.IsEmpty() 가 true 이고,
	// UpgradeStatEffectClass 미지정 분기도 return 한다 — 뒤에 두면 오라가 영영 안 켜진다.
	// (컴포넌트가 내부에서 서버 권한을 검사하므로 여기서 걸러내지 않는다)
	if (SynergyAuraComponent)
	{
		SynergyAuraComponent->RefreshFromUpgrade();
	}

	// ===== 1-3) ★Plan5(탑승칩)★ 파생 클래스 훅 =====
	// 탑승칩 ①·③은 모디파이어가 없어 Runtime.IsEmpty() 가 true 일 수 있다 — 시너지와 같은 이유로 조기 return 앞에 둔다 (D-81)
	OnUpgradeEffectsRefreshed();

	// ===== 2) 스탯 GE (서버 전용) =====
	if (!HasAuthority()) return;

	// ★Plan5(탑승칩)★ 오염 중이면 아래 ★모든 return 경로의 끝★ 에서 최대 체력을 100 으로 다시 맞춘다 (D-87).
	// 칩 GE 를 떼고 붙이는 사이 비율 유지 로직이 체력을 바꾸므로 오염 체력은 시작 값으로 되돌린다 (T-88)
	UDRPlayerAttributeSet* CorruptAS = Cast<UDRPlayerAttributeSet>(AttributeSets);
	const bool bCorruptedAtStart = CorruptAS && CorruptAS->IsCorrupted();
	const float CorruptHealthAtStart = bCorruptedAtStart ? CorruptAS->GetHealth() : 0.f;
	ON_SCOPE_EXIT
	{
		if (bCorruptedAtStart)
		{
			CorruptAS->ReapplyCorruptMaxHealth(CorruptHealthAtStart);
		}
	};

	// 최대치 변화에 맞춰 현재값 비율을 유지한다.
	// 스폰 시점엔 만피이므로 그대로 만피가 되고, 컨테이너 시스템에서는 "남은 컨테이너 수 유지"와 같다.
	// (칩 목록이 스폰보다 늦게 도착해 재적용되는 경우에도 공짜 회복이 생기지 않는다)
	// ★비율은 이전 GE 를 떼기 전에 잰다★ — 뗀 뒤에 재면 최대치만 줄고 현재값은 그대로라 비율이 1 을 넘는다.
	// ★모든 return 경로에서 적용한다★ — 마지막 칩을 빼면(Runtime 이 빔) GE 를 다시 얹지 않고 return 하는데,
	// 그때 맞추지 않으면 체력이 줄어든 최대치를 넘은 채로 남는다(예: 200/100).
	// 위 오염 복구보다 뒤에 선언해 먼저 실행된다(ON_SCOPE_EXIT 는 역순) — 오염 체력은 그쪽이 마지막에 덮어쓴다.
	UDRAttributeSet* DRAS = Cast<UDRAttributeSet>(AttributeSets);
	const bool bPreserveVitals = bPreserveVitalRatioOnUpgradeApply && DRAS != nullptr;
	const float HealthRatio = (bPreserveVitals && DRAS->GetMaxHealth() > 0.f)
		? DRAS->GetHealth() / DRAS->GetMaxHealth() : -1.f;
	const float WaterRatio = (bPreserveVitals && DRAS->GetMaxWater() > 0.f)
		? DRAS->GetWater() / DRAS->GetMaxWater() : -1.f;
	ON_SCOPE_EXIT
	{
		if (HealthRatio >= 0.f)
		{
			DRAS->SetHealth(FMath::Clamp(HealthRatio * DRAS->GetMaxHealth(), 0.f, DRAS->GetMaxHealth()));
		}
		if (WaterRatio >= 0.f)
		{
			DRAS->SetWater(FMath::Clamp(WaterRatio * DRAS->GetMaxWater(), 0.f, DRAS->GetMaxWater()));
		}
	};

	// 재적용 전에 이전 핸들 제거 (클래스 변경 / 로드아웃 갱신 대응)
	if (UpgradeStatEffectHandle.IsValid())
	{
		AbilitySystemComponent->RemoveActiveGameplayEffect(UpgradeStatEffectHandle);
		UpgradeStatEffectHandle.Invalidate();
	}

	// 칩이 하나도 없으면 GE 자체를 얹지 않는다 → 업그레이드 도입 전과 완전히 동일한 수치
	if (Runtime.IsEmpty()) return;

	if (!UpgradeStatEffectClass)
	{
		UE_LOG(LogDR, Warning,
			TEXT("[Upgrade] %s: UpgradeStatEffectClass 미지정 — 스탯 칩(체력/물/이속)이 반영되지 않습니다."),
			*GetName());
		return;
	}

	FGameplayEffectContextHandle ContextHandle = AbilitySystemComponent->MakeEffectContext();
	ContextHandle.AddSourceObject(this);

	const FGameplayEffectSpecHandle SpecHandle =
		AbilitySystemComponent->MakeOutgoingSpec(UpgradeStatEffectClass, 1.f, ContextHandle);
	if (!SpecHandle.IsValid()) return;

	const FDRGameplayTags& UpgradeTags = FDRGameplayTags::Get();

	// MaxHealth: 컨테이너 용량 증가분을 칸 수만큼 반영 (MaxHealth = NumContainers * ContainerHealth 불변식 유지)
	const float MaxHealthFlat = (UpgradedContainerHealth - BaseContainerHealth) * static_cast<float>(NumContainers);
	SpecHandle.Data->SetSetByCallerMagnitude(UpgradeTags.Data_Upgrade_MaxHealth_Flat, MaxHealthFlat);
	SpecHandle.Data->SetSetByCallerMagnitude(UpgradeTags.Data_Upgrade_MaxHealth_Mult, 1.f);

	// ★Plan5(씨앗칩)★ FDRResolvedStat::Mult 는 ★이미 배율★ 이다(기본 1.0).
	// 예전 Percent(기본 0.0) 시절의 `1.f + ...` 관용구를 그대로 두면 칩이 없어도 2배가 된다.
	const FDRResolvedStat WaterStat = Runtime.GetGlobalStat(EDRUpgradeStat::MaxWater);
	SpecHandle.Data->SetSetByCallerMagnitude(UpgradeTags.Data_Upgrade_MaxWater_Flat, WaterStat.Flat);
	SpecHandle.Data->SetSetByCallerMagnitude(UpgradeTags.Data_Upgrade_MaxWater_Mult, WaterStat.Mult);

	const FDRResolvedStat SpeedStat = Runtime.GetGlobalStat(EDRUpgradeStat::MoveSpeed);
	SpecHandle.Data->SetSetByCallerMagnitude(UpgradeTags.Data_Upgrade_MoveSpeed_Flat, SpeedStat.Flat);
	SpecHandle.Data->SetSetByCallerMagnitude(UpgradeTags.Data_Upgrade_MoveSpeed_Mult, SpeedStat.Mult);

	UpgradeStatEffectHandle = AbilitySystemComponent->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
}

void ADRCharacter::InitializeMoveSpeedBinding()
{
	if (!AbilitySystemComponent || !AttributeSets) return;

	if (UDRAttributeSet* DRAS = Cast<UDRAttributeSet>(AttributeSets))
	{
		// 기존 바인딩 제거 후 재등록 (중복 방지 — 클래스 변경 시 같은 ASC에 다시 바인딩되므로)
		FOnGameplayAttributeValueChange& MoveSpeedDelegate =
			AbilitySystemComponent->GetGameplayAttributeValueChangeDelegate(DRAS->GetMoveSpeedAttribute());
		MoveSpeedDelegate.RemoveAll(this);
		MoveSpeedDelegate.AddUObject(this, &ADRCharacter::OnMoveSpeedChanged);

		// 초기 이동 속도 설정
		GetCharacterMovement()->MaxWalkSpeed = DRAS->GetMoveSpeed();
	}
}

void ADRCharacter::InitializeHealSoundBinding()
{
	// 데디케이티드 서버에는 들을 사람이 없다
	if (!AbilitySystemComponent || GetNetMode() == NM_DedicatedServer) return;

	FOnGameplayAttributeValueChange& HealthDelegate =
		AbilitySystemComponent->GetGameplayAttributeValueChangeDelegate(UDRAttributeSet::GetHealthAttribute());
	HealthDelegate.RemoveAll(this);
	HealthDelegate.AddUObject(this, &ADRCharacter::OnHealthChangedForHealSound);

	FOnGameplayAttributeValueChange& MaxHealthDelegate =
		AbilitySystemComponent->GetGameplayAttributeValueChangeDelegate(UDRAttributeSet::GetMaxHealthAttribute());
	MaxHealthDelegate.RemoveAll(this);
	MaxHealthDelegate.AddUObject(this, &ADRCharacter::OnMaxHealthChangedForHealSound);

	// 빙의 · 클래스 교체 직후 들어오는 초기화 값(만피 채우기 · 칩 적용)을 회복으로 세지 않게 잠깐 쉰다
	if (const UWorld* World = GetWorld())
	{
		HealSoundArmedTime = World->GetTimeSeconds() + 1.0;
	}
}

void ADRCharacter::OnMaxHealthChangedForHealSound(const FOnAttributeChangeData& Data)
{
	if (!FMath::IsNearlyEqual(Data.NewValue, Data.OldValue))
	{
		MaxHealthChangedFrame = GFrameCounter;
	}
}

void ADRCharacter::OnHealthChangedForHealSound(const FOnAttributeChangeData& Data)
{
	// 0 에서 오른 것은 시작 · 부활 초기화다 (복제된 첫 값 포함)
	if (Data.OldValue <= 0.f || Data.NewValue <= Data.OldValue + KINDA_SMALL_NUMBER) return;

	PendingHealAmount += Data.NewValue - Data.OldValue;
	PendingHealFrame = GFrameCounter;

	if (!bHealSoundEvaluationQueued)
	{
		bHealSoundEvaluationQueued = true;
		GetWorldTimerManager().SetTimerForNextTick(this, &ADRCharacter::EvaluatePendingHealSound);
	}
}

void ADRCharacter::EvaluatePendingHealSound()
{
	bHealSoundEvaluationQueued = false;
	const float Amount = PendingHealAmount;
	PendingHealAmount = 0.f;

	// 최대 체력과 같은 프레임에 오른 체력은 최대 체력 조정(칩 · 오염 · 만피 채우기)이다
	if (Amount <= 0.f || MaxHealthChangedFrame == PendingHealFrame || bDead) return;

	const UWorld* World = GetWorld();
	if (!World || World->GetTimeSeconds() < HealSoundArmedTime) return;

	const double Now = World->GetTimeSeconds();
	const bool bAfterQuiet = LastHealTime < 0.0 || Now - LastHealTime >= HealSoundQuietTime;
	LastHealTime = Now;

	const UDRAttributeSet* DRAS = Cast<UDRAttributeSet>(AttributeSets);
	const float MaxHealth = DRAS ? DRAS->GetMaxHealth() : 0.f;
	const bool bBigHeal = MaxHealth > 0.f && Amount >= MaxHealth * HealSoundBigHealFraction;
	if (!bBigHeal && !bAfterQuiet) return;

	if (LastHealSoundTime >= 0.0 && Now - LastHealSoundTime < HealSoundMinInterval) return;
	LastHealSoundTime = Now;

	if (USoundBase* Sound = UDRSoundDataAsset::Find(&UDRSoundDataAsset::PlayerHealSound))
	{
		UGameplayStatics::SpawnSoundAttached(Sound, GetRootComponent());
	}
}

void ADRCharacter::InitAbilityActorInfo()
{
	// PlayerState 유효성 검사
	ADRPlayerState* DRPlayerState = GetPlayerState<ADRPlayerState>();
	if (!DRPlayerState) return;

	// AbilitySystemComponent null üũ
	UAbilitySystemComponent* ASC = DRPlayerState->GetAbilitySystemComponent();
	if (!ASC) return;

	// GAS 컴포넌트들을 PlayerState에서 가져와 초기화
	ASC->InitAbilityActorInfo(DRPlayerState, this);
	if (UDRAbilitySystemComponent* DRASC = Cast<UDRAbilitySystemComponent>(ASC))
	{
		DRASC->AbilityActorInfoSet();   // 재빙의마다 불려도 1회만 묶는다
	}

	AbilitySystemComponent = ASC;
	AttributeSets = DRPlayerState->GetAttributeSet();

	// PlayerState의 선택된 클래스를 PlayerCharacterClass에 반영
	PlayerCharacterClass = DRPlayerState->GetSelectedPlayerClass();

	// GameBalanceConfig에서 밸런스 값 적용 (서버에서만)
	if (HasAuthority())
	{
		if (const UGameBalanceConfig* BalanceConfig = UDRAbilitySystemLibrary::GetGameBalanceConfig(this))
		{
			NumContainers = BalanceConfig->PlayerContainer.NumContainers;
			ContainerHealth = BalanceConfig->PlayerContainer.ContainerHealth;
			PartDropCooldown = BalanceConfig->PlayerCombat.PartDropCooldown;
		}
	}

	// 플레이어 AttributeSet에 컨테이너 정보 설정
	if (UDRPlayerAttributeSet* PlayerAS = Cast<UDRPlayerAttributeSet>(AttributeSets))
	{
		PlayerAS->SetContainerInfo(NumContainers, ContainerHealth);
	}

	// ASC 등록 완료 이벤트 브로드캐스트
	OnAscRegistered.Broadcast(AbilitySystemComponent);

	// GAS 태그 바인딩
	AbilitySystemComponent->RegisterGameplayTagEvent(
		FDRGameplayTags::Get().Debuff_Stun,
		EGameplayTagEventType::NewOrRemoved
	).AddUObject(this, &ADRCharacter::StunTagChanged);

	// Plan8(FP) TP 가 실제로 경직할 때만 FP 도 — GA_HitReact 가 차단되면 태그가 안 붙는다 (D-40).
	// 바인딩은 로컬 제어와 무관하게 — 클라 OnRep_PlayerState 시점엔 컨트롤러가 아직 없을 수 있다 (T-38)
	if (FirstPersonHitReactMontage)
	{
		AbilitySystemComponent->RegisterGameplayTagEvent(
			FDRGameplayTags::Get().Effects_HitReact,
			EGameplayTagEventType::NewOrRemoved
		).AddUObject(this, &ADRCharacter::FirstPersonHitReactTagChanged);
	}

	// 공속 버프 몸 이펙트 — 자기 버프 · 공유 버프(칩 ②) 어느 쪽이든.
	// 클라에서 OnRep_PlayerState 가 여러 번 와도 핸들러가 현재 태그만 보고 맞추므로 중복 바인딩이 무해하다
	AbilitySystemComponent->RegisterGameplayTagEvent(
		FDRGameplayTags::Get().Buff_VendingMachine_AttackSpeed,
		EGameplayTagEventType::NewOrRemoved
	).AddUObject(this, &ADRCharacter::AttackSpeedBuffTagChanged);
	AbilitySystemComponent->RegisterGameplayTagEvent(
		FDRGameplayTags::Get().Buff_AttackSpeed_Shared,
		EGameplayTagEventType::NewOrRemoved
	).AddUObject(this, &ADRCharacter::AttackSpeedBuffTagChanged);
	RefreshTagDrivenVFX();   // 바인딩 전에 이미 버프가 있던 경우(늦게 들어온 클라 · 리스폰)

	// 표정 시스템은 명시적 멀티캐스트(MulticastPlayHitReactFacial /
	// MulticastPlayVendingSkillUse)에서 트리거하므로 태그 바인딩 불필요.

	// 플레이어 컨트롤러에 HUD 초기화 요청
	if (ADRPlayerController* DRPlayerController = Cast<ADRPlayerController>(GetController()))
	{
		// 대기실 · 시작 연출(로비 Power On · 스테이지 시작) 중이면 HUD 오버레이 초기화 스킵 (연출이 끝날 때 InitOverlayForFreeRoam 이 한다).
		// 원격 클라는 폰의 PlayerState 가 연출 도중에 도착해 여기로 오므로, 연출을 안 보면 HUD 가 연출 위에 떴다.
		// 스테이지 HUD(WBP_StageOverlay)는 뜨자마자 로딩 화면을 닫으므로, 모두 로딩을 마치기 전에 닫히지 않게 하는 것도 이것이다
		if (!DRPlayerController->bIsInWaitingRoom && !DRPlayerController->IsPlayingStartIntro())
		{
			if (ADRHUD* DRHUD = Cast<ADRHUD>(DRPlayerController->GetHUD()))
			{
				DRHUD->InitOverlay(DRPlayerController, DRPlayerState, AbilitySystemComponent, AttributeSets);
			}
		}
	}

	// 기본 속성 초기화 (서버에서만 - 클라이언트는 복제로 받음)
	if (HasAuthority())
	{
		InitializeDefaultAttributes();
	}

	// 업그레이드 칩 반영. 반드시 기본 속성 초기화 이후여야 한다 (Plan2.md 7.2)
	// 컨테이너 체력은 클라이언트에서도 필요하므로 권한 분기 안에 넣지 않는다.
	RefreshUpgradeEffects();
}

void ADRCharacter::MulticastPlayHitReactFacial_Implementation()
{
	if (FacialExpressionComponent)
	{
		FacialExpressionComponent->OnHitReact();
	}
}

void ADRCharacter::FirstPersonHitReactTagChanged(const FGameplayTag CallbackTag, int32 NewCount)
{
	// 로컬 제어 · FP 메시 가시성은 헬퍼가 본다 — 서버의 리모트 폰에서는 아무 일도 없다 (Plan8 D-33)
	if (NewCount > 0)
	{
		UDRAbilitySystemLibrary::PlayFirstPersonMontage(this, FirstPersonHitReactMontage);
	}
}

// ========== 공속 버프 몸 이펙트 ==========

void ADRCharacter::AttackSpeedBuffTagChanged(const FGameplayTag CallbackTag, int32 NewCount)
{
	// 서버: 스택은 태그 이벤트 없이도 바뀐다(중첩 · 칩 ③ 1스택씩 감소) — 버프가 있는 동안 0.1초마다 읽어 복제한다
	if (HasAuthority())
	{
		UpdateAttackSpeedBuffStacks();
		if (AttackSpeedBuffStacks > 0 && !GetWorldTimerManager().IsTimerActive(AttackSpeedStackPollTimer))
		{
			GetWorldTimerManager().SetTimer(AttackSpeedStackPollTimer, this, &ADRCharacter::UpdateAttackSpeedBuffStacks, 0.1f, true);
		}
	}

	// 두 태그 중 하나만 빠져도 다른 쪽이 남아 있을 수 있어 NewCount 대신 현재 태그를 다시 본다
	RefreshTagDrivenVFX();
}

namespace DRAttackSpeedPortVFX
{
	// NS_DRFX_AttackSpeedPort 의 User 파라미터 — 에셋과 같이 바꾼다
	const FName GlowSize(TEXT("PortGlowSize"));
	const FName GlowColor(TEXT("PortGlowColor"));
	const FName MoteRate(TEXT("PortMoteRate"));

	// 단계(1스택 0 → 최대 스택 1)에 따른 글로우 — 1스택에서도 은은히 보이고 최대 스택에서 또렷하게
	constexpr float GlowSizeMin = 12.f;
	constexpr float GlowSizeMax = 34.f;
	constexpr float GlowBrightnessMin = 0.2f;
	constexpr float GlowBrightnessMax = 1.6f;
	constexpr float MoteRateMin = 2.f;
	constexpr float MoteRateMax = 16.f;
	// 점광원은 1스택에서 최대 밝기의 이 비율부터
	constexpr float LightMinFraction = 0.1f;

	// 밝기는 단계마다 같은 배율로 — 직선 보간은 톤매핑에 눌려 1스택에서 크게 뛰고 그 뒤 차이가 안 보였다
	float GeometricLerp(float Min, float Max, float Alpha)
	{
		return Min * FMath::Pow(Max / Min, Alpha);
	}
}

void ADRCharacter::OnRep_AttackSpeedBuffStacks()
{
	ApplyAttackSpeedBuffLevel();
}

void ADRCharacter::UpdateAttackSpeedBuffStacks()
{
	if (!HasAuthority()) return;

	int32 Stacks = 0;
	int32 MaxStacks = 0;
	if (!bDead)
	{
		UDRAbilitySystemLibrary::GetAttackSpeedBuffStacks(AbilitySystemComponent, Stacks, MaxStacks);
	}
	const uint8 NewStacks = static_cast<uint8>(FMath::Clamp(Stacks, 0, 255));
	const uint8 NewMaxStacks = static_cast<uint8>(FMath::Clamp(MaxStacks, 0, 255));
	if (NewStacks != AttackSpeedBuffStacks || NewMaxStacks != AttackSpeedBuffMaxStacks)
	{
		AttackSpeedBuffStacks = NewStacks;
		AttackSpeedBuffMaxStacks = NewMaxStacks;
		ApplyAttackSpeedBuffLevel();   // 리슨 서버 호스트 화면 (OnRep 은 클라에서만)
	}
	if (NewStacks == 0)
	{
		GetWorldTimerManager().ClearTimer(AttackSpeedStackPollTimer);
	}
}

void ADRCharacter::ApplyAttackSpeedBuffLevel()
{
	if (GetNetMode() == NM_DedicatedServer) return;

	const int32 Stacks = bDead ? 0 : AttackSpeedBuffStacks;
	const int32 MaxStacks = FMath::Max<int32>(AttackSpeedBuffMaxStacks, Stacks);
	const bool bBuffed = Stacks > 0;
	// 단계: 1스택 0 → 최대 스택 1 (한도가 1이면 바로 1)
	const float Step = !bBuffed ? 0.f : (MaxStacks > 1 ? static_cast<float>(Stacks - 1) / (MaxStacks - 1) : 1.f);

	// 이펙트 재생 속도 — 1스택 1배에서 스택마다 빨라져 최대 스택에서 AttackSpeedBuffMaxPlayRate
	const float PlayRate = bBuffed ? FMath::Lerp(1.f, AttackSpeedBuffMaxPlayRate, Step) : 1.f;
	if (AttackSpeedBuffVFXComponent)
	{
		AttackSpeedBuffVFXComponent->SetCustomTimeDilation(PlayRate);
	}

	const bool bFirstPersonView = IsLocallyControlled() && FirstPersonMesh && !AttackSpeedPortFirstPersonSocket.IsNone();

	// ① 포구 글로우 — 3인칭은 다른 사람 화면에만(OwnerNoSee), 1인칭은 본인 화면에만(OnlyOwnerSee)
	auto UpdateGlow = [&](TObjectPtr<UNiagaraComponent>& Glow, USkeletalMeshComponent* Parent, FName Socket, const FVector& Offset,
		float SizeScale, bool bFirstPerson)
	{
		if (bBuffed && !Glow && AttackSpeedPortVFX && Parent && !Socket.IsNone())
		{
			Glow = UNiagaraFunctionLibrary::SpawnSystemAttached(AttackSpeedPortVFX, Parent, Socket, Offset, FRotator::ZeroRotator,
				EAttachLocation::KeepRelativeOffset, /*bAutoDestroy*/ false, /*bAutoActivate*/ false);
			if (Glow)
			{
				Glow->SetOwnerNoSee(!bFirstPerson);
				Glow->SetOnlyOwnerSee(bFirstPerson);
			}
		}
		if (!Glow) return;
		if (!bBuffed)
		{
			if (Glow->IsActive())
			{
				Glow->Deactivate();   // 남은 빛 알갱이는 자연스럽게 사라진다
			}
			return;
		}
		const float Brightness = DRAttackSpeedPortVFX::GeometricLerp(DRAttackSpeedPortVFX::GlowBrightnessMin, DRAttackSpeedPortVFX::GlowBrightnessMax, Step);
		Glow->SetVariableFloat(DRAttackSpeedPortVFX::GlowSize,
			FMath::Lerp(DRAttackSpeedPortVFX::GlowSizeMin, DRAttackSpeedPortVFX::GlowSizeMax, Step) * SizeScale);
		Glow->SetVariableLinearColor(DRAttackSpeedPortVFX::GlowColor, FLinearColor(Brightness, Brightness, Brightness, 1.f));
		Glow->SetVariableFloat(DRAttackSpeedPortVFX::MoteRate,
			FMath::Lerp(DRAttackSpeedPortVFX::MoteRateMin, DRAttackSpeedPortVFX::MoteRateMax, Step));
		Glow->SetCustomTimeDilation(PlayRate);
		if (!Glow->IsActive())
		{
			Glow->Activate(true);
		}
	};
	UpdateGlow(AttackSpeedPortVFXComponent, GetMesh(), AttackSpeedPortSocket, FVector::ZeroVector, 1.f, false);
	if (bFirstPersonView)
	{
		UpdateGlow(AttackSpeedPortVFXComponentFP, FirstPersonMesh, AttackSpeedPortFirstPersonSocket, AttackSpeedPortFirstPersonOffset,
			AttackSpeedPortFirstPersonScale, true);
	}

	// ② 발사구 점광원 — 빛에는 화면 구분이 없어 머신마다 자기 화면에 맞는 자리에 하나만 둔다:
	//    본인 = 1인칭 포신 링 아래(링만 비춤), 다른 사람 = 3인칭 발사구(둘레 몸통 · 발밑)
	const float LightMax = bFirstPersonView ? AttackSpeedPortFirstPersonLightMaxIntensity : AttackSpeedPortLightMaxIntensity;
	USkeletalMeshComponent* LightParent = bFirstPersonView ? FirstPersonMesh.Get() : GetMesh();
	const FName LightSocket = bFirstPersonView ? AttackSpeedPortFirstPersonSocket : AttackSpeedPortSocket;
	if (LightMax > 0.f && LightParent && !LightSocket.IsNone())
	{
		if (bBuffed && !AttackSpeedPortLight)
		{
			AttackSpeedPortLight = NewObject<UPointLightComponent>(this, TEXT("AttackSpeedPortLight"));
			AttackSpeedPortLight->SetIntensityUnits(ELightUnits::Candelas);
			AttackSpeedPortLight->SetLightColor(AttackSpeedPortLightColor);
			AttackSpeedPortLight->SetCastShadows(false);
			AttackSpeedPortLight->SetIndirectLightingIntensity(0.f);
			AttackSpeedPortLight->SetVolumetricScatteringIntensity(0.f);
			// 세기 ÷ 노출 — 이펙트 머티리얼의 EyeAdaptationInverse 와 같다. 고정 세기는 노출이 높은 Stage1 에서 몇 배로 보여 몸을 태웠다
			AttackSpeedPortLight->SetInverseExposureBlend(1.f);
			AttackSpeedPortLight->RegisterComponent();
		}
		if (AttackSpeedPortLight)
		{
			if (AttackSpeedPortLight->GetAttachParent() != LightParent || AttackSpeedPortLight->GetAttachSocketName() != LightSocket)
			{
				AttackSpeedPortLight->AttachToComponent(LightParent, FAttachmentTransformRules::SnapToTargetNotIncludingScale, LightSocket);
				AttackSpeedPortLight->SetRelativeLocation(bFirstPersonView ? AttackSpeedPortFirstPersonOffset : FVector::ZeroVector);
			}
			AttackSpeedPortLight->SetAttenuationRadius(bFirstPersonView ? AttackSpeedPortFirstPersonLightRadius : AttackSpeedPortLightRadius);
			AttackSpeedPortLight->SetIntensity(bBuffed ? LightMax * DRAttackSpeedPortVFX::GeometricLerp(DRAttackSpeedPortVFX::LightMinFraction, 1.f, Step) : 0.f);
			AttackSpeedPortLight->SetVisibility(bBuffed);
		}
	}
	else if (AttackSpeedPortLight)
	{
		AttackSpeedPortLight->SetVisibility(false);
	}
}

void ADRCharacter::RefreshTagDrivenVFX()
{
	if (GetNetMode() == NM_DedicatedServer) return;

	const FDRGameplayTags& DRTags = FDRGameplayTags::Get();
	const bool bBuffed = !bDead && AbilitySystemComponent &&
		(AbilitySystemComponent->HasMatchingGameplayTag(DRTags.Buff_VendingMachine_AttackSpeed) ||
		 AbilitySystemComponent->HasMatchingGameplayTag(DRTags.Buff_AttackSpeed_Shared));

	if (bBuffed)
	{
		if (!AttackSpeedBuffVFXComponent && AttackSpeedBuffVFX && GetMesh())
		{
			AttackSpeedBuffVFXComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(
				AttackSpeedBuffVFX, GetMesh(), AttackSpeedBuffVFXSocket,
				FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::SnapToTarget,
				/*bAutoDestroy*/ false, /*bAutoActivate*/ false);
			if (AttackSpeedBuffVFXComponent)
			{
				AttackSpeedBuffVFXComponent->SetOwnerNoSee(true);   // 1인칭 본인 화면을 가리지 않게 (3인칭 메시와 같다)
			}
		}
		if (AttackSpeedBuffVFXComponent && !AttackSpeedBuffVFXComponent->IsActive())
		{
			AttackSpeedBuffVFXComponent->Activate(true);
		}
	}
	else if (AttackSpeedBuffVFXComponent && AttackSpeedBuffVFXComponent->IsActive())
	{
		AttackSpeedBuffVFXComponent->Deactivate();   // 남은 입자는 자연스럽게 사라진다
	}

	// 재생 속도 · 발사구 조명 (사망 · 부활 · 새로 만든 몸 이펙트에도)
	ApplyAttackSpeedBuffLevel();
}

// ========== 사망 애니메이션 (이벤트 기반) ==========

void ADRCharacter::MulticastHandleDeath_Implementation(const FVector& DeathImpulse)
{
	// 탑승 중 사망: 죽기 전에 마운트 링크 해제 (서버 경로에서만, Plan3 §5.5)
	if (HasAuthority() && IsMounted() && IsValid(MountedOn))
	{
		MountedOn->DismountRider(false);
	}

	// 서버에서만 사망 몽타주 인덱스 결정.
	// Super 호출 전이어야 OnRep_Dead 수동 호출 시점에 인덱스가 채워져 있음.
	if (HasAuthority() && DeathMontages.Num() > 0)
	{
		DeathMontageIndex = FMath::RandRange(0, DeathMontages.Num() - 1);
	}

	// 옷(부착물)은 녹지 않으므로 숨긴다 — Super 의 시점 전환이 Sync 를 다시 돌려도 꺼진 채로 남는다 (Plan(옷장) T-3)
	bCosmeticHiddenForDeath = true;
	SyncCosmeticVisibility();

	// 베이스 본체 실행:
	//  - bDead = true
	//  - 충돌/이동/물리/Dissolve/표정/디버프 정리
	//  - OnRep_Dead() 수동 호출 → ADRCharacter::OnRep_Dead override가 PlayDeathMontage_Internal 호출
	//  - Mesh VisibilityBasedAnimTickOption = AlwaysTickPoseAndRefreshBones
	Super::MulticastHandleDeath_Implementation(DeathImpulse);

	// BP에서 추가 사망 연출이 필요한 경우의 훅
	K2_OnCharacterDied();
}

void ADRCharacter::SetSeatedOn(ADRS2TrainCar* Car)
{
	if (!HasAuthority()) return;

	SeatedOn = Car;

	// 리슨 서버에서도 attach/이동모드가 적용되도록 수동 호출 (마운트 관례 미러)
	OnRep_SeatedOn();
}

void ADRCharacter::OnRep_SeatedOn()
{
	// 클라이언트 보정: attach 는 AttachmentReplication 으로 복제되지만
	// CMC 를 가진 Character 는 클라 CMC 가 위치를 덮어쓸 수 있어 직접 맞춘다 (마운트와 동일 접근)
	if (SeatedOn)
	{
		GetCharacterMovement()->SetMovementMode(MOVE_None);
		GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);

		if (USceneComponent* AttachPoint = SeatedOn->GetRiderAttachPoint())
		{
			if (GetAttachParentActor() != SeatedOn)
			{
				AttachToComponent(AttachPoint, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
			}
		}
	}
	else
	{
		if (GetAttachParentActor())
		{
			DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
		}

		GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);

		if (GetCharacterMovement()->MovementMode == MOVE_None)
		{
			GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		}
	}
}

void ADRCharacter::PrepareRevive()
{
	if (UDRPlayerAttributeSet* PlayerAS = Cast<UDRPlayerAttributeSet>(AttributeSets))
	{
		PlayerAS->ExitCorruptedState();
	}
}

void ADRCharacter::MulticastHandleRevive_Implementation()
{
	// 베이스: 콜리전/이동/메시/몽타주 복원 + BP 훅
	Super::MulticastHandleRevive_Implementation();

	// 다음 사망 때 사망 몽타주가 다시 재생되도록 (1회 재생 가드 해제)
	bDeathMontagePlayed = false;

	// 사망 시 1인칭 메시를 숨기고 3인칭 메시를 소유자에게도 보이게 바꿨으므로 원복한다
	// (MulticastHandleDeath 의 IsLocallyControlled 분기 역연산)
	if (IsLocallyControlled())
	{
		if (FirstPersonMesh)
		{
			FirstPersonMesh->SetVisibility(true);
		}

		if (USkeletalMeshComponent* MeshComp = GetMesh())
		{
			MeshComp->SetOwnerNoSee(true);
		}

		if (Weapon)
		{
			Weapon->SetOwnerNoSee(true);
		}
	}

	// 표정 리셋 (사망 표정 해제 + 깜빡임 재개)
	if (FacialExpressionComponent)
	{
		FacialExpressionComponent->OnRevive();
	}

	// ★코스메틱 재적용 — 반드시 필요하다★
	// ADRCharacterBase::Dissolve() 가 사망 시 본체/무기의 머티리얼 슬롯 0 을 Dissolve 머티리얼로
	// 덮어쓰는데, 부활 복원은 BP(K2_OnCharacterRevived)가 "Dissolve 파라미터"만 되돌린다.
	// 여기서 다시 입히지 않으면 부활할 때마다 옷이 기본 외형으로 돌아간다. (Plan(옷장) T-3)
	// 사망 때 숨긴 부착물도 이 재생성으로 다시 보인다 — 플래그를 먼저 풀어야 한다.
	bCosmeticHiddenForDeath = false;
	RefreshSkinVisuals();
}

void ADRCharacter::OnRep_Dead()
{
	Super::OnRep_Dead();

	if (bDead)
	{
		PlayDeathMontage_Internal();
	}

	// 늦게 들어온 클라이언트는 사망/부활 멀티캐스트를 못 받는다 — 복제된 bDead 로도 옷 숨김을 맞춘다 (Plan(옷장) T-3).
	// ★양방향★ — 부활 멀티캐스트보다 늦게 도착한 옛 값(true)이 숨겨도 다음 복제(false)가 다시 켠다.
	if (bCosmeticHiddenForDeath != bDead)
	{
		bCosmeticHiddenForDeath = bDead;
		SyncCosmeticVisibility();
	}
}

void ADRCharacter::PlayDeathMontage_Internal()
{
	// 중복 재생 방지: 멀티캐스트와 RepNotify가 둘 다 호출돼도 1회만 재생.
	if (bDeathMontagePlayed) return;

	if (DeathMontages.Num() == 0) return;

	USkeletalMeshComponent* MeshComp = GetMesh();
	if (!MeshComp) return;

	UAnimInstance* AnimInst = MeshComp->GetAnimInstance();
	if (!AnimInst) return;

	// 서버 인덱스 결정이 아직 안 됐을 경우 0번으로 폴백.
	int32 Idx = DeathMontageIndex;
	if (!DeathMontages.IsValidIndex(Idx))
	{
		Idx = 0;
	}

	UAnimMontage* Montage = DeathMontages[Idx];
	if (!Montage) return;

	// HitReact 같은 다른 몽타주가 진행 중이면 즉시 중단
	AnimInst->StopAllMontages(0.1f);

	const float PlayedLength = AnimInst->Montage_Play(Montage, DeathMontagePlayRate);
	if (PlayedLength > 0.f)
	{
		bDeathMontagePlayed = true;
	}
}

// ========================= 코스메틱 외형 (Plan(옷장) D-6 · D-7) =========================

namespace
{
	// 소프트 참조 하나를 로드 목록에 담는다 (중복 제거)
	void DRGatherPath(const FSoftObjectPath& Path, TArray<FSoftObjectPath>& OutPaths)
	{
		if (Path.IsValid())
		{
			OutPaths.AddUnique(Path);
		}
	}

	void DRGatherMaterialOverrides(const TArray<FDRSkinMaterialOverride>& Overrides,
		TArray<FSoftObjectPath>& OutPaths)
	{
		for (const FDRSkinMaterialOverride& Override : Overrides)
		{
			DRGatherPath(Override.Material.ToSoftObjectPath(), OutPaths);
		}
	}

	void DRGatherAttachSpec(const FDRSkinAttachSpec& Spec, TArray<FSoftObjectPath>& OutPaths)
	{
		DRGatherPath(Spec.SkeletalMesh.ToSoftObjectPath(), OutPaths);
		DRGatherPath(Spec.StaticMesh.ToSoftObjectPath(), OutPaths);
		DRGatherMaterialOverrides(Spec.MaterialOverrides, OutPaths);
	}

	void DRGatherSkinAssets(const FDRSkinDefinition& Def, TArray<FSoftObjectPath>& OutPaths)
	{
		DRGatherAttachSpec(Def.ThirdPerson, OutPaths);
		DRGatherAttachSpec(Def.FirstPerson, OutPaths);
		DRGatherMaterialOverrides(Def.BodyMaterialsTP, OutPaths);
		DRGatherMaterialOverrides(Def.BodyMaterialsFP, OutPaths);
		DRGatherMaterialOverrides(Def.WeaponMaterials, OutPaths);
	}
}

void ADRCharacter::ApplyCosmeticSkins(const TArray<FName>& SkinIds)
{
	const int32 CategoryCount = DRGetCosmeticCategoryCount();

	// 길이를 항상 카테고리 수로 정규화한다 — 이후 로직이 인덱스로 접근하기 때문이다
	AppliedSkinIds.SetNum(CategoryCount);
	for (int32 Index = 0; Index < CategoryCount; ++Index)
	{
		AppliedSkinIds[Index] = SkinIds.IsValidIndex(Index) ? SkinIds[Index] : NAME_None;
	}

	RefreshSkinVisuals();
}

void ADRCharacter::RefreshSkinVisuals()
{
	// 이전 요청을 무효화한다. 세대 번호를 올려 두면 늦게 도착한 콜백이 스스로 물러난다.
	++CosmeticApplyGeneration;
	if (CosmeticLoadHandle.IsValid())
	{
		CosmeticLoadHandle->CancelHandle();
		CosmeticLoadHandle.Reset();
	}

	const UDRGameInstance* GI = GetGameInstance<UDRGameInstance>();
	const UDRCosmeticCatalog* Catalog = GI ? GI->GetCosmeticCatalog() : nullptr;

	TArray<FSoftObjectPath> ToLoad;
	if (Catalog)
	{
		for (const FName& SkinId : AppliedSkinIds)
		{
			if (const FDRSkinDefinition* Def = Catalog->FindSkin(SkinId))
			{
				DRGatherSkinAssets(*Def, ToLoad);
			}
		}
	}

	// 붙일 에셋이 없다 = 기본 외형. 로드를 기다릴 것도 없이 바로 정리한다.
	if (ToLoad.Num() == 0)
	{
		BuildCosmeticVisuals();
		return;
	}

	const uint32 Generation = CosmeticApplyGeneration;
	TWeakObjectPtr<ADRCharacter> WeakThis(this);

	CosmeticLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		MoveTemp(ToLoad),
		FStreamableDelegate::CreateLambda([WeakThis, Generation]()
		{
			ADRCharacter* Self = WeakThis.Get();
			if (!Self) return;

			// 로드 도중 다른 옷을 고르거나 캐릭터가 재스폰됐으면 이 결과는 버린다.
			// (이 검사가 없으면 빠르게 여러 벌을 눌렀을 때 마지막이 아닌 옷이 입혀질 수 있다)
			if (Self->CosmeticApplyGeneration != Generation) return;

			Self->BuildCosmeticVisuals();
		}));
}

void ADRCharacter::BuildCosmeticVisuals()
{
	// ★아래 머티리얼 초기화가 얼굴 슬롯의 표정 MID 까지 걷어 낸다★ — 끝나면 어느 경로로 나가든 다시 꽂는다
	ON_SCOPE_EXIT
	{
		if (FacialExpressionComponent)
		{
			FacialExpressionComponent->RefreshFaceMaterial();
		}
	};

	ClearCosmeticAttachments();

	// 1) 본체 머티리얼을 BP 기본값으로 되돌린다.
	//    이게 없으면 옷을 벗어도 직전 옷의 머티리얼이 남는다.
	if (const ADRCharacter* CDO = GetClass() ? GetClass()->GetDefaultObject<ADRCharacter>() : nullptr)
	{
		ResetMeshMaterialsFrom(GetMesh(), CDO->GetMesh());
		ResetMeshMaterialsFrom(FirstPersonMesh, CDO->FirstPersonMesh);
		ResetMeshMaterialsFrom(Weapon, CDO->Weapon);
	}

	const UDRGameInstance* GI = GetGameInstance<UDRGameInstance>();
	const UDRCosmeticCatalog* Catalog = GI ? GI->GetCosmeticCatalog() : nullptr;
	if (!Catalog) return;

	const int32 CategoryCount = DRGetCosmeticCategoryCount();
	CosmeticAttachTP.SetNum(CategoryCount);
	CosmeticAttachFP.SetNum(CategoryCount);

	// 공용 옷의 로봇별 위치를 고를 기준 (Plan(옷장) D-32)
	const EPlayerCharacterClass CosmeticClass = ResolveCosmeticClass();

	// 2) Head → Face → Body → Tail 순으로 겹쳐 적용한다.
	//    같은 머티리얼 슬롯을 두 카테고리가 건드리면 ★나중이 이긴다★ —
	//    순서를 카테고리 순으로 고정해 결과를 결정적으로 만든다.
	for (int32 Index = 0; Index < CategoryCount; ++Index)
	{
		const FName SkinId = AppliedSkinIds.IsValidIndex(Index) ? AppliedSkinIds[Index] : NAME_None;

		const FDRSkinDefinition* Def = Catalog->FindSkin(SkinId);
		if (!Def) continue;

		// 로봇이 바뀌는 순간 등 목록과 몸이 어긋나면 입히지 않는다 (서버 정화가 1차 방어선)
		if (!Def->IsUsableBy(CosmeticClass)) continue;

		ApplyCosmeticMaterials(GetMesh(), Def->BodyMaterialsTP);
		ApplyCosmeticMaterials(FirstPersonMesh, Def->BodyMaterialsFP);
		ApplyCosmeticMaterials(Weapon, Def->WeaponMaterials);

		CosmeticAttachTP[Index] = SpawnCosmeticAttachment(Def->GetThirdPersonFor(CosmeticClass), GetMesh(), false);
		CosmeticAttachFP[Index] = SpawnCosmeticAttachment(Def->FirstPerson, FirstPersonMesh, true);
	}
}

EPlayerCharacterClass ADRCharacter::ResolveCosmeticClass() const
{
	// 빙의된 캐릭터는 PlayerState 가 PlayerCharacterClass 를 덮어써 정확하지만, 프리뷰 · 대기실 캐릭터는
	// BP 기본값 그대로다(자판기 BP 는 범위 밖 값이 들어 있다). 그래서 ★BP 클래스로★ 판정한다 —
	// ClassInfo 의 "로봇 → BP" 표를 거꾸로 찾는다. 정확히 같은 클래스를 먼저, 없으면 자식 클래스를.
	if (const UPlayerCharacterClassInfo* ClassInfo = UDRAbilitySystemLibrary::GetPlayerCharacterClassInfo(this))
	{
		for (const TPair<EPlayerCharacterClass, TSubclassOf<ADRCharacter>>& Pair : ClassInfo->CharacterBPClasses)
		{
			if (Pair.Value && GetClass() == Pair.Value.Get()) return Pair.Key;
		}
		for (const TPair<EPlayerCharacterClass, TSubclassOf<ADRCharacter>>& Pair : ClassInfo->CharacterBPClasses)
		{
			if (Pair.Value && GetClass()->IsChildOf(Pair.Value.Get())) return Pair.Key;
		}
	}
	return PlayerCharacterClass;
}

UMeshComponent* ADRCharacter::SpawnCosmeticAttachment(const FDRSkinAttachSpec& Spec,
	USkeletalMeshComponent* Parent, bool bFirstPerson)
{
	if (!Parent || !Spec.HasMesh()) return nullptr;

	UMeshComponent* Created = nullptr;

	// 로드는 RefreshSkinVisuals 가 끝내 놓았으므로 여기서는 Get() 이 유효하다.
	// (그래도 null 이면 조용히 건너뛴다 — 에셋이 지워진 경우)
	if (USkeletalMesh* SkeletalMesh = Spec.SkeletalMesh.Get())
	{
		USkeletalMeshComponent* SkeletalComp = NewObject<USkeletalMeshComponent>(this);
		SkeletalComp->SetSkeletalMesh(SkeletalMesh);

		if (Spec.bUseLeaderPose)
		{
			// 같은 스켈레톤을 공유하는 의상 — 부모 포즈를 그대로 따라간다.
			// 전용 ABP 가 필요 없고 애니메이션 평가도 한 번만 돈다.
			SkeletalComp->SetLeaderPoseComponent(Parent);
		}

		Created = SkeletalComp;
	}
	else if (UStaticMesh* StaticMesh = Spec.StaticMesh.Get())
	{
		UStaticMeshComponent* StaticComp = NewObject<UStaticMeshComponent>(this);
		StaticComp->SetStaticMesh(StaticMesh);
		Created = StaticComp;
	}

	if (!Created) return nullptr;

	Created->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Created->RegisterComponent();

	// LeaderPose 는 스켈레톤을 공유하므로 소켓 개념이 없다 — 부모 원점에 붙인다.
	const FName SocketName = Spec.bUseLeaderPose ? NAME_None : Spec.SocketName;

	if (!SocketName.IsNone() && !Parent->DoesSocketExist(SocketName))
	{
		UE_LOG(LogDR, Warning,
			TEXT("[Cosmetic] %s: 부모 메시에 '%s' 소켓이 없습니다 — 부착물이 캐릭터 원점에 붙습니다."),
			*GetName(), *SocketName.ToString());
	}

	Created->AttachToComponent(Parent, FAttachmentTransformRules::SnapToTargetNotIncludingScale, SocketName);
	Created->SetRelativeTransform(Spec.RelativeTransform);

	ApplyCosmeticMaterials(Created, Spec.MaterialOverrides);

	// 1인칭 부착물은 뷰모델과 같은 그림자/바운즈 규칙을 따른다
	if (bFirstPerson)
	{
		Created->bCastDynamicShadow = false;
		Created->CastShadow = false;
		Created->BoundsScale = 4.f;	// FirstPersonMesh 와 동일 — depth 압축 WPO 로 인한 컬링 pop 방지
	}

	// 가시성 플래그는 부모 메시를 그대로 따라간다 (대기실/1인칭 전환 상태까지 자동 반영).
	// 단 사망 중에는 숨긴 채로 만든다 (Plan(옷장) T-3)
	Created->SetOnlyOwnerSee(Parent->bOnlyOwnerSee);
	Created->SetOwnerNoSee(Parent->bOwnerNoSee);
	Created->SetVisibility(Parent->IsVisible() && !bCosmeticHiddenForDeath);

	return Created;
}

void ADRCharacter::ApplyCosmeticMaterials(UMeshComponent* Target,
	const TArray<FDRSkinMaterialOverride>& Overrides)
{
	if (!Target) return;

	const int32 NumSlots = Target->GetNumMaterials();

	for (const FDRSkinMaterialOverride& Override : Overrides)
	{
		UMaterialInterface* Material = Override.Material.Get();
		if (!Material) continue;

		if (Override.MaterialSlot < 0 || Override.MaterialSlot >= NumSlots)
		{
			UE_LOG(LogDR, Warning,
				TEXT("[Cosmetic] %s: 머티리얼 슬롯 %d 이 범위를 벗어났습니다 (슬롯 수 %d) — 건너뜁니다."),
				*GetName(), Override.MaterialSlot, NumSlots);
			continue;
		}

		Target->SetMaterial(Override.MaterialSlot, Material);
	}
}

void ADRCharacter::ResetMeshMaterialsFrom(UMeshComponent* Target, const UMeshComponent* Source)
{
	if (!Target || !Source) return;

	const int32 NumSlots = Target->GetNumMaterials();
	for (int32 Index = 0; Index < NumSlots; ++Index)
	{
		Target->SetMaterial(Index, Source->GetMaterial(Index));
	}
}

void ADRCharacter::ClearCosmeticAttachments()
{
	auto DestroyAll = [](TArray<TObjectPtr<UMeshComponent>>& Components)
	{
		for (TObjectPtr<UMeshComponent>& Component : Components)
		{
			if (Component)
			{
				Component->DestroyComponent();
				Component = nullptr;
			}
		}
		Components.Reset();
	};

	DestroyAll(CosmeticAttachTP);
	DestroyAll(CosmeticAttachFP);
}

void ADRCharacter::SyncCosmeticVisibility()
{
	const bool bHiddenForDeath = bCosmeticHiddenForDeath;

	auto Sync = [bHiddenForDeath](TArray<TObjectPtr<UMeshComponent>>& Components, const USkeletalMeshComponent* Parent)
	{
		if (!Parent) return;

		for (const TObjectPtr<UMeshComponent>& Component : Components)
		{
			if (!Component) continue;

			Component->SetOnlyOwnerSee(Parent->bOnlyOwnerSee);
			Component->SetOwnerNoSee(Parent->bOwnerNoSee);
			Component->SetVisibility(Parent->IsVisible() && !bHiddenForDeath);	// Plan(옷장) T-3
		}
	};

	Sync(CosmeticAttachTP, GetMesh());
	Sync(CosmeticAttachFP, FirstPersonMesh);
}

#if WITH_EDITOR
EDataValidationResult ADRCharacter::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult Result = Super::IsDataValid(Context);
	if (!AttackSpeedBuffVFX)
	{
		Context.AddWarning(FText::FromString(TEXT("AttackSpeedBuffVFX 가 비어 있다 — 공속 버프 몸 이펙트가 안 나온다 (NE_Buff 지정)")));
	}
	return Result;
}
#endif

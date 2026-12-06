// Copyright DaeRune


#include "Character/DRRobotVacuumCharacter.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/AudioComponent.h"
#include "Camera/CameraComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "UObject/ConstructorHelpers.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "DRGameplayTags.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Misc/DataValidation.h"
#include "Net/UnrealNetwork.h"
#include "Player/DRPlayerController.h"
#include "Player/DRInteractionComponent.h"
#include "Sound/SoundBase.h"
#include "AbilitySystem/DRAbilitySystemLibrary.h"
#include "Character/DREnemy.h"
#include "Game/DRProgressionConfig.h"
#include "DaeRune/DaeRune.h"
#include "DaeRune/DRLogChannels.h"
#include "EngineUtils.h"
#include "UI/Widget/DRDashScreenWidget.h"

#define LOCTEXT_NAMESPACE "DRInteraction"

namespace
{
	// 지속 돌진 관통 판정 스윕의 최대 길이. 한 틱에 이보다 멀리 옮겨졌으면(텔레포트 게이트 등) 지금 자리만 본다 —
	// 벽 너머 적까지 쓸지 않게. 지속 돌진 ≈ 1100uu/s 라 0.3초 넘게 끊긴 틱만 걸린다
	constexpr float PassThroughMaxSweepDistance = 400.f;
}

namespace DRDashVFX
{
	// 돌진 이펙트 User 파라미터 이름 — NS_DRFX_DashCharge / NS_DRFX_DashTrail (Saved/DRFX/scripts/build_dash_vfx.txt) 와 함께 바꾼다
	const FName InflowRate(TEXT("InflowRate"));       // 흡입구로 빨려 드는 바람결 수 (/s)
	const FName InflowSpeed(TEXT("InflowSpeed"));     // 슬롯 쪽으로 빨려 드는 속도 = 바람 속도 (★음수 — From Point 의 반대 방향★)
	const FName InflowSizeMin(TEXT("InflowSizeMin")); // 바람결 굵기 · 길이 (길이 = 잔상)
	const FName InflowSizeMax(TEXT("InflowSizeMax"));
	const FName InflowTint(TEXT("InflowTint"));       // 바람결 색 × 밝기
	const FName EnergyRate(TEXT("EnergyRate"));       // 초록 빛 알갱이 수 (/s, 1인칭 0)
	const FName GlowColor(TEXT("GlowColor"));         // 흡입구 빛 색 × 밝기
	const FName GlowSize(TEXT("GlowSize"));
	const FName TrailLife(TEXT("TrailLife"));         // 몸 뒤 바람 자취 수명 = 잔상 길이
	const FName TrailTint(TEXT("TrailTint"));
	const FName LineRate(TEXT("LineRate"));           // 몸을 스쳐 뒤로 흐르는 바람결 수 (/s)
	const FName LineSpeed(TEXT("LineSpeed"));
	const FName LineSizeMin(TEXT("LineSizeMin"));     // 바람결 굵기 · 길이
	const FName LineSizeMax(TEXT("LineSizeMax"));
	const FName DustRate(TEXT("DustRate"));           // 바닥에서 밀려나는 먼지 (/s, 공중이면 0)
}

ADRRobotVacuumCharacter::ADRRobotVacuumCharacter()
{
	// 지속 돌진 자동 전진(Tick) 필요
	PrimaryActorTick.bCanEverTick = true;

	// 근접 감지 스피어 (부품 DetectionSphere 패턴)
	MountDetectionSphere = CreateDefaultSubobject<USphereComponent>(TEXT("MountDetectionSphere"));
	MountDetectionSphere->SetupAttachment(GetCapsuleComponent());
	MountDetectionSphere->SetSphereRadius(300.f);
	MountDetectionSphere->bMultiBodyOverlap = false;
	MountDetectionSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	MountDetectionSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	MountDetectionSphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

	// 화면 상호작용 안내 문구 (UDRInteractionComponent 가 띄운다)
	MountPromptText = LOCTEXT("VacuumMount", "탑승하기");
	DismountPromptText = LOCTEXT("VacuumDismount", "내리기");

	// 돌진 이펙트 (2026-12-06, 원신 풍 — 예전 불꽃 껍질 · 먼지 · 빛 줄기는 뺐다).
	// 에셋은 C++ 만 참조해 DRFX/Systems · UI/ScreenEffects 가 DirectoriesToAlwaysCook. 켜고 끄기 · 세기는 UpdateDashVFX (Tick)
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> DashChargeAsset(TEXT("/Game/Blueprints/VFX/DRFX/Systems/NS_DRFX_DashCharge.NS_DRFX_DashCharge"));
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> DashTrailAsset(TEXT("/Game/Blueprints/VFX/DRFX/Systems/NS_DRFX_DashTrail.NS_DRFX_DashTrail"));
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> DashImpactAsset(TEXT("/Game/Blueprints/VFX/DRFX/Systems/NS_DRFX_DashImpact.NS_DRFX_DashImpact"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> DashScreenAsset(TEXT("/Game/Blueprints/UI/ScreenEffects/M_UI_DashScreen.M_UI_DashScreen"));

	// 흡입구 = 헤드 앞면 슬롯 (공기탄과 같은 AirShotPort — 소켓 +X = 슬롯 밖, +Z = 위)
	DashChargeVFX = CreateDefaultSubobject<UNiagaraComponent>(TEXT("DashChargeVFX"));
	DashChargeVFX->SetupAttachment(GetMesh(), FName("AirShotPort"));
	DashChargeVFX->SetAutoActivate(false);
	DashChargeVFX->SetOwnerNoSee(true);
	if (DashChargeAsset.Succeeded()) DashChargeVFX->SetAsset(DashChargeAsset.Object);

	DashChargeFirstPersonVFX = CreateDefaultSubobject<UNiagaraComponent>(TEXT("DashChargeFirstPersonVFX"));
	DashChargeFirstPersonVFX->SetupAttachment(FirstPersonMesh, FName("AirShotPort"));
	DashChargeFirstPersonVFX->SetAutoActivate(false);
	DashChargeFirstPersonVFX->SetOnlyOwnerSee(true);
	if (DashChargeAsset.Succeeded()) DashChargeFirstPersonVFX->SetAsset(DashChargeAsset.Object);

	// 캡슐(앞 = +X, 원점 = 몸 가운데)에 붙인다
	DashTrailVFX = CreateDefaultSubobject<UNiagaraComponent>(TEXT("DashTrailVFX"));
	DashTrailVFX->SetupAttachment(GetCapsuleComponent());
	DashTrailVFX->SetAutoActivate(false);
	DashTrailVFX->SetOwnerNoSee(true);
	if (DashTrailAsset.Succeeded()) DashTrailVFX->SetAsset(DashTrailAsset.Object);

	if (DashImpactAsset.Succeeded()) DashImpactEffect = DashImpactAsset.Object;
	if (DashScreenAsset.Succeeded()) DashScreenMaterial = DashScreenAsset.Object;

	// 사운드 큐는 BP_DRVacuumCleaner 기본값으로 넣는다
	// (큐가 감쇠(SA_Short) · 사운드 클래스(SC_SFX) · 루프 여부를 들고 있다)
}

void ADRRobotVacuumCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (FirstPersonMesh)
	{
		FirstPersonMeshBaseRelative = FirstPersonMesh->GetRelativeTransform();
		bHasFirstPersonMeshBase = true;
	}

	// 돌진 충돌 감지 바인딩 (판정 자체는 OnCapsuleHit에서 서버 전용으로 수행)
	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->SetNotifyRigidBodyCollision(true);
		Capsule->OnComponentHit.AddDynamic(this, &ADRRobotVacuumCharacter::OnCapsuleHit);
	}

	// 탑승 감지 오버랩 바인딩 (로컬 PC 감지 후보 등록 — 부품 패턴)
	if (MountDetectionSphere)
	{
		// BP에 저장된 오버라이드가 생성자 값을 덮어 오버랩 이벤트가 죽는 사고 방지 (실제 발생했던 버그)
		MountDetectionSphere->SetGenerateOverlapEvents(true);
		MountDetectionSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		MountDetectionSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
		MountDetectionSphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

		MountDetectionSphere->OnComponentBeginOverlap.AddDynamic(this, &ADRRobotVacuumCharacter::OnMountDetectionBeginOverlap);
		MountDetectionSphere->OnComponentEndOverlap.AddDynamic(this, &ADRRobotVacuumCharacter::OnMountDetectionEndOverlap);
	}
}

void ADRRobotVacuumCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 레벨 전환/파괴 시 내 위의 라이더 링크 정리 (라이더 측 정리는 ADRCharacter::EndPlay)
	if (HasAuthority() && RiderOnTop)
	{
		DismountRider(false);
	}

	// ★Plan5(돌진칩)★ 돌진 중 파괴 · 레벨 전환 — 아군 캡슐에 내 이동 무시 항목이 남지 않게 (T-125)
	ApplyAllyPassThrough(false);
	ClearEnemyPassThrough();   // 지속 돌진 적 관통도 같은 이유

	StopAllLoopSounds();

	// 1인칭 돌진 화면 효과는 뷰포트에 붙어 있다 — 폰이 사라지면(클래스 교체 · 리스폰 · 레벨 전환) 함께 뗀다
	if (DashScreenWidget)
	{
		DashScreenWidget->RemoveFromParent();
		DashScreenWidget = nullptr;
	}

	Super::EndPlay(EndPlayReason);
}

void ADRRobotVacuumCharacter::OnMountDetectionBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
                                                           UPrimitiveComponent* OtherComp, int32 OtherBodyIndex,
                                                           bool bFromSweep, const FHitResult& SweepResult)
{
	RefreshMountOverlapStateFor(Cast<ADRCharacter>(OtherActor));
}

void ADRRobotVacuumCharacter::OnMountDetectionEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
                                                         UPrimitiveComponent* OtherComp, int32 OtherBodyIndex)
{
	RefreshMountOverlapStateFor(Cast<ADRCharacter>(OtherActor));
}

void ADRRobotVacuumCharacter::RefreshMountOverlapStateFor(ADRCharacter* Character)
{
	if (!Character || Character == this || !MountDetectionSphere) return;

	ADRPlayerController* PC = Cast<ADRPlayerController>(Character->GetController());
	if (!PC || !PC->IsLocalController()) return;

	// 부품 소지/탑승 여부 같은 동적 조건은 상호작용 컴포넌트의 FindMount 가 감지 주기마다 재검사하므로
	// 여기서는 순수 오버랩 여부만으로 후보 등록/해제한다
	const bool bShouldDetect = MountDetectionSphere->IsOverlappingActor(Character) && !bDead;
	PC->GetInteractionComponent()->SetMountDetectionEnabled(bShouldDetect, this);
}

void ADRRobotVacuumCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// 지속 돌진: "입력 소유" 머신에서 전진 입력 주입 (Plan3 §15.2).
	//
	// ★서버(HasAuthority)에서 주입하면 원격 클라 폰은 제자리에 선다. 이유는 "덮어쓰기"가 아니라
	//   애초에 적용되지 않기 때문이다 (UE 5.5 CharacterMovementComponent.cpp 기준):
	//   - TickComponent:1588 이 ConsumeInputVector()로 입력을 먼저 꺼내 비운다.
	//   - :1677 의 게이트 bShouldPerformControlledCharMove = IsLocallyControlled() || ... 가 false 면
	//     ControlledCharacterMove()가 호출되지 않는다 → 꺼낸 입력은 쓰이지 않고 폐기된다.
	//   - 원격 클라 폰의 실제 이동은 오직 ServerMove RPC 경로에서만 일어나고
	//     (ServerMove_PerformMovement:"Perform actual movement" → MoveAutonomous),
	//     MoveAutonomous:10379 는 Acceleration 을 클라가 보낸 NewAccel 로 덮어쓴다.
	//   → 즉 서버가 밀었다가 되돌아가는 게 아니라, 서버 입력은 링에 오르지도 못하고
	//     클라가 보낸 "가속도 0"이 그대로 적용되어 정지가 확정된다(호스트 화면에서 떨림 없음).
	//
	// 리슨 호스트 폰은 서버=소유 클라라 IsLocallyControlled()가 true 이므로 혼자만 정상 동작했다.
	// IsLocallyControlled = 리슨 호스트 본인 + 원격 소유 클라 양쪽을 커버, 시뮬 프록시는 제외
	// (시뮬 프록시에서 주입하면 복제 위치와 싸운다 — 엔진이 이동 실행 여부를 판정할 때 쓰는 것과 같은 기준).
	// bSustainedDash는 복제 프로퍼티라 소유 클라에도 도착한다 (§4.2). 충돌/데미지/게이지는 여전히 서버 전용.
	// 조향은 컨트롤러 회전(bUseControllerRotationYaw)을 따르므로 마우스로 방향 조절 가능 (Plan3 §10-4)
	if (bSustainedDash && !bDead && IsLocallyControlled())
	{
		AddMovementInput(GetActorForwardVector(), 1.f);
	}

	// 지속 돌진은 적을 막지 않고 관통한다 (이동 무시 = 모든 머신, 관통 피해 판정 = 서버)
	UpdateEnemyPassThrough();

	// 라이더 좌석 추적: 본 소켓의 '위치'만 매 프레임 따라간다 (회전은 라이더 컨트롤러 소유).
	// 라이더가 본이 아닌 캡슐에 attach돼 있어 애니메이션 기울기는 전달되지 않고, 높낮이 움직임만 반영된다.
	// RiderOnTop은 복제되고 메시는 각 머신에서 로컬로 애니메이트되므로 서버/클라 모두에서 수행.
	if (IsValid(RiderOnTop) && RiderOnTop->GetAttachParentActor() == this && GetMesh())
	{
		RiderOnTop->SetActorLocation(
			GetMesh()->GetSocketLocation(RideSocketName) + FVector(0.f, 0.f, RiderOnTop->GetMountZOffset()));
	}

	UpdateWalkSound();

	UpdateDashVFX(DeltaTime);

	if (IsLocallyControlled())
	{
		UpdateFirstPersonMeshLevel();
	}
}

void ADRRobotVacuumCharacter::UpdateFirstPersonMeshLevel()
{
	UCameraComponent* Camera = GetFollowCamera();
	if (!bHasFirstPersonMeshBase || !FirstPersonMesh || !Camera) return;

	// 카메라는 붐(길이 0)이 컨트롤 회전을 따라 돌려서 위치는 그대로고 회전만 바뀐다.
	// 컴포넌트 회전은 붐 틱 전이라 한 프레임 늦을 수 있어 컨트롤 회전을 직접 쓴다
	const FRotator ViewRotation = GetControlRotation();
	const float Pitch = FRotator::NormalizeAxis(ViewRotation.Pitch);

	if (bKeepFirstPersonMeshLevelWhenLookingDown && Pitch < 0.f)
	{
		const FVector CameraLocation = Camera->GetComponentLocation();
		const FTransform ViewTransform(ViewRotation, CameraLocation);
		const FTransform LevelViewTransform(FRotator(0.f, ViewRotation.Yaw, ViewRotation.Roll), CameraLocation);

		// 정면을 볼 때 있을 자리(월드)를 지금 카메라 기준으로 바꿔 넣는다
		const FTransform Relative = (FirstPersonMeshBaseRelative * LevelViewTransform).GetRelativeTransform(ViewTransform);
		FirstPersonMesh->SetRelativeLocationAndRotation(Relative.GetLocation(), Relative.GetRotation());
		bFirstPersonMeshLevelApplied = true;
	}
	else if (bFirstPersonMeshLevelApplied)
	{
		FirstPersonMesh->SetRelativeLocationAndRotation(FirstPersonMeshBaseRelative.GetLocation(), FirstPersonMeshBaseRelative.GetRotation());
		bFirstPersonMeshLevelApplied = false;
	}
}

void ADRRobotVacuumCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ADRRobotVacuumCharacter, RiderOnTop);
	DOREPLIFETIME(ADRRobotVacuumCharacter, bSustainedDash);
	DOREPLIFETIME(ADRRobotVacuumCharacter, bIsDashing);
	DOREPLIFETIME(ADRRobotVacuumCharacter, DashStage);      // 남의 화면 돌진 이펙트 세기
	DOREPLIFETIME(ADRRobotVacuumCharacter, DashStageMax);
	DOREPLIFETIME(ADRRobotVacuumCharacter, bDashPassThroughAllies);   // ★Plan5(돌진칩)★ 모든 머신이 이동 무시를 맞춘다 (D-115)

	// 애님 전용 플래그 (ABP가 매 프레임 폴링 — RepNotify 불필요)
	DOREPLIFETIME(ADRRobotVacuumCharacter, bIsDashCharging);
	DOREPLIFETIME(ADRRobotVacuumCharacter, bIsDashChargeFull);
	DOREPLIFETIME(ADRRobotVacuumCharacter, bIsJetJumping);
	DOREPLIFETIME(ADRRobotVacuumCharacter, JetJumpCounter);

	// 소유 클라는 공기탄 충전음을 직접 켜고 끈다
	DOREPLIFETIME_CONDITION(ADRRobotVacuumCharacter, bIsAttackCharging, COND_SkipOwner);
}

void ADRRobotVacuumCharacter::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);

	// 공중 Q 사용 횟수 리셋 (판정은 서버 값만 사용)
	if (HasAuthority())
	{
		AirJumpsUsed = 0;   // ★Plan5(물점프칩)★ (예전 bAirJumpUsed = false — D-107)
		SetJetJumping(false);
	}
}

void ADRRobotVacuumCharacter::MulticastHandleDeath_Implementation(const FVector& DeathImpulse)
{
	// 사망 시 탑승 링크 정리 (서버 경로에서만)
	if (HasAuthority())
	{
		// 내 위의 라이더 강제 하차
		if (RiderOnTop)
		{
			DismountRider(false);
		}

		// 내가 다른 청소기에 타고 있었다면 그쪽 링크 해제
		if (MountedOn)
		{
			MountedOn->DismountRider(false);
		}
	}

	StopAllLoopSounds();

	Super::MulticastHandleDeath_Implementation(DeathImpulse);
}

// ========== 탑승 (마운트 측) ==========

bool ADRRobotVacuumCharacter::CanBeMountedBy(ADRCharacter* Candidate) const
{
	if (!Candidate || Candidate == this) return false;

	// 이미 위에 라이더가 있으면 거부 → "라이더를 얹은 청소기에는 새로 못 탄다" (탑쌓기 순서 규칙)
	if (RiderOnTop != nullptr) return false;

	// 이미 어딘가에 타고 있는 캐릭터는 거부
	if (Candidate->IsMounted()) return false;

	// 사망/부품 소지/스턴 상태 거부
	if (bDead || Candidate->bDead) return false;
	if (Candidate->IsCarryingPart()) return false;
	if (Candidate->bIsStunned) return false;

	// ★Plan5(탑승칩)★ ③ 비상 탈출 뒤 이 청소기 탑승 금지 (D-90) — 클라 프롬프트와 같은 함수
	if (UDRAbilitySystemLibrary::IsRideBannedFrom(Candidate, this)) return false;

	// 순환 방지 1: 내가 타고 있는 체인(아래 방향)에 후보가 있으면 거부 (상호 탑승 차단)
	for (const ADRCharacter* Below = MountedOn; Below; Below = Below->MountedOn)
	{
		if (Below == Candidate) return false;
	}

	// 순환 방지 2: 후보 위의 라이더 체인(위 방향)에 내가 있으면 거부
	if (const ADRRobotVacuumCharacter* CandidateVac = Cast<ADRRobotVacuumCharacter>(Candidate))
	{
		const ADRCharacter* Above = CandidateVac->RiderOnTop;
		while (Above)
		{
			if (Above == this) return false;
			const ADRRobotVacuumCharacter* AboveVac = Cast<ADRRobotVacuumCharacter>(Above);
			Above = AboveVac ? AboveVac->RiderOnTop.Get() : nullptr;
		}
	}

	return true;
}

void ADRRobotVacuumCharacter::MountRider(ADRCharacter* Rider)
{
	if (!HasAuthority() || !Rider) return;

	RiderOnTop = Rider;
	Rider->MountedOn = this;

	// 라이더 이동 정지 + 마운트와 상호 밀림 방지
	Rider->GetCharacterMovement()->SetMovementMode(MOVE_None);
	Rider->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);

	Rider->AttachToMountSocket(this);

	if (UAbilitySystemComponent* RiderASC = Rider->GetAbilitySystemComponent())
	{
		const FGameplayTag& RidingTag = FDRGameplayTags::Get().State_Riding;
		RiderASC->AddLooseGameplayTag(RidingTag);
		RiderASC->AddReplicatedLooseGameplayTag(RidingTag);
	}

	// ★Plan5(탑승칩)★ ① 탑 인원이 바뀌었다 — 감속 다시 맞추기 (D-81)
	RefreshRideLoadsAfterLinkChange(Rider);
}

void ADRRobotVacuumCharacter::DismountRider(bool bLaunchOff)
{
	if (!HasAuthority() || !RiderOnTop) return;

	ADRCharacter* Rider = RiderOnTop;
	RiderOnTop = nullptr;

	// 라이더가 이미 파괴 중이면 링크만 해제 (EndPlay 경로 대비)
	if (!IsValid(Rider))
	{
		RefreshRideLoadsAfterLinkChange(nullptr);   // ★Plan5(탑승칩)★ (D-81)
		return;
	}

	// 분리 + 겹침 방지 위치 (마운트 위 60 + 전방 80)
	Rider->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	const FVector DismountLocation = GetActorLocation()
		+ FVector(0.f, 0.f, 60.f)
		+ GetActorForwardVector() * 80.f;
	Rider->SetActorLocation(DismountLocation, false, nullptr, ETeleportType::TeleportPhysics);

	Rider->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	if (bLaunchOff)
	{
		// 폴짝 뛰어내리는 연출
		Rider->LaunchCharacter(FVector(0.f, 0.f, 300.f) + GetActorForwardVector() * 200.f, false, false);
	}

	// Pawn 콜리전 응답 복원
	Rider->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);

	if (UAbilitySystemComponent* RiderASC = Rider->GetAbilitySystemComponent())
	{
		const FGameplayTag& RidingTag = FDRGameplayTags::Get().State_Riding;
		RiderASC->RemoveLooseGameplayTag(RidingTag);
		RiderASC->RemoveReplicatedLooseGameplayTag(RidingTag);
	}

	Rider->MountedOn = nullptr;

	// ★Plan5(탑승칩)★ ① 탑 인원이 바뀌었다 — 내린 청소기는 맨 아래가 됐다 (D-81)
	RefreshRideLoadsAfterLinkChange(Rider);

}

FText ADRRobotVacuumCharacter::GetInteractionPromptText(const ADRCharacter* Interactor, bool& bOutUsable) const
{
	return MountPromptText;
}

// ========== 탑승 칩 (Plan5(탑승칩)) ==========

int32 ADRRobotVacuumCharacter::GetRiderCountAbove() const
{
	// 상한 8 은 순환 방어용 (CanBeMountedBy 가 이미 막는다)
	int32 Count = 0;
	const ADRCharacter* Above = RiderOnTop;
	while (IsValid(Above) && Count < 8)
	{
		++Count;
		const ADRRobotVacuumCharacter* AboveVacuum = Cast<ADRRobotVacuumCharacter>(Above);
		Above = AboveVacuum ? AboveVacuum->RiderOnTop.Get() : nullptr;
	}
	return Count;
}

const ADRRobotVacuumCharacter* ADRRobotVacuumCharacter::GetStackBottom() const
{
	const ADRRobotVacuumCharacter* Bottom = this;
	for (int32 Steps = 0; IsValid(Bottom->MountedOn) && Steps < 8; ++Steps)
	{
		Bottom = Bottom->MountedOn;
	}
	return Bottom;
}

void ADRRobotVacuumCharacter::RefreshRideLoad()
{
	if (!HasAuthority()) return;
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!ASC) return;

	const FDRGameplayTags& DRTags = FDRGameplayTags::Get();

	// ★핸들이 아니라 태그로 지운다★ — ASC 는 PlayerState 소유라 리스폰 · 클래스 변경 뒤에도 GE 가 남는다 (T-84)
	ASC->RemoveActiveEffectsWithGrantedTags(FGameplayTagContainer(DRTags.Debuff_RobotVacuum_RideLoad));

	if (bDead || MountedOn) return;   // ① 은 맨 아래(직접 달리는) 청소기만 (D-79)
	if (!UDRAbilitySystemLibrary::HasUpgradeFeature(ASC, DRTags.Upgrade_Feature_Skill_Ride_Power)) return;

	const int32 Riders = GetRiderCountAbove();
	if (Riders <= 0) return;

	const FDRRideChipTuning& Tuning = UDRAbilitySystemLibrary::GetChipTuning(this).Ride;
	UClass* EffectClass = Tuning.PowerLoadEffect.LoadSynchronous();
	if (!EffectClass)
	{
		UE_LOG(LogDR, Warning, TEXT("[RideLoad] ChipTuning.Ride.PowerLoadEffect 미지정 — 칩①이 감속 없이 동작"));
		return;
	}

	const float SpeedMult = FMath::Clamp(1.f - Tuning.PowerSpeedPenaltyPerRider * Riders, 0.05f, 1.f);
	FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
	Context.AddSourceObject(this);
	const FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(EffectClass, 1.f, Context);
	if (!Spec.IsValid()) return;
	Spec.Data->SetSetByCallerMagnitude(DRTags.Data_MoveSpeed_Mult, SpeedMult);
	ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());

	UE_LOG(LogDR, Log, TEXT("[RideLoad] %s 위 %d명 → 이속 ×%.2f"), *GetName(), Riders, SpeedMult);
}

void ADRRobotVacuumCharacter::RefreshRideLoadsAfterLinkChange(ADRCharacter* Rider)
{
	// 탑승한 청소기는 맨 아래가 아니게 됐고, 내린 청소기는 맨 아래가 됐다
	if (ADRRobotVacuumCharacter* RiderVacuum = Cast<ADRRobotVacuumCharacter>(Rider))
	{
		RiderVacuum->RefreshRideLoad();
	}
	// 인원이 바뀐 것은 나부터 맨 아래까지 전부다 (T-85)
	int32 Steps = 0;
	for (ADRRobotVacuumCharacter* Vacuum = this; IsValid(Vacuum) && Steps++ < 8; Vacuum = Vacuum->MountedOn)
	{
		Vacuum->RefreshRideLoad();
	}
}

void ADRRobotVacuumCharacter::EmergencyEjectRider()
{
	if (!HasAuthority() || bDead || !IsValid(RiderOnTop)) return;

	ADRCharacter* Rider = RiderOnTop;
	UAbilitySystemComponent* SelfASC = GetAbilitySystemComponent();
	const FDRRideChipTuning& Tuning = UDRAbilitySystemLibrary::GetChipTuning(this).Ride;

	// ① 먼저 내린다 — 이후 회복 · 금지는 탑 상태와 무관해진다 (D-89). 감속 갱신도 DismountRider 가 한다
	DismountRider(/*bLaunchOff*/ true);

	// ② 둘 다 회복. 대상은 방금까지 내 위에 있던 아군과 나 자신이라 팀 판정이 필요 없다 (T-33)
	UDRAbilitySystemLibrary::ApplyHealToActor(Rider, SelfASC, Tuning.EjectHealEffect, Tuning.EjectHealAmount, this);
	UDRAbilitySystemLibrary::ApplyHealToActor(this, SelfASC, Tuning.EjectHealEffect, Tuning.EjectHealAmount, this);

	// ③ 이 청소기 탑승 금지 — 소스 = 내 ASC 로 "어느 청소기"인지 구분한다 (D-90)
	const FActiveGameplayEffectHandle Ban =
		UDRAbilitySystemLibrary::ApplyTimedTagEffect(Rider, SelfASC, Tuning.EjectBanEffect, Tuning.EjectBanDuration);

	UE_LOG(LogDR, Log, TEXT("[RideEject] %s → %s 비상 탈출 · 회복 %.0f · 금지 %.0f초%s"),
		*GetName(), *GetNameSafe(Rider), Tuning.EjectHealAmount, Tuning.EjectBanDuration,
		Ban.IsValid() ? TEXT("") : TEXT(" ★EjectBanEffect 미지정 — 금지 없음★"));
}

void ADRRobotVacuumCharacter::OnUpgradeEffectsRefreshed()
{
	RefreshRideLoad();   // 서버에서만 실제로 동작. 빙의 때 리스폰 잔류 감속도 지운다
}

// ========== 돌진 ==========

void ADRRobotVacuumCharacter::SetDashCollisionEnabled(bool bEnabled)
{
	if (!HasAuthority()) return;
	bDashCollisionArmed = bEnabled;
}

void ADRRobotVacuumCharacter::SetDashing(bool bEnabled)
{
	if (!HasAuthority() || bIsDashing == bEnabled) return;
	bIsDashing = bEnabled;
	OnRep_IsDashing();   // 리슨 서버 parity (서버에서 직접 호출하는 관례)
}

void ADRRobotVacuumCharacter::OnRep_IsDashing()
{
	RefreshTagDrivenVFX();

	if (GetNetMode() == NM_DedicatedServer) return;

	// 시작음은 꺼짐 → 켜짐 엣지에서 1회. 루프는 플래그를 그대로 따른다
	const bool bWasLooping = IsLoopSoundActive(DashLoopAudio);
	const bool bShouldLoop = bIsDashing && !bDead;
	if (bShouldLoop && !bWasLooping)
	{
		PlayAttachedSound(DashStartSound);
	}
	SetLoopSound(DashLoopAudio, DashLoopSound, bShouldLoop);
}

void ADRRobotVacuumCharacter::RefreshTagDrivenVFX()
{
	Super::RefreshTagDrivenVFX();   // 공속 버프 몸 이펙트
	// 돌진 이펙트는 Tick(UpdateDashVFX)이 충전 · 돌진 · 사망 상태를 보고 켜고 끈다
}

void ADRRobotVacuumCharacter::SetDashStage(int32 Stage, int32 MaxStage)
{
	if (!HasAuthority()) return;
	DashStage = static_cast<uint8>(FMath::Clamp(Stage, 0, 255));
	DashStageMax = static_cast<uint8>(FMath::Clamp(MaxStage, 1, 255));
}

void ADRRobotVacuumCharacter::UpdateDashVFX(float DeltaTime)
{
	if (GetNetMode() == NM_DedicatedServer) return;

	// 목표 세기 — 충전 중 · 돌진 중 (죽으면 0), 칸 0~1
	const float ChargeTarget = (bIsDashCharging && !bDead) ? 1.f : 0.f;
	const float MoveTarget = (bIsDashing && !bDead) ? 1.f : 0.f;
	const float StageTarget = DashStageMax > 0 ? FMath::Clamp(static_cast<float>(DashStage) / DashStageMax, 0.f, 1.f) : 0.f;

	const bool bIdle = ChargeTarget == 0.f && MoveTarget == 0.f && DashChargeFX == 0.f && DashMoveFX == 0.f;
	if (bIdle && DashStageFX == 0.f && DashScreenImpactAge < 0.f) return;

	// 서서히 따라간다 — 충전이 시작되면 바람 · 빛이 천천히 모이고, 칸이 오를 때마다 조금씩 세진다
	const float Blend = 1.f - FMath::Exp(-DeltaTime / FMath::Max(DashVFXBlendTime, 0.01f));
	auto Follow = [Blend](float& Value, float Target)
	{
		Value = FMath::Lerp(Value, Target, Blend);
		if (FMath::Abs(Value - Target) < 0.005f) Value = Target;
	};
	Follow(DashChargeFX, ChargeTarget);
	Follow(DashMoveFX, MoveTarget);
	Follow(DashStageFX, StageTarget);

	// 칸이 오를수록 같은 모양에서 바람 속도 · 잔상 길이 · 밝기만 커진다 (0칸 = 충전 막 시작)
	const float Stage = DashStageFX;
	auto SetActive = [](UNiagaraComponent* Comp, bool bOn)
	{
		if (!Comp) return;
		// Deactivate = 새로 뿜지 않고 남은 입자는 수명대로 사라진다 (툭 꺼지지 않게)
		if (bOn && !Comp->IsActive()) Comp->Activate(true);
		else if (!bOn && Comp->IsActive()) Comp->Deactivate();
	};

	// ---- 충전: 흡입구로 바람 · 빛이 모인다 (3인칭은 초록 빛 에너지까지, 1인칭은 작고 옅게)
	const bool bChargeOn = DashChargeFX > 0.01f;
	auto ApplyCharge = [&](UNiagaraComponent* Comp, float RateScale, float EnergyScale, float SizeScale, float BrightScale, const FLinearColor& GlowTint)
	{
		SetActive(Comp, bChargeOn);
		if (!Comp || !bChargeOn) return;
		const float Bright = FMath::Lerp(0.7f, 1.5f, Stage) * BrightScale;
		Comp->SetVariableFloat(DRDashVFX::InflowRate, FMath::Lerp(12.f, 44.f, Stage) * DashChargeFX * RateScale);
		Comp->SetVariableFloat(DRDashVFX::InflowSpeed, -FMath::Lerp(150.f, 330.f, Stage));
		const float Length = FMath::Lerp(14.f, 34.f, Stage) * SizeScale;
		Comp->SetVariableVec2(DRDashVFX::InflowSizeMin, FVector2D(2.f, Length * 0.65f));
		Comp->SetVariableVec2(DRDashVFX::InflowSizeMax, FVector2D(3.f, Length));
		Comp->SetVariableLinearColor(DRDashVFX::InflowTint, FLinearColor(Bright, Bright, Bright, 1.f));
		Comp->SetVariableFloat(DRDashVFX::EnergyRate, FMath::Lerp(6.f, 34.f, Stage) * DashChargeFX * EnergyScale);
		const float Glow = FMath::Lerp(0.35f, 1.5f, Stage) * DashChargeFX * BrightScale;
		Comp->SetVariableLinearColor(DRDashVFX::GlowColor, FLinearColor(GlowTint.R * Glow, GlowTint.G * Glow, GlowTint.B * Glow, 1.f));
		Comp->SetVariableFloat(DRDashVFX::GlowSize, FMath::Lerp(16.f, 46.f, Stage) * SizeScale);
	};
	// 3인칭: 초록 빛 에너지 / 1인칭: 흰 민트 빛 조금 (화면 효과가 주 — 흡입구엔 빛과 바람결 몇 가닥만)
	ApplyCharge(DashChargeVFX, 1.f, 1.f, 1.f, 1.f, FLinearColor(0.35f, 1.f, 0.55f));
	ApplyCharge(DashChargeFirstPersonVFX, 0.35f, 0.f, 0.7f, 0.85f, FLinearColor(0.55f, 1.f, 0.72f));

	// ---- 돌진 (3인칭): 몸 뒤 짧은 바람 자취 + 바닥 가까이 밀려나는 먼지
	const bool bMoveOn = DashMoveFX > 0.01f;
	SetActive(DashTrailVFX, bMoveOn);
	if (DashTrailVFX && bMoveOn)
	{
		const UCharacterMovementComponent* Move = GetCharacterMovement();
		const bool bGrounded = Move && Move->IsMovingOnGround();
		const float Bright = FMath::Lerp(0.7f, 1.4f, Stage);
		DashTrailVFX->SetVariableFloat(DRDashVFX::TrailLife, FMath::Lerp(0.1f, 0.22f, Stage));
		DashTrailVFX->SetVariableLinearColor(DRDashVFX::TrailTint, FLinearColor(Bright, Bright, Bright, 1.f));
		DashTrailVFX->SetVariableFloat(DRDashVFX::LineRate, FMath::Lerp(24.f, 70.f, Stage) * DashMoveFX);
		DashTrailVFX->SetVariableFloat(DRDashVFX::LineSpeed, FMath::Lerp(420.f, 900.f, Stage));
		const float LineLength = FMath::Lerp(30.f, 70.f, Stage);
		DashTrailVFX->SetVariableVec2(DRDashVFX::LineSizeMin, FVector2D(2.6f, LineLength * 0.6f));
		DashTrailVFX->SetVariableVec2(DRDashVFX::LineSizeMax, FVector2D(3.4f, LineLength));
		DashTrailVFX->SetVariableFloat(DRDashVFX::DustRate, bGrounded ? FMath::Lerp(14.f, 40.f, Stage) * DashMoveFX : 0.f);
	}

	// ---- 1인칭 화면 효과 (내 청소기만)
	if (IsLocallyControlled())
	{
		UpdateDashScreenEffect(DashChargeFX, DashMoveFX, Stage, DeltaTime);
	}
}

void ADRRobotVacuumCharacter::UpdateDashScreenEffect(float Charge, float Dash, float Stage01, float DeltaTime)
{
	// 충돌: 부딪힌 순간부터 DashScreenImpactDuration 동안 좌우로 터지는 바람결 (진행 0~1)
	float ImpactProgress = 0.f;
	float ImpactStrength = 0.f;
	if (DashScreenImpactAge >= 0.f)
	{
		DashScreenImpactAge += DeltaTime;
		ImpactProgress = DashScreenImpactAge / FMath::Max(DashScreenImpactDuration, 0.05f);
		if (ImpactProgress >= 1.f)
		{
			DashScreenImpactAge = -1.f;
			ImpactProgress = 0.f;
		}
		else
		{
			ImpactStrength = 1.f;
		}
	}

	if (Charge <= 0.01f && Dash <= 0.01f && ImpactStrength <= 0.f)
	{
		if (DashScreenWidget && DashScreenWidget->GetVisibility() != ESlateVisibility::Collapsed)
		{
			DashScreenWidget->SetVisibility(ESlateVisibility::Collapsed);
		}
		return;
	}

	if (!DashScreenWidget)
	{
		APlayerController* PC = Cast<APlayerController>(GetController());
		if (!PC || !PC->IsLocalController() || !DashScreenMaterial) return;
		DashScreenWidget = CreateWidget<UDRDashScreenWidget>(PC, UDRDashScreenWidget::StaticClass());
		if (!DashScreenWidget) return;
		DashScreenWidget->SetMaterial(DashScreenMaterial);
		DashScreenWidget->AddToViewport(-2);   // HUD · 피격 비네트(-1) 아래
	}
	if (DashScreenWidget->GetVisibility() != ESlateVisibility::HitTestInvisible)
	{
		DashScreenWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
	}

	// 바람 흐름: 충전 = 화면 가장자리에서 가운데(흡입구 쪽)로 빨려 들고, 돌진 = 가운데에서 밖으로 스쳐 간다.
	// 위상을 쌓아 칸이 올라 속도가 바뀌어도 결이 튀지 않는다
	const float Direction = Dash > Charge ? -1.f : 1.f;
	DashScreenFlowPhase = FMath::Fmod(DashScreenFlowPhase + DeltaTime * FMath::Lerp(0.7f, 1.6f, Stage01) * Direction, 1000.f);
	DashScreenFocusPhase = FMath::Fmod(DashScreenFocusPhase + DeltaTime * FMath::Lerp(9.f, 15.f, Stage01), 1000.f);   // 집중선은 초당 9~15번 다시 뽑는다

	const float EdgeWind = FMath::Max(Charge * FMath::Lerp(0.35f, 1.f, Stage01), Dash * FMath::Lerp(0.45f, 1.f, Stage01));
	const float FocusLines = Dash * FMath::Lerp(0.35f, 1.f, Stage01);
	DashScreenWidget->SetEffect(EdgeWind, FocusLines, FMath::Lerp(0.7f, 1.25f, Stage01), FMath::Lerp(1.f, 1.8f, Stage01),
		DashScreenFlowPhase, DashScreenFocusPhase, ImpactProgress, ImpactStrength);
}

void ADRRobotVacuumCharacter::SetSustainedDash(bool bEnabled)
{
	if (!HasAuthority() || bSustainedDash == bEnabled) return;

	bSustainedDash = bEnabled;

	// 강화 공기탄 반동 예외 판정용 태그 동기화 (Plan3 §8.2)
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		const FGameplayTag& DashTag = FDRGameplayTags::Get().State_RobotVacuum_SustainedDash;
		if (bEnabled)
		{
			ASC->AddLooseGameplayTag(DashTag);
			ASC->AddReplicatedLooseGameplayTag(DashTag);
		}
		else
		{
			ASC->RemoveLooseGameplayTag(DashTag);
			ASC->RemoveReplicatedLooseGameplayTag(DashTag);
		}
	}
}

// ========== 돌진칩② 아군 통과 (Plan5(돌진칩)) ==========

void ADRRobotVacuumCharacter::SetDashPassThroughAllies(bool bEnabled)
{
	if (!HasAuthority() || bDashPassThroughAllies == bEnabled) return;
	bDashPassThroughAllies = bEnabled;
	OnRep_DashPassThroughAllies();   // 리슨 서버 parity (서버에서 직접 호출하는 관례)
}

void ADRRobotVacuumCharacter::OnRep_DashPassThroughAllies()
{
	ApplyAllyPassThrough(bDashPassThroughAllies);
}

void ADRRobotVacuumCharacter::ApplyAllyPassThrough(bool bEnable)
{
	if (!GetCapsuleComponent()) return;

	// 먼저 이 머신에서 넣었던 것을 전부 되돌린다 (켜기 · 끄기 공통 — 중복 등록 방지)
	for (const TWeakObjectPtr<ADRCharacter>& Weak : PassThroughAllies)
	{
		SetMutualMoveIgnore(Weak.Get(), false);
	}
	PassThroughAllies.Reset();

	if (!bEnable || !GetWorld()) return;

	// ★양쪽 다★ — 내가 움직일 때도, 아군이 움직일 때도 서로 막지 않는다 (T-124).
	// 이동 무시는 복제되지 않아 이 함수가 ★모든 머신★ 에서 돈다 (T-123)
	for (TActorIterator<ADRCharacter> It(GetWorld()); It; ++It)
	{
		ADRCharacter* Ally = *It;
		if (Ally == this || UDRAbilitySystemLibrary::IsNotFriend(this, Ally)) continue;   // 플레이어끼리만 (D-116)

		SetMutualMoveIgnore(Ally, true);
		PassThroughAllies.Add(Ally);
	}
}

void ADRRobotVacuumCharacter::SetMutualMoveIgnore(ACharacter* Other, bool bIgnore)
{
	if (!Other) return;

	if (UCapsuleComponent* MyCapsule = GetCapsuleComponent())
	{
		MyCapsule->IgnoreActorWhenMoving(Other, bIgnore);
	}
	if (UCapsuleComponent* OtherCapsule = Other->GetCapsuleComponent())
	{
		OtherCapsule->IgnoreActorWhenMoving(this, bIgnore);
	}
}

// ========== 지속 돌진 적 관통 ==========

void ADRRobotVacuumCharacter::UpdateEnemyPassThrough()
{
	// 지속 돌진이 아니면 넣었던 것을 되돌린다 — bSustainedDash 는 복제되므로 모든 머신이 따라 끈다
	if (!bSustainedDash || bDead)
	{
		ClearEnemyPassThrough();
		return;
	}

	UWorld* World = GetWorld();
	UCapsuleComponent* Capsule = GetCapsuleComponent();
	if (!World || !Capsule) return;

	// ① 이동: 아군 통과와 같은 "서로 이동 무시". 서버와 소유 클라가 같아야 위치 보정이 없으므로 모든 머신에서 하고,
	//    돌진 중에도 웨이브가 계속 나오므로 매 틱 새 적까지 넣는다
	for (TActorIterator<ADREnemy> It(World); It; ++It)
	{
		AddEnemyPassThrough(*It);
	}

	// ② 피해 판정 (서버): 지난 틱 위치 → 지금 위치를 캡슐로 쓸어 그 사이 지나간 적을 모두 찾는다.
	//    겹침만 보면 프레임이 끊기거나 원격 클라 이동이 몰려 올 때 적을 건너뛸 수 있다
	if (!HasAuthority() || !bDashCollisionArmed) return;

	const FVector End = Capsule->GetComponentLocation();
	FVector Start = bHasPassThroughSweepStart ? PassThroughSweepStart : End;
	if (FVector::DistSquared(Start, End) > FMath::Square(PassThroughMaxSweepDistance))
	{
		Start = End;
	}
	PassThroughSweepStart = End;
	bHasPassThroughSweepStart = true;

	// 폰 이동을 막는 것(= 예전에 돌진을 멈추던 적 캡슐)만 찾되, 첫 적에서 멈추지 않게 전부 겹침으로 받는다.
	// 길이 0 스윕도 시작 자리의 겹침을 돌려준다
	TArray<FHitResult> Hits;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(VacuumDashPassThrough), false, this);
	World->SweepMultiByChannel(Hits, Start, End, Capsule->GetComponentQuat(), Capsule->GetCollisionObjectType(),
		Capsule->GetCollisionShape(), Params, FCollisionResponseParams(ECR_Overlap));

	for (const FHitResult& Hit : Hits)
	{
		if (!bSustainedDash || !bDashCollisionArmed) break;   // 앞선 통지 중에 돌진이 끝났다 (사망 등)

		if (ADREnemy* Enemy = Cast<ADREnemy>(Hit.GetActor()))
		{
			NotifyDashPassThrough(Enemy, Hit);
		}
	}
}

void ADRRobotVacuumCharacter::AddEnemyPassThrough(ADREnemy* Enemy)
{
	bool bAlreadyIgnored = false;
	PassThroughEnemies.Add(Enemy, &bAlreadyIgnored);
	if (!bAlreadyIgnored)
	{
		SetMutualMoveIgnore(Enemy, true);
	}
}

void ADRRobotVacuumCharacter::ClearEnemyPassThrough()
{
	for (const TWeakObjectPtr<ADREnemy>& Weak : PassThroughEnemies)
	{
		// 파괴 대기 중인 적도 되돌린다 — 내 이동 무시 목록에 남지 않게
		SetMutualMoveIgnore(Weak.Get(/*bEvenIfPendingKill*/ true), false);
	}
	PassThroughEnemies.Reset();
	DashPassHitTimes.Reset();
	bHasPassThroughSweepStart = false;
}

void ADRRobotVacuumCharacter::NotifyDashPassThrough(ADREnemy* Enemy, const FHitResult& Hit)
{
	// 같은 적은 마지막 관통 피해 뒤 DashPassThroughRehitInterval 이 지나야 다시 맞는다
	// (관통하는 동안 여러 틱 겹쳐 있으므로 간격이 없으면 매 틱 맞는다)
	const double Now = GetWorld()->GetTimeSeconds();
	if (const double* LastHitTime = DashPassHitTimes.Find(Enemy))
	{
		if (Now - *LastHitTime < DashPassThroughRehitInterval) return;
	}

	DashPassHitTimes.Add(Enemy, Now);
	OnDashPassThrough.Broadcast(Enemy, Hit);
}

void ADRRobotVacuumCharacter::MulticastPlayDashImpact_Implementation(FVector_NetQuantize Location, FVector_NetQuantizeNormal Normal)
{
	if (GetNetMode() == NM_DedicatedServer) return;

	if (DashImpactSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, DashImpactSound, Location);
	}

	// 부딪힌 면에서 바람이 옆으로 터진다 — +X = 면 바깥(청소기 쪽), 옆 = 면을 따라.
	// 1인칭은 이 자리가 카메라 바로 앞(약 17uu)이라 근접 페이드로 거의 안 보인다 → 화면 효과로 좌우로 터지는 바람결을 그린다
	if (IsLocallyControlled())
	{
		DashScreenImpactAge = 0.f;
	}
	if (DashImpactEffect)
	{
		FVector Facing = FVector(Normal);
		if (Facing.IsNearlyZero())
		{
			Facing = -GetActorForwardVector();
		}
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, DashImpactEffect, FVector(Location) + Facing * 4.f, Facing.Rotation(),
			FVector::OneVector, true, true, ENCPoolMethod::AutoRelease);
	}
}

void ADRRobotVacuumCharacter::MulticastPlayDashBrakeSound_Implementation()
{
	if (GetNetMode() == NM_DedicatedServer) return;

	// 급정거하며 미끄러지므로 몸에 붙여 재생
	PlayAttachedSound(DashBrakeSound);
}

void ADRRobotVacuumCharacter::OnCapsuleHit(UPrimitiveComponent* HitComponent, AActor* OtherActor,
                                           UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	// 판정은 전부 서버 + 돌진 버프 활성 중에만
	if (!HasAuthority() || !bDashCollisionArmed) return;
	if (!OtherActor || OtherActor == this) return;

	// 탑 상태에서 서로 충돌 판정 금지
	if (OtherActor == RiderOnTop || OtherActor == MountedOn) return;

	// ★Plan5(돌진칩)★ ② 아군 통과 중이면 아군 충돌은 무시 — 무시 목록에 없던 아군(돌진 중 부활 · 입장)의 안전망.
	//   피해 · 돌진 종료가 절대 없다 (물리적으로는 막힐 수 있다) (D-115)
	if (bDashPassThroughAllies && !UDRAbilitySystemLibrary::IsNotFriend(this, OtherActor)) return;

	// 지속 돌진은 적을 관통한다 — 이동 무시에 아직 없던 적(이번 틱에 나타난 적 · 그 적이 나에게 부딪힘)의 안전망.
	// 막히는 건 이번 한 번뿐이고, 피해는 관통과 같은 간격 규칙 · 돌진은 멈추지 않는다
	if (bSustainedDash)
	{
		if (ADREnemy* Enemy = Cast<ADREnemy>(OtherActor))
		{
			AddEnemyPassThrough(Enemy);
			NotifyDashPassThrough(Enemy, Hit);
			return;
		}
	}

	// Pawn(적/타 플레이어) 또는 수직면(벽/지형지물 — 바닥 착지는 노말 Z가 커서 제외)
	const bool bHitPawn = Cast<APawn>(OtherActor) != nullptr;
	const bool bHitVerticalSurface = !bHitPawn && Hit.ImpactNormal.Z < 0.7f;
	if (!bHitPawn && !bHitVerticalSurface) return;

	// 속도 게이트는 벽/지형(수직면)에만 적용. Pawn 충돌은 armed(돌진 중)만으로 유효 판정 —
	// 충돌 프레임에서 CMC가 블로킹을 해소하며 GetVelocity가 순항 속도보다 저평가돼
	// 적/플레이어 타격이 간헐적으로 누락되던 문제를 제거한다.
	// 벽도 같은 이유로 직전 갱신 속도와 큰 쪽을 본다 — 충돌 이벤트는 이동이 끝난 뒤 나가고, 그때 GetVelocity 는
	// 막히기 전까지 실제로 간 거리로 다시 계산돼 있다 (2026-12-06 실측: 평평한 벽 정면 충돌 순간 114~128, 직전 770~880 →
	// 정면 충돌 대부분이 무시되고 돌진이 벽을 민 채 게이지 감소로 끝났다)
	const float ImpactSpeed = FMath::Max(GetVelocity().Size2D(), GetCharacterMovement()->GetLastUpdateVelocity().Size2D());
	if (!bHitPawn && ImpactSpeed < DashImpactMinSpeed) return;

	// 중복 발화 방지: 1회 브로드캐스트 후 해제 (GA가 FinishDash에서 재확인)
	bDashCollisionArmed = false;
	OnDashImpact.Broadcast(OtherActor, Hit);
}

// ========== 애님 전용 플래그 ==========

void ADRRobotVacuumCharacter::SetDashCharging(bool bNew)
{
	if (!HasAuthority()) return;

	// 충전이 끝나면 최대 충전도 끝 — 두 플래그를 다 바꾼 뒤 소리를 한 번만 맞춘다.
	// (최대 충전을 먼저 끄고 소리를 맞추면 "충전 중 · 최대 아님"이 잠깐 보여 놓는 순간 충전음이 튄다)
	const bool bClearFull = !bNew && bIsDashChargeFull;
	if (bIsDashCharging == bNew && !bClearFull) return;
	bIsDashCharging = bNew;
	if (bClearFull)
	{
		bIsDashChargeFull = false;
	}
	UpdateDashChargeSound();   // 리슨 서버 parity (클라는 같은 묶음으로 복제된 두 플래그를 다 받은 뒤 OnRep 이 돈다)
}

void ADRRobotVacuumCharacter::SetDashChargeFull(bool bNew)
{
	if (!HasAuthority()) return;
	bNew = bNew && bIsDashCharging;
	if (bIsDashChargeFull == bNew) return;
	bIsDashChargeFull = bNew;
	OnRep_IsDashChargeFull();   // 리슨 서버 parity
}

void ADRRobotVacuumCharacter::OnRep_IsDashCharging()
{
	UpdateDashChargeSound();
}

void ADRRobotVacuumCharacter::OnRep_IsDashChargeFull()
{
	UpdateDashChargeSound();
}

void ADRRobotVacuumCharacter::UpdateDashChargeSound()
{
	if (GetNetMode() == NM_DedicatedServer) return;

	// 두 플래그가 따로 복제돼 잠깐 "가득 참 · 충전 아님"이 보일 수 있다 — 충전 중일 때만 어느 쪽이든 낸다
	const bool bCharging = bIsDashCharging && !bDead;
	SetLoopSound(DashChargeAudio, DashChargingSound, bCharging && !bIsDashChargeFull);
	SetLoopSound(DashFullChargeAudio, DashFullChargeSound, bCharging && bIsDashChargeFull);
}

void ADRRobotVacuumCharacter::SetJetJumping(bool bNew)
{
	if (!HasAuthority()) return;
	bIsJetJumping = bNew;

	if (bNew)
	{
		// 발동 1회당 1 증가 — bIsJetJumping이 이미 true여도 변화가 생겨
		// FP ABP가 "지상 Q → 공중 Q" 2연속에서도 엣지를 감지할 수 있다 (Plan5 §4.6.2)
		++JetJumpCounter;
	}
}

// ========== FP 애니메이션 (Plan5 §5.2) ==========

void ADRRobotVacuumCharacter::ClientPlayDashEndFPMontage_Implementation(bool bFromImpact)
{
	// 소유 클라(리슨 호스트 포함)에서만 도착. FP 메시가 안 보이는 상태(사망 등)면 생략
	UAnimMontage* Montage = bFromImpact ? FPDashCrushMontage.Get() : FPDashStopMontage.Get();
	if (!Montage || !FirstPersonMesh || !FirstPersonMesh->IsVisible()) return;

	if (UAnimInstance* AnimInst = FirstPersonMesh->GetAnimInstance())
	{
		AnimInst->Montage_Play(Montage);
	}
}

// ========== FP 기준 발사 (Plan5 §6) ==========

FVector ADRRobotVacuumCharacter::GetCombatSocketLocation_Implementation(const FGameplayTag& MontageTag)
{
	if (MontageTag.MatchesTagExact(FDRGameplayTags::Get().CombatSocket_LeftHand)
		&& FirstPersonMesh && FirstPersonMesh->DoesSocketExist(FPMuzzleSocketName))
	{
		return GetAirShotSpawnLocation();
	}
	return Super::GetCombatSocketLocation_Implementation(MontageTag);
}

FVector ADRRobotVacuumCharacter::GetAirShotSpawnLocation() const
{
	FVector Muzzle = FirstPersonMesh->GetSocketLocation(FPMuzzleSocketName);
	const UCameraComponent* Camera = GetFollowCamera();
	if (!Camera) return Muzzle;

	// FP 모델 수평 유지(UpdateFirstPersonMeshLevel)는 로컬 조종자만 한다 — 서버의 원격 플레이어 FP 모델은 시선과 같이 숙여져
	// 아래를 보면 헤드 슬롯이 바닥 밑까지 내려간다. 그 플레이어 화면과 같은 자세(정면을 볼 때 자리)의 슬롯으로 계산한다
	if (!IsLocallyControlled() && bKeepFirstPersonMeshLevelWhenLookingDown && bHasFirstPersonMeshBase)
	{
		const FRotator ViewRotation = GetControlRotation();
		if (FRotator::NormalizeAxis(ViewRotation.Pitch) < 0.f)
		{
			const FTransform LevelView(FRotator(0.f, ViewRotation.Yaw, ViewRotation.Roll), Camera->GetComponentLocation());
			const FTransform SocketInMesh = FirstPersonMesh->GetSocketTransform(FPMuzzleSocketName, RTS_Component);
			Muzzle = (SocketInMesh * FirstPersonMeshBaseRelative * LevelView).GetLocation();
		}
	}

	// 헤드는 캡슐보다 100uu 넘게 앞에 있다 — 벽에 붙어 쏘면 슬롯이 벽(이동 차단 볼륨) 속이나 너머다.
	// 카메라에서 슬롯 사이에 투사체가 부딪히는 것이 있으면 그 앞에서 쏜다 (벽 너머로 쏘이지 않게, 투사체 구 반지름 25 보다 멀리)
	constexpr float WallMargin = 30.f;
	const FVector Eye = Camera->GetComponentLocation();
	FHitResult Hit;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(VacuumAirShotMuzzle), false, this);
	if (GetWorld()->LineTraceSingleByChannel(Hit, Eye, Muzzle, ECC_Projectile, Params) && !Hit.bStartPenetrating)
	{
		Muzzle = Hit.Location - (Muzzle - Eye).GetSafeNormal() * FMath::Min(WallMargin, Hit.Distance);
	}
	return Muzzle;
}

FVector ADRRobotVacuumCharacter::GetAirShotPortLocation() const
{
	if (IsLocallyControlled() && FirstPersonMesh && FirstPersonMesh->IsVisible() && FirstPersonMesh->DoesSocketExist(FPMuzzleSocketName))
	{
		return FirstPersonMesh->GetSocketLocation(FPMuzzleSocketName);
	}
	const USkeletalMeshComponent* Body = GetMesh();
	if (Body && Body->DoesSocketExist(TPMuzzleSocketName))
	{
		return Body->GetSocketLocation(TPMuzzleSocketName);
	}
	return GetActorLocation();
}

// ========== 사운드 ==========

void ADRRobotVacuumCharacter::PlayAirShotSound(bool bEnhanced)
{
	PlayPredictedSound(bEnhanced ? AttackEnhancedSound.Get() : AttackSound.Get());
}

void ADRRobotVacuumCharacter::PlayJetJumpSound()
{
	PlayPredictedSound(JetJumpSound);
}

void ADRRobotVacuumCharacter::OnJumped_Implementation()
{
	Super::OnJumped_Implementation();

	// 클라 이동 재실행(서버 보정 후 리플레이) 중에도 불린다 — 그때는 이미 들은 점프다
	if (bClientUpdating) return;

	PlayPredictedSound(JumpSound);
}

void ADRRobotVacuumCharacter::PlayPredictedSound(USoundBase* Sound)
{
	if (!Sound) return;

	// 입력한 머신(소유 클라 · 리슨 호스트 본인)은 서버를 기다리지 않고 바로 듣는다
	if (IsLocallyControlled())
	{
		PlayAttachedSound(Sound);
	}

	// 나머지 머신에는 서버가 알린다 — 멀티캐스트 쪽에서 소유 클라를 건너뛴다
	if (HasAuthority())
	{
		MulticastPlayPredictedSound(Sound);
	}
}

void ADRRobotVacuumCharacter::MulticastPlayPredictedSound_Implementation(USoundBase* Sound)
{
	if (GetNetMode() == NM_DedicatedServer) return;
	if (IsLocallyControlled()) return;   // PlayPredictedSound 에서 이미 재생했다

	PlayAttachedSound(Sound);
}

void ADRRobotVacuumCharacter::SetAttackChargingSound(bool bCharging)
{
	// 소유 클라 · 리슨 호스트 본인 — 즉시
	if (IsLocallyControlled())
	{
		SetLoopSound(AttackChargeAudio, AttackChargingSound, bCharging && !bDead);
	}

	if (HasAuthority() && bIsAttackCharging != bCharging)
	{
		bIsAttackCharging = bCharging;
		// 리슨 호스트가 남의 청소기를 볼 때 — 서버에서는 OnRep 이 불리지 않는다
		if (!IsLocallyControlled())
		{
			OnRep_AttackCharging();
		}
	}
}

void ADRRobotVacuumCharacter::OnRep_AttackCharging()
{
	if (GetNetMode() == NM_DedicatedServer) return;
	SetLoopSound(AttackChargeAudio, AttackChargingSound, bIsAttackCharging && !bDead);
}

void ADRRobotVacuumCharacter::PlayAttachedSound(USoundBase* Sound) const
{
	if (!Sound || GetNetMode() == NM_DedicatedServer) return;
	UGameplayStatics::SpawnSoundAttached(Sound, GetRootComponent());
}

void ADRRobotVacuumCharacter::SetLoopSound(TObjectPtr<UAudioComponent>& Audio, USoundBase* Sound, bool bPlay)
{
	if (GetNetMode() == NM_DedicatedServer) return;

	if (bPlay)
	{
		if (!Sound) return;
		if (IsLoopSoundActive(Audio)) return;   // 꺼지는 중(페이드 아웃)이면 다시 켠다

		if (!Audio)
		{
			// bAutoDestroy = false — 같은 컴포넌트를 켰다 껐다 재사용한다
			Audio = UGameplayStatics::SpawnSoundAttached(Sound, GetRootComponent(), NAME_None, FVector::ZeroVector,
				EAttachLocation::KeepRelativeOffset, /*bStopWhenAttachedToDestroyed*/ true, 1.f, 1.f, 0.f,
				nullptr, nullptr, /*bAutoDestroy*/ false);
		}
		else
		{
			Audio->SetSound(Sound);
			Audio->Play();
		}
	}
	else if (IsLoopSoundActive(Audio))
	{
		Audio->FadeOut(0.15f, 0.f);
	}
}

bool ADRRobotVacuumCharacter::IsLoopSoundActive(const UAudioComponent* Audio)
{
	return Audio && Audio->IsPlaying() && Audio->GetPlayState() != EAudioComponentPlayState::FadingOut;
}

void ADRRobotVacuumCharacter::UpdateWalkSound()
{
	if (GetNetMode() == NM_DedicatedServer) return;

	// 돌진 중엔 돌진 루프가 대신한다. 다른 청소기 위에 타고 있으면 내 바퀴는 구르지 않는다
	const UCharacterMovementComponent* Move = GetCharacterMovement();
	const bool bWalking = !bDead && !bIsDashing && !IsMounted() && Move && Move->IsMovingOnGround()
		&& GetVelocity().Size2D() >= WalkSoundMinSpeed;

	SetLoopSound(WalkAudio, WalkSound, bWalking);
}

void ADRRobotVacuumCharacter::StopAllLoopSounds()
{
	for (UAudioComponent* Audio : { WalkAudio.Get(), DashChargeAudio.Get(), DashFullChargeAudio.Get(), DashLoopAudio.Get(), AttackChargeAudio.Get() })
	{
		if (Audio)
		{
			Audio->Stop();
		}
	}
}

#if WITH_EDITOR
EDataValidationResult ADRRobotVacuumCharacter::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult Result = Super::IsDataValid(Context);

	const TPair<const TCHAR*, const USoundBase*> Sounds[] =
	{
		{ TEXT("AttackSound"), AttackSound }, { TEXT("AttackEnhancedSound"), AttackEnhancedSound },
		{ TEXT("AttackChargingSound"), AttackChargingSound }, { TEXT("DashChargingSound"), DashChargingSound },
		{ TEXT("DashFullChargeSound"), DashFullChargeSound },
		{ TEXT("DashStartSound"), DashStartSound }, { TEXT("DashLoopSound"), DashLoopSound },
		{ TEXT("DashBrakeSound"), DashBrakeSound }, { TEXT("DashImpactSound"), DashImpactSound },
		{ TEXT("JumpSound"), JumpSound }, { TEXT("JetJumpSound"), JetJumpSound }, { TEXT("WalkSound"), WalkSound },
	};
	for (const TPair<const TCHAR*, const USoundBase*>& Sound : Sounds)
	{
		if (!Sound.Value)
		{
			Context.AddWarning(FText::FromString(FString::Printf(TEXT("%s 가 비어 있다 — 그 소리가 안 난다"), Sound.Key)));
		}
	}

	if (!DashScreenMaterial)
	{
		Context.AddWarning(FText::FromString(TEXT("DashScreenMaterial 이 비어 있다 — 1인칭 돌진 화면 효과(가장자리 바람 · 집중선)가 안 나온다")));
	}
	return Result;
}
#endif

#undef LOCTEXT_NAMESPACE

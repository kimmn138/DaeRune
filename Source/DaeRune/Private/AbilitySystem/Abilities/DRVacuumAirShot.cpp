// Copyright DaeRune


#include "AbilitySystem/Abilities/DRVacuumAirShot.h"
#include "DaeRune/DRLogChannels.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/DRAbilitySystemComponent.h"
#include "AbilitySystem/DRAbilitySystemLibrary.h"
#include "Actor/DRVacuumAirProjectile.h"
#include "Character/DRRobotVacuumCharacter.h"
#include "DRGameplayTags.h"
#include "GameFramework/Character.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Interaction/CombatInterface.h"
#include "TimerManager.h"

UDRVacuumAirShot::UDRVacuumAirShot()
{
	// 기본 4단계 ([0] 즉발 ~ [3] 강화) — ★BP 가 이 배열을 덮지 않는다(에셋 확인) → 이 값이 곧 게임 값★
	// ★Plan5(공기탄칩)★ 단계당 +20 (사용자 확정 2026-10-07, 예전 10/15/22/35). 칩③은 증가분을 ×0.6 (D-100 · D-101)
	Stages.SetNum(4);
	Stages[0].Damage = 10.f;  Stages[0].ProjectileSpeed = 1500.f;
	Stages[1].Damage = 30.f;  Stages[1].ProjectileSpeed = 1800.f;
	Stages[2].Damage = 50.f;  Stages[2].ProjectileSpeed = 2200.f;
	Stages[3].Damage = 70.f;  Stages[3].ProjectileSpeed = 2600.f;
}

void UDRVacuumAirShot::StartCharging()
{
	UWorld* World = GetWorld();
	if (!World) return;

	ChargeStartTime = World->GetTimeSeconds();
	bCharging = true;
	LastNotifiedStage = -1;

	// ★Plan5(공속칩)★ 공속 버프(자판기 칩 ②)를 받은 동안은 단계가 빨리 오른다 — 선딜 단축 (D-69).
	// ★Plan5(공기탄칩)★ ③ 칩 선딜 배율(SkillWindup — 0.7 이면 0.5 → 0.35초)을 곱한 뒤 공속 배율로 나눈다 (D-99).
	//   칩 · 버프가 없으면 둘 다 1.0 이라 ChargeInterval 그대로. GetChargeStage · UI 타이머가 이 값 하나를 쓴다 (T-105)
	const float WindupScale = FMath::Max(0.01f, GetUpgradedFloat(EDRUpgradeStat::SkillWindup, 1.f));
	EffectiveChargeInterval = FMath::Max(0.05f, ChargeInterval * WindupScale / FMath::Max(1.f, GetAttackSpeedMultiplier()));

	NotifyGauge(0);

	// 충전음 — 소유 클라는 바로, 다른 머신엔 캐릭터가 복제한다 (클라 · 서버 인스턴스 모두 부른다)
	if (ADRRobotVacuumCharacter* Vacuum = Cast<ADRRobotVacuumCharacter>(GetAvatarActorFromActorInfo()))
	{
		Vacuum->SetAttackChargingSound(true);
	}

	// 로컬 연출용 단계 상승 통지 타이머 (서버/클라 양쪽에서 돌지만 UI/SFX는 BP에서 소유 클라만 처리)
	World->GetTimerManager().SetTimer(ChargeUITimerHandle, this, &UDRVacuumAirShot::TickChargeUI, EffectiveChargeInterval, true);
}

void UDRVacuumAirShot::TickChargeUI()
{
	const int32 Stage = GetChargeStage();
	NotifyGauge(Stage);

	// 최대 단계 도달 시 더 이상 통지할 것이 없음
	if (Stages.Num() > 0 && Stage >= Stages.Num() - 1)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(ChargeUITimerHandle);
		}
	}
}

void UDRVacuumAirShot::NotifyGauge(int32 Stage)
{
	if (Stage == LastNotifiedStage) return;
	LastNotifiedStage = Stage;

	OnChargeStageChanged(Stage);

	// 스킬 아이콘 게이지(3칸) 갱신 — 충전은 시간 기반이라 소유 클라 인스턴스에서만 방송한다.
	// (서버 인스턴스까지 통지하면 RTT만큼 늦은 같은 값이 뒤따라와 UI가 되돌아 보임)
	// EndAbility 경유 리셋에서도 안전하도록 ActorInfo 를 직접 검사
	const FGameplayAbilityActorInfo* Info = GetCurrentActorInfo();
	if (!Info || !Info->OwnerActor.IsValid() || !Info->IsLocallyControlled()) return;

	if (UDRAbilitySystemComponent* DRASC = Cast<UDRAbilitySystemComponent>(Info->AbilitySystemComponent.Get()))
	{
		DRASC->NotifyVacuumAirShotGaugeChanged(Stage, GetMaxGauge());
	}
}

int32 UDRVacuumAirShot::GetChargeStage() const
{
	if (!bCharging || Stages.Num() == 0) return 0;
	const UWorld* World = GetWorld();
	if (!World) return 0;

	const double HoldTime = World->GetTimeSeconds() - ChargeStartTime;
	return FMath::Clamp(FMath::FloorToInt32(HoldTime / EffectiveChargeInterval), 0, Stages.Num() - 1);
}

void UDRVacuumAirShot::ReleaseAndFire()
{
	const int32 Stage = GetChargeStage();

	bCharging = false;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ChargeUITimerHandle);
	}

	// 발사음 — 소유 클라는 자기 단계로 바로, 다른 머신엔 서버 단계로 멀티캐스트 (충전음은 EndAbility 에서 끈다)
	if (ADRRobotVacuumCharacter* Vacuum = Cast<ADRRobotVacuumCharacter>(GetAvatarActorFromActorInfo()))
	{
		Vacuum->PlayAirShotSound(Stages.Num() > 0 && Stage == Stages.Num() - 1);
	}

	FireShot(Stage);   // 내부에서 HasAuthority 체크

	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UDRVacuumAirShot::FireShot(int32 Stage)
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar || !Avatar->HasAuthority()) return;
	if (Stages.Num() == 0) return;

	Stage = FMath::Clamp(Stage, 0, Stages.Num() - 1);
	const FVacuumShotStage& StageData = Stages[Stage];
	const bool bMaxStage = (Stage == Stages.Num() - 1);

	const FVector TargetLocation = CalculateTargetLocation();
	const FVector SocketLocation = ICombatInterface::Execute_GetCombatSocketLocation(Avatar, FireSocketTag);

	// 단계별 데미지 (Plan3 §6.1)
	// 단계별 피해량은 CDO 배열에 있어 Damage(FScalableFloat) 경로를 타지 않는다.
	// 스킬 피해량 칩이 조용히 무효가 되지 않도록 여기서 직접 보정한다. (Plan2.md 8.5)
	// ★Plan5(공기탄칩)★ ③ 단계 피해 = 0단계 + (그 단계 − 0단계) × 차지 증가 배율 — 0단계는 그대로 (D-100 · T-104)
	const float Growth = FMath::Max(0.f, GetUpgradedFloat(EDRUpgradeStat::SkillChargeGrowth, 1.f));
	const float StageDamage = Stages[0].Damage + (StageData.Damage - Stages[0].Damage) * Growth;
	// ★Plan5(공기탄칩)★ ① 아군에게도 피해 — 스폰 때 1회 해석해 발사체에 싣는다 (D-94). 0~2단계 탄도 아군을 맞힌다
	const bool bHitsAllies = UDRAbilitySystemLibrary::HasUpgradeFeature(
		GetAbilitySystemComponentFromActorInfo(), FDRGameplayTags::Get().Upgrade_Feature_Skill_AirShot_FriendlyFire);

	// ★피해 · 강화탄 · 아군 설정은 FinishSpawning 전에 (Configure)★ — 엔진은 FinishSpawning 안(BeginPlay 직후)에서
	//   스폰 순간 이미 겹친 대상의 오버랩을 처리한다. 판정 박스가 날 크기라 총구 옆 적이 스폰 순간부터 겹치는데,
	//   스폰 뒤에 넣으면 그 적은 단계 피해 · 강화탄 넉백 없이 GA 기본 피해로 맞는다
	ADRProjectile* Projectile = SpawnProjectileWithRotation(SocketLocation, (TargetLocation - SocketLocation).Rotation(),
		[&](ADRProjectile& Spawned)
		{
			Spawned.DamageEffectParams.BaseDamage = GetUpgradedFloat(EDRUpgradeStat::SkillDamage, StageDamage);
			if (bMaxStage)
			{
				Spawned.DamageEffectParams.KnockbackChance = 100.f;
				Spawned.DamageEffectParams.KnockbackForceMagnitude = EnhancedKnockbackForce;
				// 강화탄은 일반탄(GA 의 HitImpact)보다 한 등급 무겁게 맞는다
				Spawned.DamageEffectParams.HitImpact = EDRHitImpact::Heavy;
			}
			if (ADRVacuumAirProjectile* AirProjectile = Cast<ADRVacuumAirProjectile>(&Spawned))
			{
				AirProjectile->bHitsAllies = bHitsAllies;
				AirProjectile->bEnhanced = bMaxStage;
			}
		});
	if (!Projectile)
	{
		UE_LOG(LogDR, Warning, TEXT("[VacuumAirShot] 프로젝타일 스폰 실패 — ProjectileClass/Muzzle 소켓 설정 확인"));
		return;
	}

	// 단계별 탄속 — 스폰 순간 적에 맞아 이미 파괴됐으면 건너뛴다 (강화탄 몽타주 · 반동은 그대로)
	if (UProjectileMovementComponent* PM = IsValid(Projectile) ? Projectile->ProjectileMovement.Get() : nullptr)
	{
		PM->InitialSpeed = StageData.ProjectileSpeed;
		PM->MaxSpeed = StageData.ProjectileSpeed;
		PM->Velocity = Projectile->GetActorForwardVector() * StageData.ProjectileSpeed;
	}

	if (!bMaxStage) return;

	// ===== 최종 단계 (강화탄) =====

	// 강화 공격 몽타주 (fire-and-forget — 직후 EndAbility가 몽타주를 끊지 않도록 bStopWhenAbilityEnds=false, §13.5-③)
	// ★Plan5(공속칩)★ 재생 속도 = 공속 배율 — 버프를 받은 동안 후딜(강화탄 동작)도 짧아진다 (D-69). 버프가 없으면 1.0
	if (EnhancedAttackMontage)
	{
		UAbilityTask_PlayMontageAndWait* MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
			this, NAME_None, EnhancedAttackMontage, FMath::Max(1.f, GetAttackSpeedMultiplier()), NAME_None, /*bStopWhenAbilityEnds*/ false);
		if (MontageTask)
		{
			MontageTask->ReadyForActivation();
		}
	}
	else
	{
		UE_LOG(LogDR, Warning, TEXT("[VacuumAirShot] EnhancedAttackMontage 미지정 — 강화탄 애니 생략"));
	}

	// 시전자 후방 반동 — 발밑 사격 시 로켓 점프
	const FVector LaunchDir = (TargetLocation - SocketLocation).GetSafeNormal();
	FVector Recoil = -LaunchDir * RecoilImpulse;

	// 돌진 상태(지속 돌진 태그 또는 이속버프) → 수평 반동 제거, 상방 반동만 유지 (§10 결정사항)
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	const bool bDashing =
		(ASC && ASC->HasMatchingGameplayTag(FDRGameplayTags::Get().State_RobotVacuum_SustainedDash)) ||
		HasDashBuff();
	if (bDashing)
	{
		Recoil.X = 0.f;
		Recoil.Y = 0.f;
		Recoil.Z = FMath::Max(Recoil.Z, 0.f);
	}

	if (ACharacter* Character = Cast<ACharacter>(Avatar))
	{
		Character->LaunchCharacter(Recoil, false, false);
	}
}

bool UDRVacuumAirShot::HasDashBuff() const
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC) return false;

	FGameplayTagContainer BuffTagFilter;
	BuffTagFilter.AddTag(FDRGameplayTags::Get().Buff_RobotVacuum_DashSpeed);
	return ASC->GetActiveEffectsWithAllTags(BuffTagFilter).Num() > 0;
}

void UDRVacuumAirShot::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	// 취소 안전: 타이머 정리 (WaterPump 패턴)
	bCharging = false;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ChargeUITimerHandle);
	}

	// 발사/취소 공통: 스킬 아이콘 게이지 비우기 (LastNotifiedStage 가드로 중복 방송 없음)
	NotifyGauge(0);

	// 발사/취소 공통: 충전음 끄기
	if (ADRRobotVacuumCharacter* Vacuum = Cast<ADRRobotVacuumCharacter>(GetAvatarActorFromActorInfo()))
	{
		Vacuum->SetAttackChargingSound(false);
	}

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

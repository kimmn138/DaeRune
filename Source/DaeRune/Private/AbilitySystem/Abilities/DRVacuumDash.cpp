// Copyright DaeRune


#include "AbilitySystem/Abilities/DRVacuumDash.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/DRAbilitySystemComponent.h"
#include "AbilitySystem/DRAbilitySystemLibrary.h"
#include "AbilitySystem/DRAttributeSet.h"
#include "Character/DRRobotVacuumCharacter.h"
#include "DRGameplayTags.h"
#include "TimerManager.h"
#include "DaeRune/DRLogChannels.h"

void UDRVacuumDash::StartChargingGauge()
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	// 게이지/물/버프는 전부 서버 권한 — 클라 인스턴스는 로컬 연출(BP)만 수행
	if (!Avatar || !Avatar->HasAuthority()) return;

	ADRRobotVacuumCharacter* Vacuum = GetVacuum();
	if (!Vacuum)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	// 충돌 · 적 관통 델리게이트 수신 준비 (해제는 EndAbility)
	if (!bImpactBound)
	{
		Vacuum->OnDashImpact.AddDynamic(this, &UDRVacuumDash::HandleDashImpact);
		Vacuum->OnDashPassThrough.AddDynamic(this, &UDRVacuumDash::HandleDashPassThrough);
		bImpactBound = true;
	}

	Gauge = 0;
	bDashing = false;
	NotifyGauge();

	// ABP Dash_Charge 상태 전이용 복제 플래그 (§13.6)
	Vacuum->SetDashCharging(true);

	// ★Plan5(돌진칩)★ ③ 칸당 충전 시간 × 선딜 배율(SkillWindup — 0.7 이면 0.5 → 0.35초) (D-117).
	//   감쇠(DecayInterval)에는 곱하지 않는다 — 돌진 시간이 짧아진다 (T-129)
	const float WindupScale = FMath::Max(0.01f, GetUpgradedFloat(EDRUpgradeStat::SkillWindup, 1.f));
	const float EffectiveChargeInterval = FMath::Max(0.05f, ChargeInterval * WindupScale);
	GetWorld()->GetTimerManager().SetTimer(ChargeTimerHandle, this, &UDRVacuumDash::TickCharge, EffectiveChargeInterval, true);
}

void UDRVacuumDash::TickCharge()
{
	// 최대치면 대기 (추가 소모 없음)
	if (Gauge >= MaxGauge) return;

	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	const UDRAttributeSet* AttributeSet = ASC
		? Cast<UDRAttributeSet>(ASC->GetAttributeSet(UDRAttributeSet::StaticClass()))
		: nullptr;
	if (!AttributeSet) return;

	// 낼 수 없으면(물 부족분을 체력으로 내면 0 이하 · 피의 계약 칩이면 체력만으로 판정) 충전 일시 정지 —
	// 게이지는 유지하고 다음 틱에 다시 본다. 판정 규칙은 CheckCost · ExecCalc_WaterCost 와 같은 헬퍼다
	if (!UDRAbilitySystemLibrary::CanPayWaterCost(ASC, WaterPerGauge, AttributeSet->GetWater(), AttributeSet->GetHealth()))
	{
		return;
	}

	if (ChargeCostEffect)
	{
		FGameplayEffectSpecHandle SpecHandle =
			UDRAbilitySystemLibrary::CreateEffectSpec(ASC, ChargeCostEffect, GetAvatarActorFromActorInfo());
		UDRAbilitySystemLibrary::ApplyEffectSpecWithSetByCaller(
			ASC, SpecHandle, FDRGameplayTags::Get().Cost_Water, WaterPerGauge);
	}
	else
	{
		UE_LOG(LogDR, Warning, TEXT("UDRVacuumDash: ChargeCostEffect 미설정 — 물 소모 없이 충전됩니다."));
	}

	Gauge++;
	NotifyGauge();

	// 가득 찼다 — 놓을 때까지 충전음 대신 최대 충전음 (끄는 것은 SetDashCharging(false))
	if (Gauge >= MaxGauge)
	{
		if (ADRRobotVacuumCharacter* Vacuum = GetVacuum())
		{
			Vacuum->SetDashChargeFull(true);
		}
	}
}

void UDRVacuumDash::ReleaseGauge()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ChargeTimerHandle);
	}

	AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar || !Avatar->HasAuthority()) return;

	// 게이지 0 → 돌진 없음, 그냥 종료
	if (Gauge <= 0)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
		return;
	}

	ADRRobotVacuumCharacter* Vacuum = GetVacuum();
	if (!Vacuum)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	// 충전 종료 (ABP Dash_Charge 탈출)
	Vacuum->SetDashCharging(false);

	bDashing = true;
	ApplyBuffStacks(Gauge);
	Vacuum->SetDashCollisionEnabled(true);
	Vacuum->SetDashing(true);   // 돌진 이펙트

	// ★Plan5(돌진칩)★ ② 아군 통과 — 돌진하는 동안만. 실제 이동 무시는 캐릭터가 모든 머신에서 맞춘다 (D-115)
	if (UDRAbilitySystemLibrary::HasUpgradeFeature(
			GetAbilitySystemComponentFromActorInfo(), FDRGameplayTags::Get().Upgrade_Feature_Skill_Dash_PassAllies))
	{
		Vacuum->SetDashPassThroughAllies(true);
	}

	if (Gauge >= MaxGauge)
	{
		// 지속 돌진: 자동 전진(캐릭터 Tick) + 감쇠 없음. 종료는 지형 · 아군 충돌/브레이크/강제취소 —
		// 적은 관통하며 피해만 준다 (캐릭터 UpdateEnemyPassThrough → HandleDashPassThrough).
		// State.RobotVacuum.SustainedDash 태그도 캐릭터가 함께 부여 (공기탄 반동 예외 판정용)
		Vacuum->SetSustainedDash(true);
	}
	else
	{
		// 일반 돌진: 1초당 1칸 감쇠
		GetWorld()->GetTimerManager().SetTimer(DecayTimerHandle, this, &UDRVacuumDash::TickDecay, DecayInterval, true);
	}
}

void UDRVacuumDash::TickDecay()
{
	Gauge--;
	NotifyGauge();

	if (Gauge <= 0)
	{
		FinishDash(false, nullptr);
		return;
	}

	// 버프 스택 1 제거 → MoveSpeed 어트리뷰트 재계산 → 기존 OnMoveSpeedChanged 바인딩이 CMC 반영
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (ASC && SpeedBuffHandle.IsValid())
	{
		ASC->RemoveActiveGameplayEffect(SpeedBuffHandle, 1);
	}
}

void UDRVacuumDash::ApplyBuffStacks(int32 Stacks)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC) return;

	if (!SpeedBuffEffect)
	{
		UE_LOG(LogDR, Warning, TEXT("UDRVacuumDash: SpeedBuffEffect 미설정 — 이속 버프 없이 진행합니다."));
		return;
	}

	FGameplayEffectContextHandle ContextHandle = ASC->MakeEffectContext();
	ContextHandle.AddSourceObject(GetAvatarActorFromActorInfo());

	// ★Plan5(돌진칩)★ ③ 칸당 이속 = SpeedBonusPerGauge × SkillSpeedBonus (0.2 → 0.14). GE 는 SetByCaller · MultiplyAdditive · by Target 5 (D-118).
	//   ★모든 스펙에 넣는다★ — 빠지면 크기 0 → (0 − 1) × 스택 = 이속 0 이하 (T-121)
	if (Stacks <= 0) return;

	const float BonusPerGauge = FMath::Max(0.f, GetUpgradedFloat(EDRUpgradeStat::SkillSpeedBonus, SpeedBonusPerGauge));
	const FGameplayEffectSpecHandle SpecHandle = ASC->MakeOutgoingSpec(SpeedBuffEffect, GetAbilityLevel(), ContextHandle);
	if (SpecHandle.IsValid())
	{
		SpecHandle.Data->SetSetByCallerMagnitude(FDRGameplayTags::Get().Data_MoveSpeed_Mult, 1.f + BonusPerGauge);

		// 스펙 하나에 스택 수를 실어 한 번만 적용한다 — 칸마다 따로 적용하면 적용 · 복제 · 효과 이벤트가 칸 수만큼 났다.
		// (스택형 GE 는 기존 스택에 이 수만큼 더해지고 상한(5)에서 잘린다 — 반복 적용과 결과가 같다)
		SpecHandle.Data->SetStackCount(Stacks);
		SpeedBuffHandle = ASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
	}
}

void UDRVacuumDash::ClearAllBuff()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (ASC && SpeedBuffHandle.IsValid())
	{
		// StacksToRemove 기본값 -1 = 전량 제거
		ASC->RemoveActiveGameplayEffect(SpeedBuffHandle);
	}
	SpeedBuffHandle.Invalidate();
}

void UDRVacuumDash::HandleDashImpact(AActor* HitActor, const FHitResult& Hit)
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar || !Avatar->HasAuthority()) return;
	if (!bDashing) return;

	ADRRobotVacuumCharacter* Vacuum = GetVacuum();
	const bool bWasSustained = Vacuum && Vacuum->bSustainedDash;

	// ★Plan5(돌진칩)★ "지형" = Pawn 이 아닌 충돌 — OnCapsuleHit 의 분류와 같다 (사이트도 여기 든다 — D-112 · T-128)
	const bool bHitPawn = Cast<APawn>(HitActor) != nullptr;

	// 게이지는 FinishDash 가 0 으로 돌리기 전에 판정한다
	ApplyDashHitDamage(HitActor);

	// 충돌 이펙트 자리 — 캡슐이 실제로 닿은 점 · 그 면의 바깥 법선 (FinishDash 가 멀티캐스트로 보낸다)
	ImpactLocation = Hit.ImpactPoint;
	ImpactNormal = Hit.ImpactNormal;
	bHasImpactLocation = !Hit.ImpactNormal.IsNearlyZero();

	// ★Plan5(돌진칩)★ 자해 = 지속 돌진 + 지형 충돌만 (사용자 확정 — 적 · 아군 충돌은 자해 없음). 기본 50, 칩① ×2 (D-112 · D-114).
	//   자해량은 SetByCaller(Data.SelfDamage) — GE 에 값을 박지 않는다 (T-120)
	if (bWasSustained && !bHitPawn && SelfDamageEffect)
	{
		UAbilitySystemComponent* SelfASC = GetAbilitySystemComponentFromActorInfo();
		FGameplayEffectSpecHandle SpecHandle = UDRAbilitySystemLibrary::CreateEffectSpec(SelfASC, SelfDamageEffect, Avatar);
		UDRAbilitySystemLibrary::ApplyEffectSpecWithSetByCaller(SelfASC, SpecHandle, FDRGameplayTags::Get().Data_SelfDamage,
			FMath::Max(0.f, GetUpgradedFloat(EDRUpgradeStat::SkillSelfDamage, SustainedImpactSelfDamage)));
	}

	FinishDash(true, HitActor);
}

void UDRVacuumDash::HandleDashPassThrough(AActor* HitActor, const FHitResult& Hit)
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar || !Avatar->HasAuthority()) return;
	if (!bDashing) return;

	// 지속 돌진이 적을 관통했다 — 충돌했을 때와 같은 피해만 준다. 자해 · 충돌 연출 · 돌진 종료는 없다
	ApplyDashHitDamage(HitActor);
}

void UDRVacuumDash::ApplyDashHitDamage(AActor* HitActor)
{
	// 대상 데미지: 적 = G×10(칩 반영), 타 플레이어 = G×5. 지형(ASC 없음)은 대상 데미지 없음.
	if (!IsValid(HitActor) || !UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(HitActor)) return;

	const bool bEnemy = UDRAbilitySystemLibrary::IsNotFriend(GetAvatarActorFromActorInfo(), HitActor);
	// ★Plan5(돌진칩)★ ①② 적 충돌 피해만 SkillDamage 를 탄다 — 아군 충돌(칸당 5)은 그대로 (D-113 · T-127)
	const float DamagePerGauge = bEnemy
		? GetUpgradedFloat(EDRUpgradeStat::SkillDamage, EnemyDamagePerGauge)
		: PlayerDamagePerGauge;
	FDamageEffectParams Params = MakeDamageEffectParamsFromClassDefaults(HitActor);
	Params.BaseDamage = Gauge * DamagePerGauge;
	// ApplyDamageEffect 직접 호출 — 아군 필터에 걸리지 않음 (Plan3 §8.2)
	UDRAbilitySystemLibrary::ApplyDamageEffect(Params);
}

void UDRVacuumDash::OnBrakePressed()
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar || !Avatar->HasAuthority()) return;
	if (!bDashing) return;

	// 브레이크: 자기 데미지 없음, 게이지/버프 소멸
	if (ADRRobotVacuumCharacter* Vacuum = GetVacuum())
	{
		Vacuum->MulticastPlayDashBrakeSound();
	}
	FinishDash(false, nullptr);
}

void UDRVacuumDash::FinishDash(bool bFromImpact, AActor* HitActor)
{
	Gauge = 0;
	bDashing = false;
	NotifyGauge();

	ClearAllBuff();

	ADRRobotVacuumCharacter* Vacuum = GetVacuum();
	const bool bWasSustained = Vacuum && Vacuum->bSustainedDash;

	if (Vacuum)
	{
		Vacuum->SetSustainedDash(false);
		Vacuum->SetDashCollisionEnabled(false);
		Vacuum->SetDashing(false);
		Vacuum->SetDashPassThroughAllies(false);   // ★Plan5(돌진칩)★ ② (D-115)

		if (bFromImpact)
		{
			// 닿은 점을 못 받았으면(예외) 몸 앞 캡슐 끝
			FVector Location = ImpactLocation;
			FVector Normal = ImpactNormal;
			if (!bHasImpactLocation)
			{
				const FVector Forward = Vacuum->GetActorForwardVector();
				Location = Vacuum->GetActorLocation() + Forward * Vacuum->GetSimpleCollisionRadius();
				Normal = -Forward;
			}
			Vacuum->MulticastPlayDashImpact(Location, Normal);
		}
		bHasImpactLocation = false;
	}

	// 종료 연출 몽타주 (§13.5-④⑤): 충돌 = Crush(일반/지속 공통), S 브레이크(지속) = Stop, 자연 감쇠 = 없음.
	// 직후 EndAbility가 몽타주를 끊지 않도록 bStopWhenAbilityEnds=false (fire-and-forget)
	UAnimMontage* FinishMontage = bFromImpact ? DashCrushMontage.Get()
	                            : (bWasSustained ? DashStopMontage.Get() : nullptr);
	if (FinishMontage)
	{
		UAbilityTask_PlayMontageAndWait* MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
			this, NAME_None, FinishMontage, 1.f, NAME_None, /*bStopWhenAbilityEnds*/ false);
		if (MontageTask)
		{
			MontageTask->ReadyForActivation();
		}
	}

	// FP 미러 (Plan5 §5.2): 충돌 = Crush(일반/지속 공통), S 브레이크(지속) = Stop, 자연 감쇠 = 없음.
	// TP 선택 규칙(위 삼항식)과 동일한 조건 — FP 몽타주는 소유 클라 로컬 재생이므로 Client RPC로 통지
	if (Vacuum && (bFromImpact || bWasSustained))
	{
		Vacuum->ClientPlayDashEndFPMontage(bFromImpact);
	}

	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UDRVacuumDash::NotifyGauge()
{
	OnGaugeChanged(Gauge, MaxGauge);

	// 남의 화면 돌진 이펙트 세기 — 게이지는 소유 클라에만 가므로 캐릭터에 복제한다 (서버 인스턴스만)
	if (ADRRobotVacuumCharacter* Vacuum = GetVacuum(); Vacuum && Vacuum->HasAuthority())
	{
		Vacuum->SetDashStage(Gauge, MaxGauge);
	}

	if (UDRAbilitySystemComponent* DRASC = Cast<UDRAbilitySystemComponent>(GetAbilitySystemComponentFromActorInfo()))
	{
		DRASC->NotifyVacuumDashGaugeChanged(Gauge, MaxGauge);
	}
}

ADRRobotVacuumCharacter* UDRVacuumDash::GetVacuum() const
{
	return Cast<ADRRobotVacuumCharacter>(GetAvatarActorFromActorInfo());
}

void UDRVacuumDash::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	// 사망/스턴 강제 취소 대비 정리 보장 (WaterPump EndAbility 패턴)
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ChargeTimerHandle);
		World->GetTimerManager().ClearTimer(DecayTimerHandle);
	}

	ClearAllBuff();

	if (ADRRobotVacuumCharacter* Vacuum = GetVacuum())
	{
		if (Vacuum->HasAuthority())
		{
			Vacuum->SetDashCharging(false);
			Vacuum->SetSustainedDash(false);
			Vacuum->SetDashCollisionEnabled(false);
			Vacuum->SetDashing(false);
			Vacuum->SetDashPassThroughAllies(false);   // ★Plan5(돌진칩)★ ② 사망 · 스턴 · 강제 취소 경로에서도 (T-125)

			// 강제 취소 경로에서도 게이지 UI 리셋
			if (Gauge != 0)
			{
				Gauge = 0;
				NotifyGauge();
			}
		}

		if (bImpactBound)
		{
			Vacuum->OnDashImpact.RemoveDynamic(this, &UDRVacuumDash::HandleDashImpact);
			Vacuum->OnDashPassThrough.RemoveDynamic(this, &UDRVacuumDash::HandleDashPassThrough);
			bImpactBound = false;
		}
	}

	Gauge = 0;
	bDashing = false;

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

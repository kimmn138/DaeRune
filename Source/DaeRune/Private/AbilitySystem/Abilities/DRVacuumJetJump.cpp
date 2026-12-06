// Copyright DaeRune


#include "AbilitySystem/Abilities/DRVacuumJetJump.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/DRAbilitySystemLibrary.h"
#include "Character/DRRobotVacuumCharacter.h"
#include "Components/CapsuleComponent.h"
#include "DRGameplayTags.h"
#include "Engine/BlockingVolume.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Game/DRProgressionConfig.h"
#include "Interaction/CombatInterface.h"
#include "DaeRune/DRLogChannels.h"

namespace
{
	// 연출 자리를 보이는 바닥에서 못 찾았을 때 캡슐 아래 끝(이동 바닥 = 차단 볼륨 윗면)에서 띄우는 높이 (uu).
	// 로비처럼 바닥 메시에 충돌이 없는 곳은 보이는 바닥이 차단 볼륨보다 몇 uu 위라(로비 -9 대 -17) 그대로 두면 연출이 바닥 속에 묻혔다
	constexpr float EffectFloorFallbackLift = 8.f;
}

UDRVacuumJetJump::UDRVacuumJetJump()
{
	WaterCost = 30.f;
	// StartupInputTag(InputTag.Q), DamageType(Damage.Physical), DamageEffectClass(GE_Damage)는 BP에서 설정
	// (네이티브 태그는 CDO 생성 시점에 아직 등록 전이라 생성자에서 지정 불가)
}

bool UDRVacuumJetJump::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}

	// 공중 사용 횟수 제한 — AirJumpsUsed 는 서버 전용 값이므로 실제 차단은 서버 판정에서 이뤄짐 (Plan3 §7.1)
	// ★Plan5(물점프칩)★ 1회 고정 → GetMaxAirJumpsFor (칩③ +1) (D-107)
	if (const ADRRobotVacuumCharacter* Vacuum = Cast<ADRRobotVacuumCharacter>(ActorInfo->AvatarActor.Get()))
	{
		if (Vacuum->GetCharacterMovement()->IsFalling() && Vacuum->AirJumpsUsed >= GetMaxAirJumpsFor(ActorInfo))
		{
			return false;
		}
	}

	return true;
}

int32 UDRVacuumJetJump::GetMaxAirJumpsFor(const FGameplayAbilityActorInfo* ActorInfo) const
{
	const float Upgraded = GetUpgradeRuntimeFor(ActorInfo)
		.ApplySkill(GetUpgradeKeyTag(), EDRUpgradeStat::SkillAirUseCount, static_cast<float>(MaxAirJumps));
	return FMath::Max(0, FMath::RoundToInt(Upgraded));
}

void UDRVacuumJetJump::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	// 물 30 차감 (기존 ExecCalc_WaterCost 경로) — 실패 시 즉시 종료
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	AActor* Avatar = GetAvatarActorFromActorInfo();

	// 점프음 — 소유 클라는 바로, 다른 머신엔 서버가 멀티캐스트 (클라 · 서버 인스턴스 모두 여기를 지난다)
	if (ADRRobotVacuumCharacter* Vacuum = Cast<ADRRobotVacuumCharacter>(Avatar))
	{
		Vacuum->PlayJetJumpSound();
	}

	// 게임 로직은 서버 권한 전용, 연출은 GameplayCue로 전 클라 전파
	if (Avatar && Avatar->HasAuthority())
	{
		UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();

		// 연출 자리 · 바닥/공중 — 튀어 오르기(LaunchCharacter) 전에 정한다
		bool bEffectInAir = false;
		const ACharacter* AvatarCharacter = Cast<ACharacter>(Avatar);
		const FVector EffectOrigin = AvatarCharacter ? FindEffectOrigin(AvatarCharacter, bEffectInAir) : Avatar->GetActorLocation();

		// ★Plan5(물점프칩)★ ② 0.3초 무적 — 쓰는 순간부터. 물값은 위 CommitAbility 에서 이미 냈다 (D-108).
		//   여기서는 표식(State.Invulnerable)만 건다. 막는 건 기본 피해 관문(UDRAttributeSet)이다
		if (UDRAbilitySystemLibrary::HasUpgradeFeature(ASC, FDRGameplayTags::Get().Upgrade_Feature_Skill_JetJump_Guard))
		{
			const FDRJetJumpChipTuning& Tuning = UDRAbilitySystemLibrary::GetChipTuning(Avatar).JetJump;
			const FActiveGameplayEffectHandle Guard =
				UDRAbilitySystemLibrary::ApplyTimedTagEffect(Avatar, ASC, Tuning.GuardEffect, Tuning.GuardDuration);
			if (!Guard.IsValid())
			{
				UE_LOG(LogDR, Warning, TEXT("[JetJump] ChipTuning.JetJump.GuardEffect 미지정 — 칩②가 무적 없이 피해 0 만 남는다"));
			}
		}

		ADRRobotVacuumCharacter* Vacuum = Cast<ADRRobotVacuumCharacter>(Avatar);
		if (Vacuum)
		{
			// 공중 사용만 센다 → "지상 Q → 공중 Q × 한도" / "스페이스 점프 → 공중 Q × 한도"
			if (Vacuum->GetCharacterMovement()->IsFalling() && Vacuum->AirJumpsUsed < MAX_uint8)
			{
				++Vacuum->AirJumpsUsed;   // ★Plan5(물점프칩)★ bool → 횟수 (D-107)
			}
			// 애님 플래그 (Landed()에서 해제)
			Vacuum->SetJetJumping(true);

			// ★Plan5(물점프칩)★ ①③ 상승 높이 배율 — ★높이는 속도의 제곱에 비례★ 하므로 임펄스에는 √배율 (D-105 · T-109).
			//   0.7 → 임펄스 ×0.837 → 최고 높이 ×0.70. 칩이 없으면 1.0 이라 JumpImpulseZ 그대로
			const float HeightScale = FMath::Max(0.f, GetUpgradedFloat(EDRUpgradeStat::SkillLaunchHeight, 1.f));
			Vacuum->LaunchCharacter(FVector(0.f, 0.f, JumpImpulseZ * FMath::Sqrt(HeightScale)), false, true);
		}

		// ===== AoE 데미지: Z 무관 2D 반경 (Plan3 §7.1) =====
		// ★Plan5(물점프칩)★ 강판정 = Inner × SkillDamage / 약판정 = Outer × SkillDamage × SkillOuterDamage (D-104).
		//   ★GetUpgradedDamage() 를 쓰지 않는다★ — 그 기준인 GA Damage(스케일러블)는 이 스킬에서 0 이다 (T-118)
		const float FinalInner = GetUpgradedFloat(EDRUpgradeStat::SkillDamage, InnerDamage);
		const float FinalOuter = GetUpgradedFloat(EDRUpgradeStat::SkillOuterDamage,
			GetUpgradedFloat(EDRUpgradeStat::SkillDamage, OuterDamage));

		const FVector Origin = Avatar->GetActorLocation();

		// ★Plan5(물점프칩)★ ② 피해 0 이면 판정 자체를 건너뛴다 — 0 피해 GE 를 적에게 걸지 않는다 (D-109)
		if (FinalInner > 0.f || FinalOuter > 0.f)
		{
			TArray<AActor*> Candidates;
			// 구체 수집은 3D라 여유 반경으로 모은 뒤 2D 거리로 재판정
			UDRAbilitySystemLibrary::GetLiveObjectsWithinRadius(this, Candidates, { Avatar }, OuterRadius * 1.5f, Origin);

			for (AActor* Target : Candidates)
			{
				if (!IsValid(Target)) continue;
				if (!UDRAbilitySystemLibrary::IsNotFriend(Avatar, Target)) continue;   // 적만

				const float Dist2D = FVector::DistXY(Origin, Target->GetActorLocation());
				if (Dist2D > OuterRadius) continue;

				const float HitDamage = (Dist2D <= InnerRadius) ? FinalInner : FinalOuter;   // SeedProjectile 내/외 패턴
				if (HitDamage <= 0.f) continue;

				FDamageEffectParams Params = MakeDamageEffectParamsFromClassDefaults(Target);
				Params.BaseDamage = HitDamage;
				UDRAbilitySystemLibrary::ApplyDamageEffect(Params);
			}
		}

		// 연출 — 서버 Execute → ASC가 전 클라이언트에 리플리케이트. ②(피해 0)여도 그대로 (UDRGameplayCue_VacuumJetJump)
		if (ASC)
		{
			// ★예측 키 없이 보낸다★ — 이 어빌리티는 예측 실행이라 지금 서버의 ScopedPredictionKey 가 쓴 클라의 키다. 그 키를 단 큐는
			// 그 클라가 "이미 예측해 틀었다"며 건너뛰는데 클라는 큐를 틀지 않으므로, 쓴 사람 화면에만 연출이 안 보였다 (2026-12-06 2인 PIE)
			FScopedPredictionWindow NoPrediction(ASC, FPredictionKey(), false);
			FGameplayCueParameters CueParams;
			CueParams.Location = EffectOrigin;
			CueParams.Normal = FVector::UpVector;
			CueParams.RawMagnitude = OuterRadius;                       // 바람 파동이 피해 범위(바깥 반경)까지 퍼진다
			CueParams.NormalizedMagnitude = bEffectInAir ? 1.f : 0.f;   // 1 = 공중 사용 — 지면 먼지 대신 공중 바람 고리 · 사방 입자
			ASC->ExecuteGameplayCue(FDRGameplayTags::Get().GameplayCue_Skill_VacuumJetJump, CueParams);
		}
	}

	// 즉발 스킬 — 처리 후 바로 종료
	EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}

FVector UDRVacuumJetJump::FindEffectOrigin(const ACharacter* Character, bool& bOutInAir) const
{
	const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
	const FVector Feet = Character->GetActorLocation() - FVector(0.f, 0.f, Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.f);
	const UCharacterMovementComponent* Move = Character->GetCharacterMovement();
	const bool bFalling = Move && Move->IsFalling();

	// 발밑의 보이는 바닥 — 맵 메시는 단순 충돌이 없어 Camera 채널 복합 충돌로 찾고, 이동 차단 볼륨 · 캐릭터는 건너뛴다
	// (ADRProjectile 착탄 자리와 같은 방식 — 파동이 바닥에 묻히거나 뜨지 않게)
	if (UWorld* World = Character->GetWorld())
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(VacuumJetJumpFloor), true, Character);
		const FVector Start = Feet + FVector(0.f, 0.f, 40.f);
		const FVector End = Feet - FVector(0.f, 0.f, EffectGroundCheckDistance);
		FHitResult Hit;
		for (int32 Attempt = 0; Attempt < 4; ++Attempt)
		{
			if (!World->LineTraceSingleByChannel(Hit, Start, End, ECC_Camera, Params)) break;
			AActor* HitActor = Hit.GetActor();
			if (!Hit.bStartPenetrating && !(HitActor && (HitActor->IsA<ABlockingVolume>() || HitActor->Implements<UCombatInterface>())))
			{
				bOutInAir = false;
				return Hit.ImpactPoint;
			}
			if (!HitActor) break;
			Params.AddIgnoredActor(HitActor);
		}
	}

	// 가까이 보이는(충돌 있는) 바닥이 없다 — 걷는 중이면 발밑에서 바닥 연출, 떨어지는 중이면 공중 연출. 캡슐 아래 끝에서 조금 띄운다
	// (메시 아래 끝은 머신마다 달라 쓰지 않는다 — 내 청소기는 3인칭 메시가 숨어 애니메이션이 안 돌아 1.5, 서버가 본 남의 청소기는 -39)
	bOutInAir = bFalling;
	return Feet + FVector(0.f, 0.f, EffectFloorFallbackLift);
}

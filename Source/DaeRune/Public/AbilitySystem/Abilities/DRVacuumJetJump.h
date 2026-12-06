// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/DRDamageGameplayAbility.h"
#include "DRVacuumJetJump.generated.h"

class ACharacter;

/**
 * 로봇 청소기 1번 스킬: 더블 점프 (Q, Plan3 §7)
 * - 물 30 소모 즉발 점프 + 시전 지점 2D 반경 AoE 데미지 (Z 무시 — 높이 차이 있는 적도 수평거리로 적중)
 * - 지상 Q → 공중 Q, 공중 사용은 AirJumpsUsed 로 MaxAirJumps(칩 반영)회 제한 (착지 시 Landed()에서 리셋)
 * - 연출은 GameplayCue.Skill.VacuumJetJump (서버 Execute → 전 클라 재생). 서버가 자리 · 바닥/공중 · 파동 반경을 정해 큐로 보낸다
 *   (UDRGameplayCue_VacuumJetJump — 2026-12-06 원신 풍: 발밑 압축 → 터짐 · 피해 범위까지 퍼지는 얇은 바람 파동 · 바닥이면 지면 먼지, 공중이면 사방 입자)
 */
UCLASS()
class DAERUNE_API UDRVacuumJetJump : public UDRDamageGameplayAbility
{
	GENERATED_BODY()

public:
	UDRVacuumJetJump();

protected:
	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	// 점프 임펄스 (Z 오버라이드 — 낙하 중에도 일정한 점프)
	UPROPERTY(EditDefaultsOnly, Category = "JetJump")
	float JumpImpulseZ = 900.f;

	// 내부 반경 (최대 데미지)
	UPROPERTY(EditDefaultsOnly, Category = "JetJump")
	float InnerRadius = 200.f;

	UPROPERTY(EditDefaultsOnly, Category = "JetJump")
	float InnerDamage = 20.f;

	// 외부 반경 (감소 데미지)
	UPROPERTY(EditDefaultsOnly, Category = "JetJump")
	float OuterRadius = 400.f;

	UPROPERTY(EditDefaultsOnly, Category = "JetJump")
	float OuterDamage = 5.f;

	// ★Plan5(물점프칩)★ 공중 사용 가능 횟수 기본값 (칩③ SkillAirUseCount Flat +1 → 2). 착지하면 다시 채워진다
	UPROPERTY(EditDefaultsOnly, Category = "JetJump", meta = (ClampMin = "0"))
	int32 MaxAirJumps = 1;

	// ★Plan5(물점프칩)★ 칩이 반영된 공중 사용 가능 횟수.
	// ★CanActivateAbility 는 CDO 에서 불릴 수 있어 ActorInfo 를 직접 받는다★ — GetUpgradedInt 는 현재 ActorInfo 판이다 (Plan5 T-114)
	int32 GetMaxAirJumpsFor(const FGameplayAbilityActorInfo* ActorInfo) const;

	// 연출 — 떨어지는 중이어도 발밑 이 거리(uu) 안에 보이는 바닥이 있으면 바닥 연출(지면 먼지)로 본다 (점프 직후 · 턱에서 막 떨어질 때)
	UPROPERTY(EditDefaultsOnly, Category = "JetJump|VFX", meta = (ClampMin = "0"))
	float EffectGroundCheckDistance = 50.f;

private:
	// 연출 자리 (서버) — 바닥이면 발밑의 보이는 바닥, 공중이면 몸 아래 끝. bOutInAir = 공중 연출
	FVector FindEffectOrigin(const ACharacter* Character, bool& bOutInAir) const;
};

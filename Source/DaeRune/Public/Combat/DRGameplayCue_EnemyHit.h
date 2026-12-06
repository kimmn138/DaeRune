// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Sound/DRGameplayCue_Sound.h"
#include "DRAbilityTypes.h"
#include "DRGameplayCue_EnemyHit.generated.h"

class UCameraShakeBase;
class UNiagaraSystem;

/** 타격 등급(EDRHitImpact) 하나의 연출 값 */
USTRUCT(BlueprintType)
struct FDRHitImpactFeedback
{
	GENERATED_BODY()

	/** 맞은 자리에 띄우는 히트 스파크 (비우면 없음). 나이아가라 스프라이트는 컴포넌트 스케일을 안 따르니 크기는 등급마다 다른 에셋으로 */
	UPROPERTY(EditDefaultsOnly, Category = "Hit Feedback")
	TObjectPtr<UNiagaraSystem> Spark;

	/** 적 몸 번쩍임 세기 0~1 (0 = 번쩍이지 않음) */
	UPROPERTY(EditDefaultsOnly, Category = "Hit Feedback", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FlashStrength = 1.f;

	/** 때린 사람 화면에서만 — 내 1인칭 팔과 맞은 적의 애니를 멈추는 시간(초, 0 = 없음) */
	UPROPERTY(EditDefaultsOnly, Category = "Hit Feedback", meta = (ClampMin = "0.0", ClampMax = "0.2"))
	float HitStopDuration = 0.f;

	/** 때린 사람 화면에서만 — 카메라 흔들림 배율 (0 = 흔들지 않음) */
	UPROPERTY(EditDefaultsOnly, Category = "Hit Feedback", meta = (ClampMin = "0.0"))
	float ShakeScale = 0.f;
};

/**
 * 적이 피해를 입을 때마다 모든 머신에서 도는 공용 타격 연출 (GameplayCue.Enemy.Damage — GC_Enemy_Damage 의 부모).
 *
 *  - 모두에게: 적별 피격음(ADREnemy::HitSound, 비면 이 큐의 Sound) · 맞은 자리 히트 스파크 · 적 몸 번쩍임
 *  - 때린 사람 화면에서만(Instigator 가 이 머신의 로컬 폰): 히트스톱 · 카메라 흔들림 (UDRHitFeedbackSubsystem)
 *
 * 세기는 피해 어빌리티의 타격 등급(UDRDamageGameplayAbility::HitImpact)으로 정한다 — 등급별 값은 아래 네 칸.
 * 큐 파라미터는 서버(UDREnemyAttributeSet)가 MakeCueParameters 로 만든다:
 *   Location/Normal = 맞은 자리 근사(공격자 쪽 캡슐 면 — 폭발이면 폭발 쪽 면, 투사체면 실제로 닿은 점) · NormalizedMagnitude = 등급 · RawMagnitude = 최종 피해 · Instigator = 때린 폰
 *   SourceObject = 이 피해 고유의 맞은 자리 이펙트(UNiagaraSystem, FDamageEffectParams::HitVFX) — 있으면 등급 스파크 대신 띄운다
 */
UCLASS()
class DAERUNE_API UDRGameplayCue_EnemyHit : public UDRGameplayCue_Sound
{
	GENERATED_BODY()

public:
	UDRGameplayCue_EnemyHit();

	/**
	 * 서버: 맞은 자리 · 등급 · 최종 피해 · 때린 사람을 큐 파라미터에 싣는다.
	 * HitOrigin = 맞은 면을 고르는 기준점(폭발 위치, 없으면 공격자 눈) · HitVFX = 등급 스파크 대신 띄울 이펙트(없으면 nullptr)
	 * HitLocation = 실제로 맞은 점(투사체가 닿은 캡슐 · 히트박스 면) — 있으면 기준점 대신 이 점에서 몸 축 쪽으로 메시 몸통을 찾는다
	 */
	static FGameplayCueParameters MakeCueParameters(const AActor* Target, AActor* Attacker, float Damage, EDRHitImpact Impact,
		const FVector* HitOrigin = nullptr, UNiagaraSystem* HitVFX = nullptr, const FVector* HitLocation = nullptr);

	virtual bool OnExecute_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters) const override;

protected:
	/** 지속 피해(화상 · 출혈 등 — 어빌리티를 거치지 않는 피해) */
	UPROPERTY(EditDefaultsOnly, Category = "Hit Feedback|Impact")
	FDRHitImpactFeedback DotImpact;

	/** 빔 · 연사 (물대포 · 자판기 동전) */
	UPROPERTY(EditDefaultsOnly, Category = "Hit Feedback|Impact")
	FDRHitImpactFeedback LightImpact;

	/** 일반 타격 (할퀴기 · 휘두르기 · 공기탄 · 모자 · 잭팟 캡슐) */
	UPROPERTY(EditDefaultsOnly, Category = "Hit Feedback|Impact")
	FDRHitImpactFeedback NormalImpact;

	/** 폭발 · 강화탄 · 골드 캡슐 */
	UPROPERTY(EditDefaultsOnly, Category = "Hit Feedback|Impact")
	FDRHitImpactFeedback HeavyImpact;

	/** 번쩍임이 0 으로 사라지는 시간(초) */
	UPROPERTY(EditDefaultsOnly, Category = "Hit Feedback|Flash", meta = (ClampMin = "0.01"))
	float FlashDuration = 0.12f;

	UPROPERTY(EditDefaultsOnly, Category = "Hit Feedback|Camera")
	TSubclassOf<UCameraShakeBase> HitCameraShake;

	const FDRHitImpactFeedback& GetImpactFeedback(EDRHitImpact Impact) const;
};

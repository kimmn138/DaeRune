#pragma once

#include "GameplayEffectTypes.h"
#include "DRAbilityTypes.generated.h"

class UGameplayEffect;
class UNiagaraSystem;

/**
 * 맞은 적에게 보여 줄 타격 연출 세기 — 히트스톱 · 화면 흔들림 · 히트 스파크 (등급별 값은 UDRGameplayCue_EnemyHit · GC_Enemy_Damage).
 * 피해 어빌리티마다 고른다(UDRDamageGameplayAbility::HitImpact). ApplyDamageEffect 를 거치지 않는 피해(화상 · 출혈 같은 지속 피해)는 None.
 */
UENUM(BlueprintType)
enum class EDRHitImpact : uint8
{
	None,		// 지속 피해 — 약한 번쩍임만
	Light,		// 빔 · 연사 — 번쩍임 + 작은 스파크
	Normal,		// 일반 타격 — + 짧은 히트스톱 · 약한 흔들림
	Heavy		// 폭발 · 강화탄 — 더 길고 더 크게
};

// 데미지 이펙트 적용에 사용되는 구조체
USTRUCT(BlueprintType)
struct FDamageEffectParams
{
	GENERATED_BODY()

	FDamageEffectParams() {}

	UPROPERTY(BlueprintReadWrite)
	TObjectPtr<UObject> WorldContextObject = nullptr;

	UPROPERTY(BlueprintReadWrite)
	TSubclassOf<UGameplayEffect> DamageGameplayEffectClass = nullptr;

	UPROPERTY(BlueprintReadWrite)
	TObjectPtr<UAbilitySystemComponent> SourceAbilitySystemComponent;

	UPROPERTY(BlueprintReadWrite)
	TObjectPtr<UAbilitySystemComponent> TargetAbilitySystemComponent;

	UPROPERTY(BlueprintReadWrite)
	float BaseDamage = 0.f;

	UPROPERTY(BlueprintReadWrite)
	float AbilityLevel = 1.f;

	UPROPERTY(BlueprintReadWrite)
	FGameplayTag DamageType = FGameplayTag();

	UPROPERTY(BlueprintReadWrite)
	float DebuffChance = 0.f;

	UPROPERTY(BlueprintReadWrite)
	float DebuffDamage = 0.f;

	UPROPERTY(BlueprintReadWrite)
	float DebuffDuration = 0.f;

	UPROPERTY(BlueprintReadWrite)
	float DeathImpulseMagnitude = 0.f;

	UPROPERTY(BlueprintReadWrite)
	FVector DeathImpulse = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite)
	float KnockbackForceMagnitude = 0.f;

	UPROPERTY(BlueprintReadWrite)
	float KnockbackChance = 0.f;

	UPROPERTY(BlueprintReadWrite)
	FVector KnockbackForce = FVector::ZeroVector;

	// 소스 어빌리티의 AssetTags (튜토리얼 등에서 어빌리티 구분용)
	UPROPERTY(BlueprintReadWrite)
	FGameplayTagContainer SourceAbilityTags;

	// 맞은 적 타격 연출 세기 — MakeDamageEffectParamsFromClassDefaults 가 어빌리티의 HitImpact 를 넣는다
	UPROPERTY(BlueprintReadWrite)
	EDRHitImpact HitImpact = EDRHitImpact::Normal;

	/**
	 * 맞은 자리 이펙트 — 비우면 타격 등급의 공용 히트 스파크(GC_Enemy_Damage). 넣으면 스파크 대신 이 시스템을 띄운다(+X = 맞은 면 바깥).
	 * 번쩍임 · 히트스톱 · 흔들림 · 피격음은 등급대로 그대로 (씨앗 폭탄 = 가시 · 흙 파편 · 주황 섬광)
	 */
	UPROPERTY(BlueprintReadWrite)
	TObjectPtr<UNiagaraSystem> HitVFX = nullptr;

	// 맞은 면을 고르는 기준점 — 폭발처럼 공격자 몸이 아닌 곳에서 맞는 피해. bHasHitOrigin 이 false 면 공격자 눈 위치
	UPROPERTY(BlueprintReadWrite)
	FVector HitOrigin = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite)
	bool bHasHitOrigin = false;

	// 실제로 맞은 점 — 투사체처럼 닿은 곳을 아는 피해(캡슐 · 히트박스 면). 있으면 위의 기준점 대신 이 점에서 메시 몸통을 찾는다 (자판기 동전)
	UPROPERTY(BlueprintReadWrite)
	FVector HitLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite)
	bool bHasHitLocation = false;
};

// DaeRune 전용 확장된 GameplayEffectContext
USTRUCT(BlueprintType)
struct FDRGameplayEffectContext : public FGameplayEffectContext
{
	GENERATED_BODY()

public:
	/**
	 * 핸들이 담은 컨텍스트가 FDRGameplayEffectContext(또는 파생)일 때만 돌려준다.
	 * ★static_cast 로 바로 바꾸지 않는다★ — 엔진이 부모 타입 컨텍스트를 넘기는 경로가 있으면 범위 밖 메모리를 읽고 쓴다.
	 */
	static FDRGameplayEffectContext* FromHandle(const FGameplayEffectContextHandle& Handle)
	{
		FGameplayEffectContext* Base = const_cast<FGameplayEffectContext*>(Handle.Get());
		return (Base && Base->GetScriptStruct()->IsChildOf(StaticStruct()))
			? static_cast<FDRGameplayEffectContext*>(Base)
			: nullptr;
	}

	bool IsSuccessfulDebuff() const { return bIsSuccessfulDebuff; }
	float GetDebuffDamage() const { return DebuffDamage; }
	float GetDebuffDuration() const { return DebuffDuration; }
	const FGameplayTag& GetDamageType() const { return DamageType; }
	FVector GetDeathImpulse() const { return DeathImpulse; }
	FVector GetKnockbackForce() const { return KnockbackForce; }
	const FGameplayTagContainer& GetSourceAbilityTags() const { return SourceAbilityTags; }
	EDRHitImpact GetHitImpact() const { return HitImpact; }
	UNiagaraSystem* GetHitVFX() const { return HitVFX; }
	const FVector* GetHitOrigin() const { return bHasHitOrigin ? &HitOrigin : nullptr; }
	const FVector* GetHitLocation() const { return bHasHitLocation ? &HitLocation : nullptr; }

	void SetIsSuccessfulDebuff(bool bInIsDebuff) { bIsSuccessfulDebuff = bInIsDebuff; }
	void SetDebuffDamage(float InDamage) { DebuffDamage = InDamage; }
	void SetDebuffDuration(float InDuration) { DebuffDuration = InDuration; }
	void SetDamageType(const FGameplayTag& InDamageType) { DamageType = InDamageType; }
	void SetDeathImpulse(const FVector& InImpulse) { DeathImpulse = InImpulse; }
	void SetKnockbackForce(const FVector& InForce) { KnockbackForce = InForce; }
	void SetSourceAbilityTags(const FGameplayTagContainer& InTags) { SourceAbilityTags = InTags; }
	void SetHitImpact(EDRHitImpact InHitImpact) { HitImpact = InHitImpact; }
	void SetHitVFX(UNiagaraSystem* InHitVFX) { HitVFX = InHitVFX; }
	void SetHitOrigin(const FVector& InOrigin) { HitOrigin = InOrigin; bHasHitOrigin = true; }
	void SetHitLocation(const FVector& InLocation) { HitLocation = InLocation; bHasHitLocation = true; }

	// 언리얼 직렬화 시스템 연동
	/** Returns the actual struct used for serialization, subclasses must override this! */
	virtual UScriptStruct* GetScriptStruct() const override
	{
		return StaticStruct();
	}

	// 컨텍스트 깊은 복사
	/** Creates a copy of this context, used to duplicate for later modifications */
	virtual FDRGameplayEffectContext* Duplicate() const override
	{
		// ★반드시 자기 타입으로 만든다★ — 부모 타입으로 만들면 커스텀 필드가 잘려 나가고(슬라이싱)
		// 이후 FDR 로 캐스팅하는 쪽이 범위 밖을 읽는다 (TargetData 로 GE 적용 · 연결 GE 경로)
		FDRGameplayEffectContext* NewContext = new FDRGameplayEffectContext();
		*NewContext = *this;
		if (GetHitResult())
		{
			// Does a deep copy of the hit result
			NewContext->AddHitResult(*GetHitResult(), true);
		}
		return NewContext;
	}

	// 네트워크 직렬화
	/** Custom serialization, subclasses must override this */
	virtual bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess) override;

	UPROPERTY()
	bool bIsSuccessfulDebuff = false;

	UPROPERTY()
	float DebuffDamage = 0.f;

	UPROPERTY()
	float DebuffDuration = 0.f;

	UPROPERTY()
	FGameplayTag DamageType;

	UPROPERTY()
	FVector DeathImpulse = FVector::ZeroVector;

	UPROPERTY()
	FVector KnockbackForce = FVector::ZeroVector;

	UPROPERTY()
	FGameplayTagContainer SourceAbilityTags;

	// 맞은 적 타격 연출 세기 — ApplyDamageEffect 만 넣는다. 그 밖의 컨텍스트(지속 피해 등)는 None
	UPROPERTY()
	EDRHitImpact HitImpact = EDRHitImpact::None;

	// 맞은 자리 이펙트 · 맞은 면 기준점 · 실제로 맞은 점 (FDamageEffectParams 참고).
	// ★서버 전용 — NetSerialize 하지 않는다★: 서버의 UDREnemyAttributeSet 이 읽어 타격 큐 파라미터로 옮긴다
	UPROPERTY()
	TObjectPtr<UNiagaraSystem> HitVFX = nullptr;

	UPROPERTY()
	FVector HitOrigin = FVector::ZeroVector;

	UPROPERTY()
	bool bHasHitOrigin = false;

	UPROPERTY()
	FVector HitLocation = FVector::ZeroVector;

	UPROPERTY()
	bool bHasHitLocation = false;
};

// 네트워크 직렬화 및 복사 연산 지원을 위한 특성 정의
template<>
struct TStructOpsTypeTraits<FDRGameplayEffectContext> : public TStructOpsTypeTraitsBase2<FDRGameplayEffectContext>
{
	enum
	{
		WithNetSerializer = true,
		WithCopy = true
	};
};

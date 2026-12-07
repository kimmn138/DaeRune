// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Character/DRCharacterBase.h"
#include "Interaction/EnemyInterface.h"
#include "UI/WidgetController/DRAttributeChangedDelegate.h"
#include "AI/DRBlackboardKeys.h"
#include "DREnemy.generated.h"

class UBlackboardComponent;
class UDRBillboardWidgetComponent;
class UBehaviorTree;
class ADRAIController;
class UShapeComponent;
class UNiagaraSystem;
class UNiagaraComponent;
class UDecalComponent;
class USoundBase;
class UMaterialInterface;

// Blackboard 키 상수 (하드코딩 방지)

/**
 * 적 캐릭터 기본 클래스
 */
UCLASS()
class DAERUNE_API ADREnemy : public ADRCharacterBase, public IEnemyInterface
{
	GENERATED_BODY()
	
public:
	ADREnemy();
	virtual void Tick(float DeltaTime) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	// AI 컨트롤러에 의해 소유될 때 실행
	virtual void PossessedBy(AController* NewController) override;

	/** Combat Interface */
	virtual int32 GetPlayerLevel_Implementation() override;
	virtual void Die(const FVector& DeathImpulse) override;
	virtual void SetCombatTarget_Implementation(AActor* InCombatTarget) override;
	virtual AActor* GetCombatTarget_Implementation() const override;
	/** end Combat Interface */

	UBlackboardComponent* GetBlackboardComponent() const;

	// 현재 전투 대상
	UPROPERTY(BlueprintReadWrite, Category = "Combat")
	TObjectPtr<AActor> CombatTarget;

	// 체력 변화 이벤트 델리게이트
	UPROPERTY(BlueprintAssignable)
	FOnAttributeChangedSignature OnHealthChanged;

	UPROPERTY(BlueprintAssignable)
	FOnAttributeChangedSignature OnMaxHealthChanged;

	// 공격 실행 시 물 보상 감소 처리
	UFUNCTION(BlueprintCallable, Category = "Water System")
	void OnAttackExecuted();

	// 히트 리액션 태그 변화 콜백
	void HitReactTagChanged(const FGameplayTag CallbackTag, int32 NewCount);

	// 히트 리액션 상태 플래그
	UPROPERTY(BlueprintReadOnly, Category = "Combat")
	bool bHitReacting = false;

	// 어그로 상태
	UPROPERTY(BlueprintReadWrite, Replicated, Category = "Combat")
	bool bIsAggroed = false;

	// 히트 리액션 중 이동 속도
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat")
	float HitReactingMoveSpeed = 200.f;

	// 사망 후 생존 시간
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat")
	float LifeSpan = 2.f;

	// 넉백 상태 설정/해제
	UFUNCTION(BlueprintCallable, Category = "Combat")
	void SetKnockbackState(bool bInKnockback);

	// 넉백 시작 — MaxDuration 뒤 자동 해제 (다시 맞으면 타이머를 새로 건다)
	void BeginKnockback(float MaxDuration);

	// ===== 튜토리얼 더미 시스템 =====

	// 튜토리얼 샌드백 모드 (움직이지 않음, 공격 안 함, 무적)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tutorial")
	bool bIsTutorialDummy = false;

	// 튜토리얼 매니저 참조 (데미지 적중 보고용)
	UPROPERTY(BlueprintReadWrite, Category = "Tutorial")
	TWeakObjectPtr<AActor> TutorialManagerRef;

	// ===== 부품 시스템 추가 =====
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Part System")
	TObjectPtr<UStaticMeshComponent> PartMeshComponent;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_bCarriesPart, Category = "Part System")
	bool bCarriesPart = false;

	UPROPERTY(EditDefaultsOnly, Category = "Part System")
	TSubclassOf<AActor> PartActorClass;

	UPROPERTY(EditDefaultsOnly, Category = "Part System")
	float PartDropForce = 300.f;

	UFUNCTION(BlueprintCallable, Category = "Part System")
	bool DropPart();

	/**
	 * 부품을 놓을 바닥 — Ground(트레이스로 찾은 바닥)가 걸을 수 있는 바닥(내비메시)이면 거기,
	 * 아니면 몸 위치에서 가장 가까운 걸을 수 있는 바닥. 내비메시가 없으면 Ground 그대로
	 */
	FVector FindReachablePartDropGround(const FVector& Ground) const;

	// 트레이스 바닥이 "걸을 수 있는 바닥 위"인지 볼 때의 검색 범위 — 좁게(틈 옆 내비메시를 잡지 않게)
	UPROPERTY(EditDefaultsOnly, Category = "Part System")
	FVector PartDropNavExtent = FVector(30.f, 30.f, 60.f);

	// 아닐 때 몸 위치에서 걸을 수 있는 바닥을 찾는 범위
	UPROPERTY(EditDefaultsOnly, Category = "Part System")
	FVector PartDropNavSearchExtent = FVector(400.f, 400.f, 600.f);

	UFUNCTION(BlueprintPure, Category = "Part System")
	bool HasPart() const { return bCarriesPart && !bPartDropped; }

	// 서버 권위 setter — Phase1이 런타임에 부품 운반자 지정 시 호출
	UFUNCTION(BlueprintCallable, Category = "Part System")
	void SetCarriesPart(bool bNewCarriesPart);

	// 부품 운반자의 이동 속도 배율
	static constexpr float PartCarrierMoveSpeedRatio = 0.5f;

	/**
	 * 부품 운반자로 만든다 (서버 전용) — 등(PartSocket)의 부품 메시가 보이고, 죽으면 PartActorClass 를 떨어뜨리고, 이동 속도 베이스가 절반.
	 * 스테이지1 페이즈1(통로 그룹마다 하나)과 튜토리얼 구간 3이 같이 쓴다. InPartActorClass 가 비면 이 적의 PartActorClass 그대로.
	 * 이미 운반자면 아무것도 안 한다(감속이 겹치지 않게). 어트리뷰트 초기화(이 적의 BeginPlay) 뒤에 부를 것
	 */
	void BecomePartCarrier(TSubclassOf<AActor> InPartActorClass = nullptr);

	UFUNCTION()
	void OnRep_bCarriesPart();

	// 광폭화 시스템

	UPROPERTY(BlueprintReadWrite, Category = "Enemy|Phase")
	bool bIsPhase3Enemy = false;

	// 페이즈3 웨이브 외곽선 레벨 (0 = 외곽선 없음, 1~5 = 웨이브 레벨)
	// 스폰 시 한 번만 세팅되며 살아있는 동안 변하지 않음
	UFUNCTION(BlueprintCallable, Category = "Enemy|Phase")
	void SetWaveOutlineLevel(uint8 NewLevel);

	UPROPERTY(BlueprintReadOnly, Category = "Enemy|Combat")
	bool bIsEnraged = false;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Combat")
	float EnrageHealthThreshold = 0.2f; // 20%

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Combat")
	TSubclassOf<UGameplayEffect> EnrageMovementSpeedGE;

	// 광폭화 시 공격 속도 배율 (기본값: 0.5 = 2배 빠름)
	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Combat", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float EnrageAttackSpeedMultiplier = 0.5f;

	void TriggerEnrage();

	// ★Plan5(공기탄칩)★ 보스 여부(bIsBoss) 읽기 전용 — 공기탄칩② 흡착이 보스를 거른다 (Plan5 T-100)
	bool IsBoss() const { return bIsBoss; }

	/**
	 * 서버: 포효 오라(UDREliteRoar) 범위 표시를 켠다(Radius > 0, 오라 반경) / 끈다(0). 모든 머신이 발밑에 그린다 (RoarAuraRadius 복제).
	 * 오라가 시작할 때와 끝날 때(지속 시간 · 사망 · 취소) 어빌리티가 부른다
	 */
	UFUNCTION(BlueprintCallable, Category = "VFX|Roar")
	void SetRoarAuraRadius(float Radius);

	/**
	 * 공격 · 스킬 어빌리티가 도는 중인가 (그 어빌리티의 ActivationOwnedTags = Abilities.Attack / Skill1 / Skill2).
	 * 이 동안은 전투 대상을 따라 돌지 않는다 — 공격 방향은 시작할 때 정해지고, 옆으로 피하면 빗나간다.
	 */
	bool IsCommittedToAttack() const;

	/** 지금 전투 대상(블랙보드 TargetToFollow 등) 쪽으로 돌아도 되는가 — ADRAIController 가 기본 포커스를 걸지 정한다 */
	bool ShouldFaceCombatTarget() const;

	/** 맞을 때 소리 (UDRGameplayCue_EnemyHit). 비면 GC_Enemy_Damage 의 공용 피격음 */
	USoundBase* GetHitSound() const { return HitSound; }

	virtual void PreRegisterAllComponents() override;

	/** 죽는 순간 폭발(DeathBurstVFX) — 사망 처리 뒤에 붙인다. 아르마딜로 · 잠자리의 override 도 Super 로 여기를 지난다 */
	virtual void MulticastHandleDeath_Implementation(const FVector& DeathImpulse) override;

	/** 서버: 시체 수명이 끝나면 바로 지우지 않고 모두에게 "펑"(MulticastCorpsePoof)을 알린 뒤 CorpsePoofDuration 만큼 기다렸다가 지운다 */
	virtual void LifeSpanExpired() override;

protected:
	virtual void BeginPlay() override;
	virtual void InitAbilityActorInfo() override;
	virtual void InitializeDefaultAttributes() const override;
	virtual void StunTagChanged(const FGameplayTag CallbackTag, int32 NewCount) override;

	// ========== 도발 표시 (벨보이 시선 집중) ==========

	/**
	 * 도발당한 동안(Debuff.Taunted — GE_BellBoy_Taunted) 머리 위에 붙는 이펙트.
	 * 태그는 Minimal 복제로 모든 클라에 오므로 모두에게 보인다. 도발이 풀리거나 죽으면 꺼진다.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Taunt")
	TObjectPtr<UNiagaraSystem> TauntedVFX;

#if WITH_EDITOR
	// 에셋 기본값(예전 생성자 하드코딩 경로 → BP 기본값)이 비었는지 저장 · 데이터 검증 때 알린다
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

	/** 붙일 메시 소켓. 비우면 캡슐 꼭대기(+TauntedVFXHeightOffset) */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Taunt")
	FName TauntedVFXSocket = NAME_None;

	/** 캡슐 꼭대기(또는 소켓)에서 위로 띄우는 높이(uu, 캡슐 기준이면 액터 스케일을 따른다) */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Taunt")
	float TauntedVFXHeightOffset = 40.f;

	void TauntedTagChanged(const FGameplayTag CallbackTag, int32 NewCount);
	virtual void RefreshTagDrivenVFX() override;

	// ========== 엘리트 포효 (오라 범위 · 버프 받은 적 표시) ==========

	/**
	 * 포효 오라가 켜져 있는 동안 발밑에 그리는 범위 — M_DRFX_SoftDecal 인스턴스(MI_DRFX_SoftDecal_RoarAura).
	 * 고리가 오라 반경에 오게 크기를 맞추고, 켤 때 RoarAuraExpandTime 동안 가운데에서 퍼져 나간다. 포효하는 적(BP_ElteBear)에 지정
	 */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Roar")
	TObjectPtr<UMaterialInterface> RoarAuraDecalMaterial;

	/** 오라 경계에서 피어오르는 불티 (NS_DRFX_RoarAura, User AuraRadius) — 발밑에 붙는다 */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Roar")
	TObjectPtr<UNiagaraSystem> RoarAuraVFX;

	/** 범위 데칼 투영 깊이(위아래, uu) — 크면 주변 소품 옆면에 세로 줄로 번진다 */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Roar", meta = (ClampMin = "10.0"))
	float RoarAuraDecalDepth = 140.f;

	UPROPERTY(EditDefaultsOnly, Category = "VFX|Roar", meta = (ClampMin = "0.0"))
	float RoarAuraExpandTime = 0.6f;

	UPROPERTY(EditDefaultsOnly, Category = "VFX|Roar", meta = (ClampMin = "0.0"))
	float RoarAuraFadeOutTime = 0.6f;

	/**
	 * 다른 적의 포효 버프(Buff.Elite.Roar)를 받은 동안 몸에 붙는 표시 (NS_DRFX_RoarBuffed — 발밑 파동 · 위로 오르는 셰브론 · 불티).
	 * 태그는 Minimal 복제로 모든 클라에 온다. 몸 크기는 캡슐로 User BodyRadius · BodyHeight 에 넣는다. 모든 적이 받을 수 있어 기본값 = 생성자
	 */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Roar")
	TObjectPtr<UNiagaraSystem> RoarBuffedVFX;

	void RoarBuffTagChanged(const FGameplayTag CallbackTag, int32 NewCount);

	UPROPERTY(ReplicatedUsing = OnRep_RoarAuraRadius)
	float RoarAuraRadius = 0.f;

	UFUNCTION()
	void OnRep_RoarAuraRadius();

	/** 이 머신에서 오라 범위 표시를 RoarAuraRadius · bDead 에 맞춘다 */
	void UpdateRoarAuraVFX();

	// ========== 타격감 (공용 피격 큐 UDRGameplayCue_EnemyHit) ==========

	/** 이 적이 맞을 때 소리. 비면 GC_Enemy_Damage 의 공용 피격음(개 피격음) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sound")
	TObjectPtr<USoundBase> HitSound;

	/**
	 * 피격 번쩍임 오버레이 — 스폰할 때(컴포넌트 등록 전) 네이티브 스켈레탈 메시마다 건다. 켜고 끄기는 Custom Primitive Data 값으로만 한다
	 * (UDRHitFeedbackSubsystem). 기본값 = M_HitFlashOverlay(생성자). 비우면 이 적은 번쩍이지 않는다
	 */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Hit Flash")
	TObjectPtr<UMaterialInterface> HitFlashOverlayMaterial;

	/** 이 거리(uu)보다 멀면 오버레이를 그리지 않는다 — 적마다 메시를 한 번 더 그리는 비용을 먼 적에서 아낀다 */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Hit Flash", meta = (ClampMin = "0.0"))
	float HitFlashMaxDrawDistance = 6000.f;

	// ========== 처치 연출 (죽는 순간 폭발 · 시체 정리 · 물 보상 물방울) ==========
	// 기본값은 생성자(DRFX/Systems — DirectoriesToAlwaysCook). 비우면 그 연출만 빠진다

	/** 죽는 순간 몸 가운데서 터진다 (모두에게) */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Death")
	TObjectPtr<UNiagaraSystem> DeathBurstVFX;

	/** 시체 수명이 끝날 때 피어오르는 먼지 — 그동안 몸이 CorpsePoofDuration 에 걸쳐 작아지고 사라진다 */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Death")
	TObjectPtr<UNiagaraSystem> CorpsePoofVFX;

	UPROPERTY(EditDefaultsOnly, Category = "VFX|Death", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CorpsePoofDuration = 0.25f;

	/** 처치 물 보상을 받은 플레이어에게 날아가는 물방울 (머리 + 꼬리 점, 코드가 움직인다) */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Water Reward")
	TObjectPtr<UNiagaraSystem> WaterRewardOrbVFX;

	/** 물방울이 다른 플레이어 몸에 닿을 때 (내 화면으로 오는 물방울은 소리만 — 카메라 바로 앞이라) */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Water Reward")
	TObjectPtr<UNiagaraSystem> WaterRewardPopVFX;

	/** 받는 사람 하나당 물방울 수 (보스는 두 배) */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Water Reward", meta = (ClampMin = "1", ClampMax = "12"))
	int32 WaterRewardOrbCount = 4;

	// 적 하나에 한 번뿐이고 빠지면 연출이 통째로 없어져 Reliable
	UFUNCTION(NetMulticast, Reliable)
	void MulticastCorpsePoof();

	/** 서버 GrantWaterToPlayers 가 실제로 물을 준 플레이어들 — 각 머신이 이 적에서 그들에게 물방울을 날린다 */
	UFUNCTION(NetMulticast, Reliable)
	void MulticastPlayWaterReward(const TArray<APawn*>& Recipients);

	/** 몸 가운데 (메시 바운드 중심) — 이펙트 시작점 */
	FVector GetBodyCenter() const;

	// ========== 공중 사망 낙하 ==========

	/**
	 * 공중(넉백 · 띄우기 · 점프 공격)에서 죽으면 그 자리에 멈추지 않고 중력으로 떨어진다.
	 * 부모 사망 처리가 이동을 끄고 캡슐 충돌을 없애 공중에 떠 있던 것 — 바닥에 닿을 때까지 Falling + 캡슐은 WorldStatic(BlockingVolume)에만 막힌다.
	 * 따로 추락을 처리하는 잠자리(ADRFlyingEnemy)는 끈다
	 */
	bool bFallWhenKilledInAir = true;

	UFUNCTION()
	void OnDeathFallLanded(const FHitResult& Hit);

	// 액터 회전이 ControlRotation 을 따라잡는 보간 속도 (Tick 의 RInterpTo).
	// 기본값 10.0 은 기존 하드코딩 값과 동일하므로 기존 적의 동작은 변하지 않는다.
	// 두더지 보스처럼 "느리게 도는" 연출이 필요한 적만 BP 에서 낮춘다. (Plan7 §5.2)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat", meta = (ClampMin = "0.1"))
	float RotationInterpSpeed = 10.f;

	// 회전 속도 상한(도/초, 0 = 상한 없음). RInterpTo 는 남은 각도에 비례해 돌아 180° 를 돌 때 첫 프레임이
	// 초당 1800° 로 홱 꺾였다 — 큰 회전만 이 속도로 눌러 돌아서는 동작이 보이게 하고, 작은 보정은 그대로 둔다.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat", meta = (ClampMin = "0.0"))
	float MaxTurnRate = 720.f;

	// 한 프레임 회전이 이보다 작으면 SetActorRotation 을 건너뛴다(도) — 이미 목표를 보고 있는 적이 매 프레임 컴포넌트를 다시 옮기지 않게
	static constexpr float MinRotationStepDegrees = 0.01f;

	// AI 비헤이비어 트리
	UPROPERTY(EditAnywhere, Category = "AI")
	TObjectPtr<UBehaviorTree> BehaviorTree;

	// AI 컨트롤러 참조
	UPROPERTY()
	TObjectPtr<ADRAIController> DRAIController;

	// 공격당 물 보상 감소량 (음수값 — 밸런스 설정이 덮어쓴다). ClampMin 0 이면 에디터에서 만지는 순간 0 으로 잘렸다
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Water System", meta = (ClampMax = "0.0"))
	float WaterReductionPerAttack = -10.f;

	// 공격당 물 보상 감소 사용 여부 (밸런스 설정 WaterSystem.bReduceWaterRewardOnAttack)
	bool bReduceWaterRewardOnAttack = false;

	// 물 폭발 반경 (일반 적)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Water System", meta = (ClampMin = "100.0"))
	float WaterExplosionRadius = 500.f;

	// 보스 여부 (전체 맵 플레이어에게 물 지급)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Water System")
	bool bIsBoss = false;

	// 물 감소 이펙트 클래스
	UPROPERTY(EditDefaultsOnly, Category = "Water System")
	TSubclassOf<UGameplayEffect> WaterReductionEffectClass;

	// 물 지급 이펙트 클래스
	UPROPERTY(EditDefaultsOnly, Category = "Water System")
	TSubclassOf<UGameplayEffect> WaterGrantEffectClass;

	// ========== 벽 충돌 기절 시스템 추가 ==========

	// Hit 이벤트 핸들러
	UFUNCTION()
	void OnHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit);

	// 벽 스턴 적용 함수
	void ApplyWallStun();

	// 스턴 면역 종료
	void EndStunImmunity();

	// 넉백 상태 플래그
	UPROPERTY(BlueprintReadOnly, Category = "Combat|Wall Stun")
	bool bIsBeingKnockedBack = false;

	// 충돌 강도 임계값
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Wall Stun", meta = (ClampMin = "100.0", ClampMax = "2000.0"))
	float MinSpeedForStun = 50.f;

	// 스턴 지속 시간
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Wall Stun", meta = (ClampMin = "0.5", ClampMax = "5.0"))
	float WallStunDuration = 5.0f;

	// 스턴 면역 시간 (스턴 종료 후)
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Wall Stun", meta = (ClampMin = "0.0", ClampMax = "10.0"))
	float StunImmunityDuration = 5.0f;

	// 죽을 때 자동 발동되는 어빌리티들
	UPROPERTY(BlueprintReadOnly, Category = "Abilities")
	TArray<TSubclassOf<UGameplayAbility>> DeathAbilities;

	// Death Ability 활성화
	void ActivateDeathAbilities();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<UDRBillboardWidgetComponent> HealthBar;

	// ===== 히트박스 시스템 =====

	// BP에서 "Hitbox" 태그를 달아 추가한 커스텀 히트박스 컴포넌트 목록
	// BeginPlay에서 자동 수집됨. 비어있으면 기본 CapsuleComponent로 히트 판정
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Hitbox")
	TArray<TObjectPtr<UShapeComponent>> HitboxComponents;

	// 커스텀 히트박스 사용 여부 (HitboxComponents가 있으면 true)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Hitbox")
	bool bUseCustomHitbox = false;

private:
	// "Hitbox" 태그가 달린 컴포넌트를 자동 수집하고 콜리전을 설정
	void SetupHitboxComponents();
	// 물 보상 감소 처리
	void ReduceWaterReward();
	// 플레이어들에게 물 지급
	void GrantWaterToPlayers();

	// 공격 횟수 카운터 (물 보상 감소용)
	UPROPERTY()
	int32 AttackCount = 0;

	// 스턴 면역 상태
	bool bIsStunImmune = false;

	// 스턴 면역 타이머
	FTimerHandle StunImmunityTimerHandle;

	// 넉백 안전 해제 타이머
	FTimerHandle KnockbackEndTimerHandle;

	bool bPartDropped = false;

	// 서버: 시체 정리 "펑"을 이미 보냈다 — 다음 LifeSpanExpired 는 진짜로 지운다
	bool bCorpsePoofSent = false;

	// 이 머신에서 사망 폭발을 이미 띄웠다 (복제되는 bDead 와 상관없이 한 번만)
	bool bDeathBurstPlayed = false;

	// 도발 표시 이펙트 — 처음 걸릴 때 만들고 이후엔 켜고 끄기만 한다
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> TauntedVFXComponent;

	// 포효 버프 표시 — 도발 표시와 같이 처음 걸릴 때 만들고 켜고 끄기만 한다
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> RoarBuffedVFXComponent;

	// 포효 오라 범위 — 데칼은 끌 때 스스로 옅어지며 사라지게(SetFadeOut) 놓아 주고, 다시 켜면 새로 만든다
	UPROPERTY(Transient)
	TObjectPtr<UDecalComponent> RoarAuraDecal;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> RoarAuraVFXComponent;

protected:
	// 외곽선 레벨 (초기 복제만 — 스폰 시 고정)
	UPROPERTY(ReplicatedUsing = OnRep_WaveOutlineLevel)
	uint8 WaveOutlineLevel = 0;

	UFUNCTION()
	void OnRep_WaveOutlineLevel();

	// 메시에 Custom Depth Stencil 값을 적용 (포스트프로세스 외곽선용)
	// 서브클래스에서 추가 메시(예: Armadillo BallFormMesh)에도 적용하려면 오버라이드
	virtual void ApplyWaveOutline();
};

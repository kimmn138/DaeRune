// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DRBellBoyHatPickup.generated.h"

class UAbilitySystemComponent;
class UNiagaraComponent;
class USphereComponent;
class UStaticMeshComponent;

/**
 * ★Plan8(모자)★ 바닥에 떨어진 모자. LifeTime(10초) 뒤 사라진다.
 * 닿은 캐릭터는 적이든 아군이든 모자를 쓴다(모자가 없을 때만). 던진 벨보이 본인이면 2회 (Plan8 D-23).
 * 판정은 서버만, 액터는 복제된다(모든 화면에 보인다).
 * 외형(2026-11-26): 주울 수 있는 물건처럼 바닥에서 살짝 떠서 위아래로 흔들리며 천천히 돌고, 금색 반짝임(GlowVFX)이 떠오른다 —
 *   메시만 움직이는 연출이라 각 머신의 Tick 에서 하고 판정(PickupSphere)은 그대로다.
 *
 * ★Plan5(모자칩)★ 수명 · 2회 규칙은 "던진 벨보이의 모자칩"을 따른다 — ②면 모든 플레이어 2회, ③이면 수명 18초.
 * 모자 던지기가 떨군 것이든 기본 공격(가방칩②)이 떨군 것이든 같다 (Plan5 D-128 · D-134)
 */
UCLASS()
class DAERUNE_API ADRBellBoyHatPickup : public AActor
{
	GENERATED_BODY()

public:
	ADRBellBoyHatPickup();

	/**
	 * ★Plan5(가방칩 · 모자칩)★ 바닥 모자를 세우는 유일한 길 — 서버 전용 (Plan5 D-127).
	 * FromLocation 아래 바닥을 ★오브젝트 타입(WorldStatic/Dynamic)★ 으로 찾아(Plan8 T-17) GroundOffset 만큼 띄운다.
	 * 바닥 = Pawn 을 막는 첫 표면 — 다른 바닥 모자 · 트리거는 건너뛴다(모자 탑 방지). FromLocation 은 벽 밖이어야 한다
	 * (벽 안에서 쏘면 그 벽은 건너뛰고 벽 속 아래 바닥에 놓인다).
	 * Deferred 스폰 사이에 InitThrower 를 불러 칩 규칙(수명 · 2회)을 BeginPlay 전에 정한다 (Plan5 T-142).
	 * @param IgnoreActor 바닥 트레이스가 무시할 액터(던진 모자 자신 등). 없어도 된다 — 트레이스는 Pawn 을 안 본다
	 */
	static ADRBellBoyHatPickup* SpawnOnGround(UWorld* World, TSubclassOf<ADRBellBoyHatPickup> PickupClass,
		const FVector& FromLocation, float Yaw, AActor* InThrower, UAbilitySystemComponent* InThrowerASC,
		const AActor* IgnoreActor = nullptr, float GroundOffset = 5.f);

	/**
	 * 바닥 모자 자리를 정할 때 "표면"으로 칠 히트인가 — Pawn 을 막는 컴포넌트이고 시작부터 겹친 히트가 아니다.
	 * 오브젝트 타입 쿼리는 채널 응답을 안 봐서 다른 바닥 모자(PickupSphere) · 트리거 · 히트박스에도 맞는다 — 그것들을 거른다
	 */
	static bool IsSurfaceHit(const FHitResult& Hit);

	/**
	 * 스폰 직후(FinishSpawning 전) 부른다. 서버 전용 값이라 복제하지 않는다.
	 * ★Plan5(모자칩)★ 던진 벨보이의 칩 규칙(수명 · 2회)도 여기서 1회 해석해 둔다 (Plan5 D-128)
	 */
	void InitThrower(AActor* InThrower, UAbilitySystemComponent* InThrowerASC);

protected:
	virtual void BeginPlay() override;

	UFUNCTION()
	void OnPickupOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	// 이미 겹쳐 있던 대상 / 모자를 잃고 그 자리에 서 있는 대상을 위해 주기적으로 다시 본다 (Plan8 D-25)
	void RecheckOverlaps();
	void TryGiveTo(AActor* Candidate);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "BellBoy|Hat")
	TObjectPtr<USphereComponent> PickupSphere;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "BellBoy|Hat")
	TObjectPtr<UStaticMeshComponent> HatMesh;

	// 바닥 모자 반짝임 (NS_DRFX_HatGlow — 금색 별이 천천히 떠오른다)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "BellBoy|Hat")
	TObjectPtr<UNiagaraComponent> GlowVFX;

	// ---------- 떠서 도는 연출 ----------

	/** 바닥(픽업 위치)에서 모자 메시를 띄우는 높이 */
	UPROPERTY(EditDefaultsOnly, Category = "BellBoy|Hat|Hover", meta = (ClampMin = "0.0"))
	float HoverHeight = 40.f;

	/** 위아래 흔들림 폭 · 한 번 오르내리는 시간(초) */
	UPROPERTY(EditDefaultsOnly, Category = "BellBoy|Hat|Hover", meta = (ClampMin = "0.0"))
	float BobAmplitude = 6.f;

	UPROPERTY(EditDefaultsOnly, Category = "BellBoy|Hat|Hover", meta = (ClampMin = "0.1"))
	float BobPeriod = 2.f;

	/** 도는 속도 (도/초) */
	UPROPERTY(EditDefaultsOnly, Category = "BellBoy|Hat|Hover")
	float SpinSpeed = 90.f;

	/** 생긴 직후 바닥에서 떠오르는 시간(초) — 던진 모자가 멈춘 자리에서 툭 튀어 오르지 않게 */
	UPROPERTY(EditDefaultsOnly, Category = "BellBoy|Hat|Hover", meta = (ClampMin = "0.0"))
	float RiseTime = 0.35f;

	virtual void Tick(float DeltaSeconds) override;

	/** 바닥에 남아 있는 시간(초) */
	UPROPERTY(EditDefaultsOnly, Category = "BellBoy|Hat", meta = (ClampMin = "0.1"))
	float LifeTime = 10.f;

	UPROPERTY(EditDefaultsOnly, Category = "BellBoy|Hat", meta = (ClampMin = "0.05"))
	float RecheckInterval = 0.25f;

	/** 던진 벨보이 본인이 주웠을 때 막는 횟수 (★Plan5(모자칩)★ ②면 모든 플레이어) */
	UPROPERTY(EditDefaultsOnly, Category = "BellBoy|Hat", meta = (ClampMin = "1"))
	int32 ThrowerCharges = 2;

private:
	TWeakObjectPtr<AActor> Thrower;

	FVector HatMeshBaseLocation = FVector::ZeroVector;
	float HoverAge = 0.f;
	TWeakObjectPtr<UAbilitySystemComponent> ThrowerASC;
	FTimerHandle RecheckTimerHandle;
	bool bConsumed = false;

	// ★Plan5(모자칩)★ ③ 이 모자의 수명(초) — InitThrower 가 정한다. 음수면 LifeTime 그대로 (Plan5 D-128)
	float EffectiveLifeTime = -1.f;

	// ★Plan5(모자칩)★ ② 던진 벨보이가 칩②면 플레이어 전원이 ThrowerCharges 로 줍는다 (Plan5 D-134)
	bool bShareDoubleCharges = false;
};

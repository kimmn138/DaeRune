// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Actor/DRProjectile.h"
#include "DRBellBoyHatProjectile.generated.h"

class ADRBellBoyHatPickup;
class URotatingMovementComponent;
class UStaticMeshComponent;

/**
 * ★Plan8(모자)★ 날아가는 모자.
 * 부모(ADRProjectile)의 이동·수명·임팩트 연출을 그대로 쓰고 "무엇에 닿았나"만 다시 판정한다:
 *   자신·시체·트리거·다른 투사체 → 무시 / 적 → 피해 후 소멸 / 아군 → 모자(없으면) 또는 그 자리 픽업(있으면)
 *   / 폰을 막는 표면(벽·바닥·클렌저 사이트) → 그 자리 바닥에 픽업
 *
 * ★튕기고 미끄러진다 (2026-11-26)★ 벽 · 바닥(WorldStatic)과는 오버랩이 아니라 블록으로 부딪힌다 —
 *   벽에 맞으면 튕겨 나와 떨어지고, 바닥에 닿으면 살짝 튀며 미끄러지다 멈춘 자리에 바닥 모자가 생긴다.
 *   (예전엔 표면에 닿는 순간 바로 아래 바닥에 붙어 부자연스러웠다.) 처음 닿은 뒤 MaxSettleTime 이 지나도 안 멈추면 그 자리에 놓는다.
 *   WorldDynamic(클렌저 사이트 등)은 예전처럼 닿는 순간 픽업이다.
 *
 * ★Plan5(모자칩)★ 던진 벨보이의 칩을 서버 BeginPlay 에서 1회 해석한다 (Plan5 D-5):
 *   ① 아군에게 맞으면 피해(ChipTuning.Hat.AllyHitDamage)를 ★먼저★ 주고 모자를 씌운다 (D-133)
 *   ② 아군 직격 모자가 2회 (D-134) — 바닥 모자의 규칙은 픽업이 따로 해석한다 (D-128)
 */
UCLASS()
class DAERUNE_API ADRBellBoyHatProjectile : public ADRProjectile
{
	GENERATED_BODY()

public:
	ADRBellBoyHatProjectile();

protected:
	virtual void BeginPlay() override;

	virtual void OnSphereOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult) override;

	/** 날아가는 모자 외형 (충돌 없음). 회전은 SpinComponent 가 이 메시만 돌린다 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "BellBoy|Hat")
	TObjectPtr<UStaticMeshComponent> HatMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "BellBoy|Hat")
	TObjectPtr<URotatingMovementComponent> SpinComponent;

	/** 벽·바닥·모자 쓴 아군에 닿았을 때 생기는 픽업 */
	UPROPERTY(EditDefaultsOnly, Category = "BellBoy|Hat")
	TSubclassOf<ADRBellBoyHatPickup> PickupClass;

	/** 픽업을 바닥에서 얼마나 띄울지(uu) */
	UPROPERTY(EditDefaultsOnly, Category = "BellBoy|Hat")
	float PickupGroundOffset = 5.f;

	// ---------- 튕김 · 미끄러짐 ----------

	/** 표면에 닿았을 때 남는 속도 비율 (벽에서 튕겨 나오는 정도) */
	UPROPERTY(EditDefaultsOnly, Category = "BellBoy|Hat|Bounce", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Bounciness = 0.35f;

	/** 바닥을 미끄러질 때의 마찰 (클수록 빨리 선다) */
	UPROPERTY(EditDefaultsOnly, Category = "BellBoy|Hat|Bounce", meta = (ClampMin = "0.0"))
	float SlideFriction = 0.45f;

	/** 이 속도 아래로 튀면 멈춘 것으로 친다 → 그 자리에 바닥 모자 */
	UPROPERTY(EditDefaultsOnly, Category = "BellBoy|Hat|Bounce", meta = (ClampMin = "1.0"))
	float StopSpeed = 70.f;

	/** 처음 표면에 닿은 뒤의 중력 배율 — 날아갈 땐 0.35 로 떠 가지만 튕긴 뒤엔 제대로 떨어진다 */
	UPROPERTY(EditDefaultsOnly, Category = "BellBoy|Hat|Bounce", meta = (ClampMin = "0.0"))
	float GravityScaleAfterBounce = 1.2f;

	/** 처음 닿은 뒤 이 시간(초) 안에 멈추지 않으면 그 자리에 바닥 모자로 놓는다 */
	UPROPERTY(EditDefaultsOnly, Category = "BellBoy|Hat|Bounce", meta = (ClampMin = "0.1"))
	float MaxSettleTime = 2.f;

	virtual void LifeSpanExpired() override;

private:
	AActor* GetThrower() const;

	UFUNCTION()
	void HandleBounce(const FHitResult& ImpactResult, const FVector& ImpactVelocity);

	UFUNCTION()
	void HandleStop(const FHitResult& ImpactResult);

	// 멈췄거나(또는 너무 오래 굴렀거나) — 지금 자리 아래 바닥에 픽업 (서버)
	void SettleAsPickup();

	bool bTouchedSurface = false;
	FTimerHandle SettleTimerHandle;
	void HandleEnemyHit(AActor* Target);
	void DropAsPickup(const FVector& FromLocation);

	// 벽·바닥에 닿았을 때 바닥 모자를 찾기 시작할 자리 — 벽 볼륨 밖(스윕이 처음 닿은 구 중심 / 스폰부터 벽 안이면 던진 벨보이 쪽 벽 앞)
	FVector GetSurfaceDropLocation(bool bFromSweep, const FHitResult& SweepResult) const;

	// ★Plan5(모자칩)★ ① 아군에게 칩 피해 — 적 피해(SkillDamage 반영)가 아니라 ChipAllyHitDamage 를 기존 피해 경로로 (D-133)
	void ApplyAllyHitDamage(AActor* Ally);

	// 한 번만 처리 (캡슐·히트박스가 같은 프레임에 여러 번 겹친다)
	bool bResolved = false;

	// ★Plan5(모자칩)★ 칩 해석 캐시 — 서버 BeginPlay 에서 1회. DamageEffectParams 는 FinishSpawning 전에 들어와 있다
	bool bChipAllyHit = false;      // ① 아군 피해
	float ChipAllyHitDamage = 0.f;  // ① 피해량(기본값 22)
	int32 ChipAllyCharges = 1;      // ② 아군 직격 모자 횟수 — 칩②면 2
};

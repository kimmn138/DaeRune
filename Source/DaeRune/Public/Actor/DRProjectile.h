// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "DRAbilityTypes.h"
#include "GameFramework/Actor.h"
#include "DRProjectile.generated.h"

class UNiagaraSystem;
class USphereComponent;
class UProjectileMovementComponent;

/**
 * 기본 발사체 클래스
 */
UCLASS()
class DAERUNE_API ADRProjectile : public AActor
{
	GENERATED_BODY()
	
public:
	ADRProjectile();

	// 발사체 물리 이동 컴포넌트
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProjectileMovementComponent> ProjectileMovement;

	// 데미지 및 이펙트 파라미터
	UPROPERTY(BlueprintReadWrite, meta = (ExposeOnSpawn = true))
	FDamageEffectParams DamageEffectParams;

	// 유도 미사일용 타겟 컴포넌트
	UPROPERTY()
	TObjectPtr<USceneComponent> HomingTargetSceneComponent;

protected:
	virtual void BeginPlay() override;
	// 충돌/타격 시 이펙트 재생 및 정리
	virtual void OnHit();
	// 액터 파괴 시 사운드 정리
	virtual void Destroyed() override;

	// 충돌 감지 및 데미지 적용
	UFUNCTION()
	virtual void OnSphereOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	// 서버: Target 에게 이 발사체의 피해(넉백 확률 · 사망 임펄스 포함)를 건다.
	// ★팀 판정은 하지 않는다 — 호출부 책임★. 칩 지식은 없다(적 투사체와 공유 클래스) (Plan5(공기탄칩) D-94 · T-106)
	void ApplyImpactDamage(AActor* Target);

	// 적중 연출 한 번 — bImpactOnSurface 면 서버가 맞은 면을 찾아 모두에게 보내고(클라는 그걸 기다린다), 아니면 이 머신에서 OnHit.
	// 피해를 넣기 전에 부른다 (적이면 이펙트를 피해의 타격 큐에 싣는다). 파생 클래스의 아군 적중 분기도 이걸 쓴다
	void PlayImpact(AActor* HitActor, UPrimitiveComponent* HitComponent, const FHitResult* SweepHit);

	// 충돌 감지용 구체 컴포넌트
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<USphereComponent> Sphere;

	// 적중 여부 (파생 클래스에서도 쓰도록 protected)
	bool bHit = false;

private:
	// 자동 소멸 시간
	UPROPERTY(EditDefaultsOnly)
	float LifeSpan = 15.f;

	// 충돌 시 재생할 나이아가라 이펙트
	UPROPERTY(EditAnywhere)
	TObjectPtr<UNiagaraSystem> ImpactEffect;

	/**
	 * 착탄 이펙트를 맞은 면에 붙여 바깥(+X = 면 법선)을 향하게 띄운다 — 서버가 맞은 점 · 법선을 정해 모든 머신에 보낸다.
	 * 살아 있는 적에게 맞으면 그 피해의 적 타격 큐가 이 이펙트를 맞은 자리(각 머신의 메시 몸통)에 띄우고, 등급 히트 스파크는 뜨지 않는다.
	 * 끄면 예전처럼 서버는 발사체 위치, 클라는 파괴될 때 자기 위치에 회전 없이 띄운다 (자판기 동전 · 캡슐, 청소기 공기탄이 켠다)
	 */
	UPROPERTY(EditDefaultsOnly)
	bool bImpactOnSurface = false;

	// 충돌 시 재생할 사운드
	UPROPERTY(EditAnywhere)
	TObjectPtr<USoundBase> ImpactSound;

	// 비행 중 반복 재생할 사운드
	UPROPERTY(EditAnywhere)
	TObjectPtr<USoundBase> LoopingSound;

	// 반복 사운드 컴포넌트
	UPROPERTY()
	TObjectPtr<UAudioComponent> LoopingSoundComponent;

	// 서버: 맞은 면 착탄 — 맞은 점 · 법선을 찾고, 살아 있는 적이면 이펙트를 피해의 적 타격 큐로 넘긴 뒤 모두에게 알린다
	void HandleSurfaceImpact(AActor* HitActor, UPrimitiveComponent* HitComponent, const FHitResult* SweepHit);

	// 맞은 점 · 바깥 법선 — 이동 스윕이 처음 닿은 점(없으면 닿은 형상을 날아온 길로 거슬러 트레이스).
	// 맵이면 그 점 앞뒤의 보이는 면으로 옮긴다 (맵 메시는 충돌이 없고 이동 차단 볼륨이 감싼다)
	void FindImpactSurface(const AActor* HitActor, UPrimitiveComponent* HitComponent, const FHitResult* SweepHit,
		FVector& OutLocation, FVector& OutNormal) const;

	// 모두: 맞은 면 착탄 소리 · 이펙트. bSpawnEffect = false 면 이펙트는 적 타격 큐가 띄운다
	UFUNCTION(NetMulticast, Reliable)
	void MulticastSurfaceImpact(FVector_NetQuantize10 Location, FVector_NetQuantizeNormal Normal, bool bSpawnEffect);

	// 비행 중 반복 사운드 정리
	void StopLoopingSound();
};

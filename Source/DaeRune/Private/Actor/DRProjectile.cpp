// Copyright DaeRune


#include "Actor/DRProjectile.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "AbilitySystem/DRAbilitySystemLibrary.h"
#include "Character/DREnemy.h"
#include "DaeRune/DaeRune.h"
#include "Components/AudioComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/BlockingVolume.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Interaction/CombatInterface.h"
#include "Kismet/GameplayStatics.h"

namespace DRProjectileImpact
{
	// 스윕 접촉점이 없을 때(시작부터 겹침) 닿은 형상을 날아온 길로 거슬러 · 앞으로 찾는 거리
	constexpr float TraceBack = 200.f;
	constexpr float TraceAhead = 60.f;
	// 이동 차단 볼륨 면 앞뒤로 이 안에 보이는 면이 있으면 그 면에서 터진다 (물대포 착탄과 같은 값)
	constexpr float VisibleSurfaceTolerance = 40.f;
}

ADRProjectile::ADRProjectile()
{
	PrimaryActorTick.bCanEverTick = false;
	// 멀티플레이 동기화 활성화
	bReplicates = true;

	// 충돌 감지용 구체 컴포넌트 설정
	Sphere = CreateDefaultSubobject<USphereComponent>("Sphere");
	SetRootComponent(Sphere);
	Sphere->SetCollisionObjectType(ECC_Projectile);
	Sphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Sphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	Sphere->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap);
	Sphere->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Overlap);
	Sphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

	// 발사체 물리 이동 설정
	ProjectileMovement = CreateDefaultSubobject<UProjectileMovementComponent>("ProjectileMovement");
	ProjectileMovement->InitialSpeed = 550.f;
	ProjectileMovement->MaxSpeed = 550.f;
	ProjectileMovement->ProjectileGravityScale = 0.f;
}

void ADRProjectile::BeginPlay()
{
	Super::BeginPlay();
	
	// 자동 소멸 타이머 설정
	SetLifeSpan(LifeSpan);
	// 이동 동기화 활성화
	SetReplicateMovement(true);
	// 충돌 이벤트 바인딩
	Sphere->OnComponentBeginOverlap.AddDynamic(this, &ADRProjectile::OnSphereOverlap);

	// 비행 중 반복 사운드 재생
	LoopingSoundComponent = UGameplayStatics::SpawnSoundAttached(LoopingSound, GetRootComponent());
}

void ADRProjectile::OnHit()
{
	// 충돌 시 이펙트 및 사운드 재생
	if (UWorld* World = GetWorld())
	{
		UGameplayStatics::PlaySoundAtLocation(World, ImpactSound, GetActorLocation(), FRotator::ZeroRotator);
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, ImpactEffect, GetActorLocation());
	}
	StopLoopingSound();
	bHit = true;
}

void ADRProjectile::Destroyed()
{
	// 액터 파괴 시 사운드 리소스 정리
	StopLoopingSound();
	// 클라이언트에서 파괴될 때 이펙트 재생 (서버는 OnHit에서 처리됨).
	// 맞은 면 착탄은 서버가 보낸 것만 띄운다 (MulticastSurfaceImpact · 적 타격 큐) — 수명이 다해 사라질 때는 아무것도 없다
	if (!bHit && !HasAuthority() && !bImpactOnSurface) OnHit();
	Super::Destroyed();
}

void ADRProjectile::StopLoopingSound()
{
	if (LoopingSoundComponent)
	{
		LoopingSoundComponent->Stop();
		LoopingSoundComponent->DestroyComponent();
		LoopingSoundComponent = nullptr;
	}
}

void ADRProjectile::HandleSurfaceImpact(AActor* HitActor, UPrimitiveComponent* HitComponent, const FHitResult* SweepHit)
{
	FVector Location;
	FVector Normal;
	FindImpactSurface(HitActor, HitComponent, SweepHit, Location, Normal);

	// 살아 있는 적 — 이 피해의 적 타격 큐가 이펙트를 맞은 자리(각 머신의 메시 몸통)에 띄운다.
	// 캡슐이 몸보다 큰 적도 몸에 붙고, 등급 히트 스파크 대신이라 두 이펙트가 겹치지 않는다
	const bool bEnemyCue = ImpactEffect && IsValid(HitActor) && HitActor->IsA<ADREnemy>() && !ICombatInterface::Execute_IsDead(HitActor);
	if (bEnemyCue)
	{
		DamageEffectParams.HitVFX = ImpactEffect;
		DamageEffectParams.HitLocation = Location;
		DamageEffectParams.bHasHitLocation = true;
	}
	MulticastSurfaceImpact(Location, Normal, !bEnemyCue);
}

void ADRProjectile::FindImpactSurface(const AActor* HitActor, UPrimitiveComponent* HitComponent, const FHitResult* SweepHit,
	FVector& OutLocation, FVector& OutNormal) const
{
	const FVector Center = GetActorLocation();
	FVector Direction = GetVelocity().GetSafeNormal();
	if (Direction.IsNearlyZero())
	{
		Direction = GetActorForwardVector();
	}
	OutLocation = Center;
	OutNormal = -Direction;

	// ① 이동 스윕이 처음 닿은 점 — 이동이 끝난 자리(한 프레임에 30uu 넘게 파고든다)가 아니라 면 위
	FHitResult Hit;
	if (SweepHit && !SweepHit->bStartPenetrating && !SweepHit->ImpactNormal.IsNearlyZero())
	{
		OutLocation = SweepHit->ImpactPoint;
		OutNormal = SweepHit->ImpactNormal;
	}
	// ② 스윕이 없으면(손이 벽 속에서 쏴 시작부터 겹침) 닿은 형상을 날아온 길로 거슬러 트레이스
	else if (HitComponent && HitComponent->LineTraceComponent(Hit, Center - Direction * DRProjectileImpact::TraceBack,
		Center + Direction * DRProjectileImpact::TraceAhead, FCollisionQueryParams(SCENE_QUERY_STAT(DRProjectileImpact), false)))
	{
		OutLocation = Hit.ImpactPoint;
		OutNormal = Hit.ImpactNormal;
	}

	// ③ 맵 — 맵 메시는 충돌이 없고 이동 차단 볼륨이 감싼다. 볼륨 면 앞뒤 가까이에 보이는 면(Camera 채널 복잡 충돌)이 있으면
	//    그 면에서 터진다 (이펙트가 허공에 뜨거나 벽 속에 묻히지 않게). 캐릭터는 적 타격 큐가 메시 몸통에 붙인다
	UWorld* World = GetWorld();
	if (!World || (HitActor && HitActor->Implements<UCombatInterface>())) return;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(DRProjectileImpact), true, this);
	Params.AddIgnoredActor(GetOwner());
	const FVector Start = OutLocation + OutNormal * DRProjectileImpact::VisibleSurfaceTolerance;
	const FVector End = OutLocation - OutNormal * DRProjectileImpact::VisibleSurfaceTolerance;
	for (int32 Attempt = 0; Attempt < 4; ++Attempt)
	{
		if (!World->LineTraceSingleByChannel(Hit, Start, End, ECC_Camera, Params)) return;
		AActor* Actor = Hit.GetActor();
		if (!Hit.bStartPenetrating && !(Actor && (Actor->IsA<ABlockingVolume>() || Actor->Implements<UCombatInterface>())))
		{
			OutLocation = Hit.ImpactPoint;
			OutNormal = Hit.ImpactNormal;
			return;
		}
		if (!Actor) return;
		Params.AddIgnoredActor(Actor);
	}
}

void ADRProjectile::MulticastSurfaceImpact_Implementation(FVector_NetQuantize10 Location, FVector_NetQuantizeNormal Normal, bool bSpawnEffect)
{
	// 클라는 이 뒤 파괴될 때 다시 띄우지 않는다
	bHit = true;
	if (UWorld* World = GetWorld())
	{
		UGameplayStatics::PlaySoundAtLocation(World, ImpactSound, Location, FRotator::ZeroRotator);
		if (bSpawnEffect && ImpactEffect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, ImpactEffect, Location, FVector(Normal).Rotation(),
				FVector::OneVector, true, true, ENCPoolMethod::AutoRelease);
		}
	}
	StopLoopingSound();
}

void ADRProjectile::OnSphereOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	// 데미지 소스 검증
	if (DamageEffectParams.SourceAbilitySystemComponent == nullptr) return;
	AActor* SourceAvatarActor = DamageEffectParams.SourceAbilitySystemComponent->GetAvatarActor();
	if (!IsValid(SourceAvatarActor) || !IsValid(OtherActor)) return;
	// 자기 자신 무시
	if (SourceAvatarActor == OtherActor) return;
	// 아군 무시
	if (!UDRAbilitySystemLibrary::IsNotFriend(SourceAvatarActor, OtherActor)) return;
	// 이펙트 재생 — 맞은 면 착탄은 서버가 맞은 점을 정해 모두에게 보낸다 (피해를 넣기 전에: 적이면 이펙트를 피해의 타격 큐에 싣는다)
	if (!bHit)
	{
		PlayImpact(OtherActor, OtherComp, bFromSweep ? &SweepResult : nullptr);
	}

	// 서버에서만 데미지 처리
	if (HasAuthority())
	{
		ApplyImpactDamage(OtherActor);   // ★Plan5(공기탄칩)★ 피해 적용부를 뽑았다 — 동작 불변 (D-94)

		// 서버에서만 발사체 파괴
		Destroy();
	}
	// 클라이언트는 타격 플래그만 세운다
	else bHit = true;
}

void ADRProjectile::PlayImpact(AActor* HitActor, UPrimitiveComponent* HitComponent, const FHitResult* SweepHit)
{
	if (!bImpactOnSurface)
	{
		OnHit();
	}
	else if (HasAuthority())
	{
		HandleSurfaceImpact(HitActor, HitComponent, SweepHit);
	}
}

void ADRProjectile::ApplyImpactDamage(AActor* Target)
{
	// ★팀 판정은 하지 않는다 — 호출부 책임★ (적 투사체와 공유 클래스라 칩 지식은 두지 않는다)
	if (!HasAuthority() || !IsValid(Target)) return;

	if (UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Target))
	{
		// 사망 시 넉백 벡터 설정
		const FVector DeathImpulse = GetActorForwardVector() * DamageEffectParams.DeathImpulseMagnitude; 
		DamageEffectParams.DeathImpulse = DeathImpulse;
		// 넉백 확률 계산 및 적용
		const bool bKnockback = FMath::RandRange(1, 100) <= DamageEffectParams.KnockbackChance;   // 100 이면 항상, 0 이면 안 함
		if (bKnockback)
		{
			FRotator Rotation = GetActorRotation();
			// 위쪽으로 넉백
			Rotation.Pitch = 45.f;

			const FVector KnockbackDirection = Rotation.Vector();
			const FVector KnockbackForce = KnockbackDirection * DamageEffectParams.KnockbackForceMagnitude;
			DamageEffectParams.KnockbackForce = KnockbackForce;
		}

		// GAS를 통한 데미지 적용
		DamageEffectParams.TargetAbilitySystemComponent = TargetASC; 
		UDRAbilitySystemLibrary::ApplyDamageEffect(DamageEffectParams);
	}
}

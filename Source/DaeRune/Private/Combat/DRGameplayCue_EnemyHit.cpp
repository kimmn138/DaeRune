// Copyright DaeRune

#include "Combat/DRGameplayCue_EnemyHit.h"
#include "Character/DREnemy.h"
#include "Combat/DRHitCameraShake.h"
#include "Combat/DRHitFeedbackSubsystem.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"

namespace DRHitCue
{
	// 등급(0~3)을 NormalizedMagnitude(0~1)로 싣는다 — float 그대로 복제되니 받는 쪽이 반올림해 되돌린다
	float EncodeImpact(EDRHitImpact Impact)
	{
		return static_cast<float>(Impact) / 3.f;
	}

	EDRHitImpact DecodeImpact(float Value)
	{
		return static_cast<EDRHitImpact>(FMath::Clamp(FMath::RoundToInt(Value * 3.f), 0, 3));
	}

	/**
	 * 캡슐 축 위에서 From 높이에 맞춘 점 — 맞은 자리는 이 점에서 바깥쪽으로 잡는다.
	 * 머리 끝 · 발끝에 튀지 않게 축 길이의 60% 안으로 자른다
	 */
	FVector GetAxisPoint(const AActor* Target, const FVector& From, float& OutRadius)
	{
		const FVector Center = Target->GetActorLocation();
		float HalfHeight = 50.f;
		OutRadius = 40.f;
		if (const ACharacter* Character = Cast<ACharacter>(Target))
		{
			if (const UCapsuleComponent* Capsule = Character->GetCapsuleComponent())
			{
				OutRadius = Capsule->GetScaledCapsuleRadius();
				HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
			}
		}
		const float AxisHalf = FMath::Max(0.f, HalfHeight - OutRadius) * 0.6f;
		return Center + FVector(0.f, 0.f, FMath::Clamp(From.Z - Center.Z, -AxisHalf, AxisHalf));
	}

	/**
	 * 보이는 메시 몸통의 가운데 — 캡슐 축이 몸통과 어긋나는 적(공 모양 캡슐의 훈련 봇: 축 = 머리 윗면 높이)에서
	 * 폭발 쪽 면을 잡는 기준. 보이는 스켈레탈 메시가 없으면 액터 위치
	 */
	FVector GetBodyCenter(const AActor* Target)
	{
		FBox Box(ForceInit);
		Target->ForEachComponent<USkeletalMeshComponent>(false, [&Box](const USkeletalMeshComponent* Mesh)
		{
			if (Mesh && Mesh->IsVisible() && Mesh->GetSkeletalMeshAsset())
			{
				Box += Mesh->Bounds.GetBox();
			}
		});
		return Box.IsValid ? Box.GetCenter() : Target->GetActorLocation();
	}

	/**
	 * 서버가 준 근사점(캡슐 면)을 이 머신의 메시 몸통(물리 에셋)에 다시 붙인다.
	 * 캡슐이 몸보다 큰 적(곰 반지름 252)은 근사점이 허공에 뜨고, 머신마다 애니 자세도 다르다
	 */
	void SnapToMesh(const AActor* Target, FVector& InOutLocation, FVector& InOutNormal)
	{
		float Radius = 0.f;
		const FVector AxisPoint = GetAxisPoint(Target, InOutLocation, Radius);
		const FVector Start = InOutLocation + InOutNormal * 100.f;
		const FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(DRHitSpark), false);

		FHitResult Best;
		bool bFound = false;
		Target->ForEachComponent<USkeletalMeshComponent>(false, [&](USkeletalMeshComponent* Mesh)
		{
			// 숨은 폼(아르마딜로 공 · 기본 폼 중 안 보이는 쪽)은 건너뛴다. 충돌이 꺼진 메시는 맞지 않는다
			if (!Mesh || !Mesh->IsVisible()) return;

			FHitResult Hit;
			if (Mesh->LineTraceComponent(Hit, Start, AxisPoint, QueryParams) && (!bFound || Hit.Distance < Best.Distance))
			{
				Best = Hit;
				bFound = true;
			}
		});

		if (bFound)
		{
			InOutLocation = Best.ImpactPoint;
			InOutNormal = Best.ImpactNormal;
		}
	}
}

UDRGameplayCue_EnemyHit::UDRGameplayCue_EnemyHit()
{
	HitCameraShake = UDRHitCameraShake::StaticClass();

	// 기본값 — 스파크 에셋은 GC_Enemy_Damage 에서 넣는다
	DotImpact.FlashStrength = 0.35f;

	LightImpact.FlashStrength = 0.7f;

	NormalImpact.FlashStrength = 1.f;
	NormalImpact.HitStopDuration = 0.05f;
	NormalImpact.ShakeScale = 1.f;

	HeavyImpact.FlashStrength = 1.f;
	HeavyImpact.HitStopDuration = 0.09f;
	HeavyImpact.ShakeScale = 2.f;
}

FGameplayCueParameters UDRGameplayCue_EnemyHit::MakeCueParameters(const AActor* Target, AActor* Attacker, float Damage, EDRHitImpact Impact,
	const FVector* HitOrigin, UNiagaraSystem* HitVFX, const FVector* HitLocation)
{
	FGameplayCueParameters Params;
	Params.RawMagnitude = Damage;
	Params.NormalizedMagnitude = DRHitCue::EncodeImpact(Impact);
	// 때린 사람 — 그 사람 머신에서만 히트스톱 · 흔들림. 폰이 아니면(적끼리 · 장판) 어느 화면에서도 하지 않는다
	Params.Instigator = Attacker;
	// 이 피해 고유의 맞은 자리 이펙트 — 에셋이라 클라에서도 경로로 풀린다
	Params.SourceObject = HitVFX;
	if (!IsValid(Target)) return Params;

	// 공격자가 본 쪽 면 — 1인칭이면 눈 위치(조준선이 본 쪽)
	FVector AttackerFrom = Target->GetActorLocation() + Target->GetActorForwardVector() * 100.f;
	if (const APawn* AttackerPawn = Cast<APawn>(Attacker))
	{
		AttackerFrom = AttackerPawn->GetPawnViewLocation();
	}
	else if (IsValid(Attacker))
	{
		AttackerFrom = Attacker->GetActorLocation();
	}

	float Radius = 0.f;
	FVector AxisPoint = DRHitCue::GetAxisPoint(Target, AttackerFrom, Radius);
	FVector Direction = AttackerFrom - AxisPoint;
	Direction.Z *= 0.5f;   // 위아래보다 옆면 위주
	if (HitOrigin)
	{
		// 폭발 — 몸통 가운데 높이의 폭발 쪽 옆면. 바닥 폭발이 발밑이면 위아래 성분만 남아 배 밑에 붙으니 수평만 본다.
		// 캡슐 축이 아니라 메시 가운데를 쓴다 — 공 모양 캡슐(훈련 봇)은 축 높이가 머리 윗면이라 허공에 떴다.
		// 발밑 직격(수평 성분 없음)이면 위의 공격자 쪽 면을 쓴다
		const FVector BodyCenter = DRHitCue::GetBodyCenter(Target);
		const FVector BlastDirection = FVector(HitOrigin->X - BodyCenter.X, HitOrigin->Y - BodyCenter.Y, 0.f);
		if (BlastDirection.SizeSquared() > FMath::Square(Radius * 0.25f))
		{
			AxisPoint = BodyCenter;
			Direction = BlastDirection;
		}
	}
	if (!Direction.Normalize())
	{
		Direction = Target->GetActorForwardVector();   // 공격자가 몸 안(돌진 관통)이면 앞면
	}

	if (HitLocation)
	{
		// 투사체 — 실제로 닿은 점. 바깥 = 몸 축에서 그 점 쪽이라, 각 머신의 SnapToMesh 가 그 점을 지나 몸 축으로 들어가며
		// 메시 몸통을 찾는다(캡슐이 몸보다 큰 적도 닿은 쪽 몸에). 점이 축 위면(아주 가는 적) 위의 면을 쓴다
		float HitRadius = 0.f;
		FVector Outward = *HitLocation - DRHitCue::GetAxisPoint(Target, *HitLocation, HitRadius);
		if (Outward.Normalize())
		{
			Params.Location = *HitLocation;
			Params.Normal = Outward;
			return Params;
		}
	}

	Params.Location = AxisPoint + Direction * Radius;
	Params.Normal = Direction;
	return Params;
}

const FDRHitImpactFeedback& UDRGameplayCue_EnemyHit::GetImpactFeedback(EDRHitImpact Impact) const
{
	switch (Impact)
	{
	case EDRHitImpact::Light:	return LightImpact;
	case EDRHitImpact::Normal:	return NormalImpact;
	case EDRHitImpact::Heavy:	return HeavyImpact;
	default:					return DotImpact;
	}
}

bool UDRGameplayCue_EnemyHit::OnExecute_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters) const
{
	if (!IsValid(MyTarget)) return false;
	UWorld* World = MyTarget->GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return false;

	// ① 맞은 자리 — 서버 근사점을 이 머신의 메시 몸통에 붙인다 (예전 큐는 위치를 안 실어 액터 위치였다)
	FVector HitLocation = Parameters.Location.IsZero() ? MyTarget->GetActorLocation() : FVector(Parameters.Location);
	FVector HitNormal = Parameters.Normal.IsNearlyZero() ? MyTarget->GetActorForwardVector() : FVector(Parameters.Normal);
	if (!Parameters.Location.IsZero())
	{
		DRHitCue::SnapToMesh(MyTarget, HitLocation, HitNormal);
	}

	// ② 피격음 — 적마다 다르게. 비면 이 큐의 공용 피격음 (dr.HitFeedback 과 무관하게 예전처럼 늘 난다)
	USoundBase* HitSound = Sound;
	if (const ADREnemy* Enemy = Cast<ADREnemy>(MyTarget))
	{
		if (USoundBase* EnemySound = Enemy->GetHitSound())
		{
			HitSound = EnemySound;
		}
	}
	if (HitSound)
	{
		UGameplayStatics::PlaySoundAtLocation(MyTarget, HitSound, HitLocation);
	}

	if (!UDRHitFeedbackSubsystem::IsEnabled()) return false;

	const FDRHitImpactFeedback& Feedback = GetImpactFeedback(DRHitCue::DecodeImpact(Parameters.NormalizedMagnitude));

	// ③ 히트 스파크 — 바깥(때린 쪽)을 X 축으로. 피해 고유의 이펙트(SourceObject)가 있으면 등급 스파크 대신 그것
	UNiagaraSystem* Spark = const_cast<UNiagaraSystem*>(Cast<UNiagaraSystem>(Parameters.SourceObject.Get()));
	if (!Spark)
	{
		Spark = Feedback.Spark;
	}
	if (Spark)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Spark, HitLocation, HitNormal.Rotation(),
			FVector::OneVector, true, true, ENCPoolMethod::AutoRelease);
	}

	UDRHitFeedbackSubsystem* Subsystem = World->GetSubsystem<UDRHitFeedbackSubsystem>();
	if (!Subsystem) return false;

	// ④ 적 몸 번쩍임 — 모두에게
	Subsystem->PlayHitFlash(MyTarget, Feedback.FlashStrength, FlashDuration);

	// ⑤ 히트스톱 · 흔들림 — 때린 사람 머신에서만 (안에서 로컬 폰인지 본다)
	if (APawn* Attacker = Cast<APawn>(Parameters.Instigator.Get()))
	{
		Subsystem->PlayAttackerFeedback(Attacker, MyTarget, Feedback.HitStopDuration, HitCameraShake, Feedback.ShakeScale);
	}
	return false;
}

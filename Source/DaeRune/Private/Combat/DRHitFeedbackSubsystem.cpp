// Copyright DaeRune

#include "Combat/DRHitFeedbackSubsystem.h"
#include "Camera/CameraShakeBase.h"
#include "Camera/PlayerCameraManager.h"
#include "Character/DRCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarHitFeedback(
		TEXT("dr.HitFeedback"),
		1,
		TEXT("타격 연출(히트 스파크 · 적 번쩍임 · 히트스톱 · 카메라 흔들림). 0 = 끔(피격음은 그대로), 1 = 켬. 등급별 값은 GC_Enemy_Damage 에서 고친다"),
		ECVF_Default);

	TAutoConsoleVariable<float> CVarHitStopScale(
		TEXT("dr.HitFeedback.HitStopScale"),
		1.f,
		TEXT("히트스톱 길이 배율. 0 = 히트스톱 없음"),
		ECVF_Default);

	TAutoConsoleVariable<float> CVarShakeScale(
		TEXT("dr.HitFeedback.ShakeScale"),
		1.f,
		TEXT("적을 맞혔을 때 카메라 흔들림 세기 배율. 0 = 흔들지 않음"),
		ECVF_Default);
}

bool UDRHitFeedbackSubsystem::IsEnabled()
{
	return CVarHitFeedback.GetValueOnGameThread() != 0;
}

float UDRHitFeedbackSubsystem::FActiveFlash::GetValue(double Now) const
{
	const float Alpha = FMath::Clamp(static_cast<float>((Now - StartTime) / Duration), 0.f, 1.f);
	// 처음엔 확 밝고 빨리 꺼진다 (1 - t)²
	return Strength * FMath::Square(1.f - Alpha);
}

void UDRHitFeedbackSubsystem::PlayHitFlash(AActor* Target, float Strength, float Duration)
{
	if (!IsValid(Target) || Strength <= 0.f || !IsEnabled()) return;

	const double Now = GetNow();
	Target->ForEachComponent<USkeletalMeshComponent>(false, [&](USkeletalMeshComponent* Mesh)
	{
		// 오버레이가 없는 메시는 값을 넣어도 보이지 않는다
		if (!Mesh || !Mesh->GetOverlayMaterial()) return;

		float MeshStrength = Strength;
		FActiveFlash* Flash = ActiveFlashes.FindByPredicate(
			[Mesh](const FActiveFlash& Active) { return Active.Component.Get() == Mesh; });
		if (!Flash)
		{
			Flash = &ActiveFlashes.AddDefaulted_GetRef();
			Flash->Component = Mesh;
		}
		else
		{
			// 센 번쩍임이 남아 있는데 약한 것(지속 피해)이 오면 남은 밝기를 지킨다
			MeshStrength = FMath::Max(MeshStrength, Flash->GetValue(Now));
		}
		Flash->StartTime = Now;
		Flash->Strength = MeshStrength;
		Flash->Duration = FMath::Max(Duration, 0.01f);

		Mesh->SetCustomPrimitiveDataFloat(HitFlashDataIndex, MeshStrength);
	});
}

void UDRHitFeedbackSubsystem::PlayAttackerFeedback(APawn* Attacker, AActor* Victim, float HitStopDuration,
	TSubclassOf<UCameraShakeBase> ShakeClass, float ShakeScale)
{
	if (!IsValid(Attacker) || !Attacker->IsLocallyControlled() || !IsEnabled()) return;

	// ① 히트스톱 — 내 1인칭 팔과 맞은 적의 애니만 멈춘다
	const float StopDuration = HitStopDuration * FMath::Max(0.f, CVarHitStopScale.GetValueOnGameThread());
	if (StopDuration > 0.f)
	{
		const double EndTime = GetNow() + StopDuration;
		if (const ADRCharacter* DRAttacker = Cast<ADRCharacter>(Attacker))
		{
			FreezeMesh(DRAttacker->FirstPersonMesh, EndTime);
		}
		if (IsValid(Victim))
		{
			Victim->ForEachComponent<USkeletalMeshComponent>(false, [&](USkeletalMeshComponent* Mesh)
			{
				FreezeMesh(Mesh, EndTime);
			});
		}
	}

	// ② 카메라 흔들림 — 범위 공격은 마리 수만큼 큐가 오니 같은 프레임엔 가장 센 것만
	const float Scale = ShakeScale * FMath::Max(0.f, CVarShakeScale.GetValueOnGameThread());
	if (!ShakeClass || Scale <= 0.f) return;
	if (GFrameCounter == LastShakeFrame && Scale <= LastShakeScale) return;

	const APlayerController* PC = Cast<APlayerController>(Attacker->GetController());
	if (PC && PC->PlayerCameraManager)
	{
		PC->PlayerCameraManager->StartCameraShake(ShakeClass, Scale);
		LastShakeFrame = GFrameCounter;
		LastShakeScale = Scale;
	}
}

void UDRHitFeedbackSubsystem::FreezeMesh(USkeletalMeshComponent* Mesh, double EndTime)
{
	if (!IsValid(Mesh)) return;

	for (FFrozenMesh& Frozen : FrozenMeshes)
	{
		if (Frozen.Mesh.Get() == Mesh)
		{
			Frozen.EndTime = FMath::Max(Frozen.EndTime, EndTime);
			return;
		}
	}

	FFrozenMesh& Frozen = FrozenMeshes.AddDefaulted_GetRef();
	Frozen.Mesh = Mesh;
	Frozen.EndTime = EndTime;
	Frozen.SavedRate = Mesh->GlobalAnimRateScale;
	Mesh->GlobalAnimRateScale = 0.f;
}

void UDRHitFeedbackSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	const double Now = GetNow();

	for (int32 Index = ActiveFlashes.Num() - 1; Index >= 0; --Index)
	{
		const FActiveFlash& Flash = ActiveFlashes[Index];
		UPrimitiveComponent* Component = Flash.Component.Get();
		if (!Component)
		{
			ActiveFlashes.RemoveAtSwap(Index);
			continue;
		}

		Component->SetCustomPrimitiveDataFloat(HitFlashDataIndex, Flash.GetValue(Now));
		if (Now - Flash.StartTime >= Flash.Duration)
		{
			ActiveFlashes.RemoveAtSwap(Index);
		}
	}

	for (int32 Index = FrozenMeshes.Num() - 1; Index >= 0; --Index)
	{
		const FFrozenMesh& Frozen = FrozenMeshes[Index];
		USkeletalMeshComponent* Mesh = Frozen.Mesh.Get();
		if (!Mesh)
		{
			FrozenMeshes.RemoveAtSwap(Index);
			continue;
		}
		if (Now >= Frozen.EndTime)
		{
			Mesh->GlobalAnimRateScale = Frozen.SavedRate;
			FrozenMeshes.RemoveAtSwap(Index);
		}
	}
}

void UDRHitFeedbackSubsystem::Deinitialize()
{
	// 월드가 끝나는 중에 멈춰 둔 메시가 남지 않게 (PIE 종료 등)
	for (const FFrozenMesh& Frozen : FrozenMeshes)
	{
		if (USkeletalMeshComponent* Mesh = Frozen.Mesh.Get())
		{
			Mesh->GlobalAnimRateScale = Frozen.SavedRate;
		}
	}
	FrozenMeshes.Reset();
	ActiveFlashes.Reset();

	Super::Deinitialize();
}

bool UDRHitFeedbackSubsystem::IsTickable() const
{
	return ActiveFlashes.Num() > 0 || FrozenMeshes.Num() > 0;
}

TStatId UDRHitFeedbackSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDRHitFeedbackSubsystem, STATGROUP_Tickables);
}

bool UDRHitFeedbackSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

double UDRHitFeedbackSubsystem::GetNow() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetTimeSeconds() : 0.0;
}

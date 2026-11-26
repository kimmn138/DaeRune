// Copyright DaeRune

#include "Combat/DRHitFeedbackSubsystem.h"
#include "Camera/CameraShakeBase.h"
#include "Camera/PlayerCameraManager.h"
#include "Character/DRCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/DRSoundDataAsset.h"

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

void UDRHitFeedbackSubsystem::PlayCorpseShrink(AActor* Corpse, float Duration)
{
	if (!IsValid(Corpse)) return;

	const double Now = GetNow();
	Corpse->ForEachComponent<USkeletalMeshComponent>(false, [&](USkeletalMeshComponent* Mesh)
	{
		// 숨은 폼(아르마딜로 공)은 그대로 둔다
		if (!Mesh || !Mesh->IsVisible()) return;

		FShrinkingMesh& Shrink = ShrinkingMeshes.AddDefaulted_GetRef();
		Shrink.Component = Mesh;
		Shrink.StartScale = Mesh->GetRelativeScale3D();
		Shrink.StartTime = Now;
		Shrink.Duration = FMath::Max(Duration, 0.01f);
	});
}

void UDRHitFeedbackSubsystem::PlayWaterReward(const FVector& Source, APawn* Recipient, int32 Count,
	UNiagaraSystem* OrbVFX, UNiagaraSystem* PopVFX)
{
	if (!IsValid(Recipient) || !OrbVFX || Count <= 0) return;

	UWorld* World = GetWorld();
	const double Now = GetNow();
	const bool bLocalRecipient = Recipient->IsLocallyControlled();

	for (int32 Index = 0; Index < Count; ++Index)
	{
		// 몸 여기저기서 터져 나와 조금씩 어긋나게 출발한다
		const FVector Start = Source + FMath::VRand() * 15.f;
		// 위치는 Tick 이 옮긴다 — 다 오면 지우므로 자동 소멸 · 풀은 쓰지 않는다
		UNiagaraComponent* Orb = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, OrbVFX, Start,
			FRotator::ZeroRotator, FVector::OneVector, false, true, ENCPoolMethod::None);
		if (!Orb) continue;

		FWaterOrb& Data = WaterOrbs.AddDefaulted_GetRef();
		Data.Component = Orb;
		Data.Recipient = Recipient;
		Data.PopVFX = PopVFX;
		Data.Start = Start;
		const FVector Side = FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), 0.f).GetSafeNormal();
		Data.Bend = Side * FMath::FRandRange(60.f, 120.f) + FVector(0.f, 0.f, FMath::FRandRange(80.f, 160.f));
		Data.StartTime = Now + Index * 0.05 + FMath::FRandRange(0.f, 0.03f);
		Data.Duration = FMath::FRandRange(0.45f, 0.6f);
		Data.bPlaySoundOnArrive = bLocalRecipient && Index == 0;
	}
}

FVector UDRHitFeedbackSubsystem::GetWaterOrbTarget(const APawn* Recipient) const
{
	// 내 화면: 카메라 바로 앞까지 오면 물방울이 화면을 가린다 → 앞 120 · 왼쪽 95 · 아래 58 에서 사라진다
	// (시야각 90° 16:9 화면에서 HUD 물 게이지 자리 — 로비 PIE 에서 맞춤)
	if (Recipient->IsLocallyControlled())
	{
		const APlayerController* PC = Cast<APlayerController>(Recipient->GetController());
		if (PC && PC->PlayerCameraManager)
		{
			const FRotationMatrix View(PC->PlayerCameraManager->GetCameraRotation());
			return PC->PlayerCameraManager->GetCameraLocation()
				+ View.GetUnitAxis(EAxis::X) * 120.f
				- View.GetUnitAxis(EAxis::Y) * 95.f
				- View.GetUnitAxis(EAxis::Z) * 58.f;
		}
	}
	return Recipient->GetActorLocation() + FVector(0.f, 0.f, 20.f);
}

void UDRHitFeedbackSubsystem::TickWaterOrbs(double Now)
{
	for (int32 Index = WaterOrbs.Num() - 1; Index >= 0; --Index)
	{
		const FWaterOrb& Orb = WaterOrbs[Index];
		UNiagaraComponent* Component = Orb.Component.Get();
		APawn* Recipient = Orb.Recipient.Get();
		if (!Component || !IsValid(Recipient))
		{
			if (Component) Component->DestroyComponent();
			WaterOrbs.RemoveAtSwap(Index);
			continue;
		}

		const float Alpha = static_cast<float>((Now - Orb.StartTime) / Orb.Duration);
		if (Alpha < 0.f) continue;   // 아직 출발 전 — 몸 근처에서 기다린다

		// 2차 베지어(출발 → 위로 휜 조절점 → 받는 사람). smoothstep 이라 천천히 떠올랐다가 빨려 든다
		const FVector Target = GetWaterOrbTarget(Recipient);
		const float U = FMath::Clamp(Alpha, 0.f, 1.f);
		const float Eased = U * U * (3.f - 2.f * U);
		const float Inv = 1.f - Eased;
		const FVector Control = Orb.Start + Orb.Bend;
		Component->SetWorldLocation(Inv * Inv * Orb.Start + 2.f * Inv * Eased * Control + Eased * Eased * Target);

		if (Alpha < 1.f) continue;

		if (Recipient->IsLocallyControlled())
		{
			// 내 몫: 소리만 (팝 이펙트는 카메라 바로 앞이라 화면을 가린다)
			if (Orb.bPlaySoundOnArrive)
			{
				UDRSoundDataAsset::Play2D(Recipient, &UDRSoundDataAsset::WaterGainSound);
			}
		}
		else if (UNiagaraSystem* Pop = Orb.PopVFX.Get())
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Pop, Target, FRotator::ZeroRotator,
				FVector::OneVector, true, true, ENCPoolMethod::AutoRelease);
		}
		Component->DestroyComponent();
		WaterOrbs.RemoveAtSwap(Index);
	}
}

float UDRHitFeedbackSubsystem::FLimbGlow::GetValue(double Now) const
{
	const float Elapsed = static_cast<float>(Now - StartTime);
	if (bStopping)
	{
		return FadeOutTime > 0.f ? StartValue * FMath::Max(0.f, 1.f - Elapsed / FadeOutTime) : 0.f;
	}
	const float Alpha = FadeInTime > 0.f ? FMath::Clamp(Elapsed / FadeInTime, 0.f, 1.f) : 1.f;
	// 부드럽게 차오른다 (smoothstep)
	return FMath::Lerp(StartValue, Strength, Alpha * Alpha * (3.f - 2.f * Alpha));
}

void UDRHitFeedbackSubsystem::FLimbGlow::BeginStop(double Now)
{
	if (bStopping) return;
	StartValue = GetValue(Now);
	StartTime = Now;
	bStopping = true;
}

void UDRHitFeedbackSubsystem::PlayLimbGlow(USkeletalMeshComponent* Mesh, FName Bone, const FVector& BoneOffset, float Radius,
	float Strength, float FadeInTime, float FadeOutTime, float MaxDuration)
{
	// 오버레이가 없는 메시는 값을 넣어도 보이지 않는다
	if (!IsValid(Mesh) || !Mesh->GetOverlayMaterial() || Bone.IsNone() || Strength <= 0.f) return;

	const double Now = GetNow();

	// 같은 본 → 그 칸을 이어 쓴다. 아니면 빈 칸 → 꺼지는 중인 칸 → 가장 오래된 칸
	FLimbGlow* Glow = nullptr;
	FLimbGlow* SlotUsers[2] = { nullptr, nullptr };
	for (FLimbGlow& Active : LimbGlows)
	{
		if (Active.Mesh.Get() != Mesh) continue;
		SlotUsers[Active.Slot] = &Active;
		if (Active.Bone == Bone) Glow = &Active;
	}
	float StartValue = 0.f;
	if (Glow)
	{
		StartValue = Glow->GetValue(Now);
	}
	else
	{
		int32 Slot = !SlotUsers[0] ? 0 : !SlotUsers[1] ? 1 : -1;
		if (Slot < 0)
		{
			if (SlotUsers[0]->bStopping != SlotUsers[1]->bStopping)
			{
				Slot = SlotUsers[0]->bStopping ? 0 : 1;
			}
			else
			{
				Slot = SlotUsers[0]->StartTime <= SlotUsers[1]->StartTime ? 0 : 1;
			}
			Glow = SlotUsers[Slot];
		}
		else
		{
			Glow = &LimbGlows.AddDefaulted_GetRef();
		}
		Glow->Mesh = Mesh;
		Glow->Bone = Bone;
		Glow->Slot = Slot;
	}

	Glow->BoneOffset = BoneOffset;
	Glow->Radius = FMath::Max(Radius, 1.f);
	Glow->Strength = Strength;
	Glow->FadeInTime = FadeInTime;
	Glow->FadeOutTime = FadeOutTime;
	Glow->StartTime = Now;
	Glow->AutoStopTime = Now + FMath::Max(MaxDuration, 0.f);
	Glow->StartValue = StartValue;
	Glow->bStopping = false;

	Mesh->SetCustomPrimitiveDataFloat(LimbGlowDataIndex + 2 + Glow->Slot, Glow->Radius);
}

void UDRHitFeedbackSubsystem::StopLimbGlow(USkeletalMeshComponent* Mesh, FName Bone)
{
	if (FLimbGlow* Glow = LimbGlows.FindByPredicate(
		[Mesh, Bone](const FLimbGlow& Active) { return Active.Mesh.Get() == Mesh && Active.Bone == Bone; }))
	{
		Glow->BeginStop(GetNow());
	}
}

void UDRHitFeedbackSubsystem::TickLimbGlows(double Now)
{
	for (int32 Index = LimbGlows.Num() - 1; Index >= 0; --Index)
	{
		FLimbGlow& Glow = LimbGlows[Index];
		USkeletalMeshComponent* Mesh = Glow.Mesh.Get();
		if (!Mesh)
		{
			LimbGlows.RemoveAtSwap(Index);
			continue;
		}

		if (!Glow.bStopping && Now >= Glow.AutoStopTime)
		{
			Glow.BeginStop(Now);
		}

		const float Value = Glow.GetValue(Now);
		Mesh->SetCustomPrimitiveDataFloat(LimbGlowDataIndex + Glow.Slot, Value);
		// 본 위치는 매 프레임 — 휘두르는 손을 따라간다
		const FVector Center = Mesh->GetSocketTransform(Glow.Bone).TransformPosition(Glow.BoneOffset);
		Mesh->SetCustomPrimitiveDataVector3(LimbGlowDataIndex + 4 + Glow.Slot * 3, Center);

		if (Glow.bStopping && Value <= 0.f)
		{
			LimbGlows.RemoveAtSwap(Index);
		}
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

	for (int32 Index = ShrinkingMeshes.Num() - 1; Index >= 0; --Index)
	{
		const FShrinkingMesh& Shrink = ShrinkingMeshes[Index];
		USceneComponent* Component = Shrink.Component.Get();
		if (!Component)
		{
			ShrinkingMeshes.RemoveAtSwap(Index);
			continue;
		}

		const float Alpha = FMath::Clamp(static_cast<float>((Now - Shrink.StartTime) / Shrink.Duration), 0.f, 1.f);
		// 처음엔 천천히, 끝에 확 — 먼지 속으로 쏙 빨려 들어가는 느낌 (1 - t²)
		Component->SetRelativeScale3D(Shrink.StartScale * FMath::Max(0.01f, 1.f - Alpha * Alpha));
		if (Alpha >= 1.f)
		{
			Component->SetVisibility(false, true);
			ShrinkingMeshes.RemoveAtSwap(Index);
		}
	}

	TickWaterOrbs(Now);
	TickLimbGlows(Now);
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
	ShrinkingMeshes.Reset();
	LimbGlows.Reset();
	for (const FWaterOrb& Orb : WaterOrbs)
	{
		if (UNiagaraComponent* Component = Orb.Component.Get())
		{
			Component->DestroyComponent();
		}
	}
	WaterOrbs.Reset();

	Super::Deinitialize();
}

bool UDRHitFeedbackSubsystem::IsTickable() const
{
	return ActiveFlashes.Num() > 0 || FrozenMeshes.Num() > 0 || ShrinkingMeshes.Num() > 0 || WaterOrbs.Num() > 0
		|| LimbGlows.Num() > 0;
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

// Copyright DaeRune


#include "Animation/DRAnimNotifyState_GroundTelegraph.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"

namespace DRGroundTelegraph
{
	// 고리가 놓이는 UV 반경 (MID 로 넣는다) — 데칼 반 크기 = 반경 / RingUV
	constexpr float RingUV = 0.95f;

	// 아래로 투영(Pitch -90)하면 데칼 U = 로컬 +Z = 액터 정면, V = 로컬 +Y = 액터 오른쪽 (DeferredDecal.usf: UV = OSPosition.zy)
	const FVector2D ForwardUV(1.f, 0.f);

	UDecalComponent* FindDecal(const AActor* Owner, FName Tag)
	{
		if (!Owner) return nullptr;
		TInlineComponentArray<UDecalComponent*> Decals(Owner);
		for (UDecalComponent* Decal : Decals)
		{
			// 옅어지는 중인 지난 경고(수명 설정됨)는 건너뛴다
			if (Decal && Decal->ComponentHasTag(Tag) && Decal->GetFadeDuration() <= 0.f)
			{
				return Decal;
			}
		}
		return nullptr;
	}
}

void UDRAnimNotifyState_GroundTelegraph::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	AActor* Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	UWorld* World = MeshComp ? MeshComp->GetWorld() : nullptr;
	if (!Owner || !World || !DecalMaterial || World->GetNetMode() == NM_DedicatedServer) return;

	USceneComponent* Root = Owner->GetRootComponent();
	if (!Root) return;

	// 발밑 — 캡슐이면 바닥, 아니면 루트 위치
	const UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(Root);
	const FVector Feet(0.f, 0.f, Capsule ? -Capsule->GetUnscaledCapsuleHalfHeight() : 0.f);

	const float HalfSize = Radius / DRGroundTelegraph::RingUV;
	UDecalComponent* Decal = UGameplayStatics::SpawnDecalAttached(DecalMaterial, FVector(DecalDepth, HalfSize, HalfSize),
		Root, NAME_None, Feet, FRotator(-90.f, 0.f, 0.f), EAttachLocation::KeepRelativeOffset);
	if (!Decal) return;

	Decal->SetUsingAbsoluteScale(true);		// 반경 그대로 — 액터 스케일이 곱해지지 않게
	Decal->SetWorldScale3D(FVector::OneVector);
	Decal->ComponentTags.Add(GetFName());
	Decal->SetFadeIn(0.f, 0.1f);

	// 채움이 구간 끝(판정)에 고리에 닿게 — 몽타주 재생 속도만큼 실제 시간이 줄어든다
	float PlayRate = 1.f;
	if (const UAnimMontage* Montage = Cast<UAnimMontage>(Animation))
	{
		if (const UAnimInstance* AnimInstance = MeshComp->GetAnimInstance())
		{
			PlayRate = FMath::Max(AnimInstance->Montage_GetPlayRate(Montage), 0.01f);
		}
	}

	if (UMaterialInstanceDynamic* MID = Decal->CreateDynamicMaterialInstance())
	{
		MID->SetScalarParameterValue(TEXT("RingRadius"), DRGroundTelegraph::RingUV);
		MID->SetScalarParameterValue(TEXT("WarnStartTime"), World->GetTimeSeconds());
		MID->SetScalarParameterValue(TEXT("WarnDuration"), FMath::Max(TotalDuration / PlayRate, 0.01f));
		MID->SetScalarParameterValue(TEXT("ArcHalfAngle"), ArcAngle * 0.5f);
		MID->SetScalarParameterValue(TEXT("ArcDirU"), DRGroundTelegraph::ForwardUV.X);
		MID->SetScalarParameterValue(TEXT("ArcDirV"), DRGroundTelegraph::ForwardUV.Y);
	}
}

void UDRAnimNotifyState_GroundTelegraph::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	AActor* Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	UWorld* World = MeshComp ? MeshComp->GetWorld() : nullptr;
	if (!Owner || !World) return;

	UDecalComponent* Decal = DRGroundTelegraph::FindDecal(Owner, GetFName());
	if (!Decal) return;

	// 구간 끝까지 갔는가(= 판정 순간) — 몽타주가 끊기면(기절 · 사망 · 다른 몽타주) 그보다 앞에서 끝난다
	bool bCompleted = true;
	const UAnimMontage* Montage = Cast<UAnimMontage>(Animation);
	const FAnimNotifyEvent* Event = EventReference.GetNotify();
	UAnimInstance* AnimInstance = MeshComp->GetAnimInstance();
	if (Montage && Event && AnimInstance)
	{
		const FAnimMontageInstance* Instance = AnimInstance->GetActiveInstanceForMontage(Montage);
		bCompleted = Instance && Instance->GetPosition() >= Event->GetEndTriggerTime() - 0.05f;
	}

	if (bCompleted)
	{
		// 채움이 번쩍이고(머티리얼 FlashStartTime) 잠깐 머문 뒤 옅어진다
		if (UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(Decal->GetDecalMaterial()))
		{
			MID->SetScalarParameterValue(TEXT("FlashStartTime"), World->GetTimeSeconds());
		}
		Decal->SetFadeOut(0.06f, FadeOutTime, /*DestroyOwnerAfterFade*/ false);

		if (CompleteEffect)
		{
			if (UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, CompleteEffect,
				Decal->GetComponentLocation(), FRotator(0.f, Owner->GetActorRotation().Yaw, 0.f)))
			{
				Effect->SetVariableFloat(TEXT("Radius"), Radius);
			}
		}
	}
	else
	{
		Decal->SetFadeOut(0.f, FadeOutTime * 0.6f, /*DestroyOwnerAfterFade*/ false);
	}
}

FString UDRAnimNotifyState_GroundTelegraph::GetNotifyName_Implementation() const
{
	return TEXT("Ground Telegraph");
}

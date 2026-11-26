// Copyright DaeRune

#include "Animation/DRAnimNotifyState_LimbGlow.h"
#include "Combat/DRHitFeedbackSubsystem.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"

namespace
{
	UDRHitFeedbackSubsystem* GetFeedbackSubsystem(const USkeletalMeshComponent* MeshComp)
	{
		const UWorld* World = MeshComp ? MeshComp->GetWorld() : nullptr;
		if (!World || World->GetNetMode() == NM_DedicatedServer) return nullptr;
		return World->GetSubsystem<UDRHitFeedbackSubsystem>();   // 게임 · PIE 월드에만 있다 (애니 미리보기는 건너뛴다)
	}
}

void UDRAnimNotifyState_LimbGlow::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	if (Bones.Num() == 0) return;
	if (UDRHitFeedbackSubsystem* Feedback = GetFeedbackSubsystem(MeshComp))
	{
		// 끝 노티파이를 놓쳐도(LOD · 메시 교체) 남지 않게 구간 길이 + 여유에서 스스로 꺼진다
		for (int32 Index = 0; Index < FMath::Min(Bones.Num(), 2); ++Index)
		{
			Feedback->PlayLimbGlow(MeshComp, Bones[Index], BoneOffset, Radius, Strength, FadeInTime, FadeOutTime, TotalDuration + 0.5f);
		}
	}
}

void UDRAnimNotifyState_LimbGlow::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	if (UDRHitFeedbackSubsystem* Feedback = GetFeedbackSubsystem(MeshComp))
	{
		for (const FName& Bone : Bones)
		{
			Feedback->StopLimbGlow(MeshComp, Bone);
		}
	}
}

FString UDRAnimNotifyState_LimbGlow::GetNotifyName_Implementation() const
{
	return Bones.Num() > 0 ? FString::Printf(TEXT("Limb Glow: %s"), *Bones[0].ToString()) : TEXT("Limb Glow");
}

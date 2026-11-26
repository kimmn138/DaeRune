// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "DRAnimNotifyState_LimbGlow.generated.h"

/**
 * 구간 동안 적 몸의 일부(본 주변 구)를 살짝 빛나게 한다 — 두더지 보스 평타 때 손이 붉게 (AM_Mole_BasicAttack).
 *
 * 적 메시에 미리 걸린 피격 오버레이(M_HitFlashOverlay)의 손 빛 채널을 쓴다 — 오버레이가 없는 메시(플레이어 등)에선 보이지 않는다.
 * 시작에 FadeInTime 동안 켜지고, 구간이 끝나거나 몽타주가 끊기면 FadeOutTime 동안 꺼진다. 색 · 투명도는 머티리얼 파라미터.
 * 머신마다 각자 돈다(복제 없음) — 몽타주가 재생되는 곳이면 다 보인다. 본 위치는 매 프레임 따라간다 (UDRHitFeedbackSubsystem::PlayLimbGlow).
 */
UCLASS(meta = (DisplayName = "Limb Glow (DR)"))
class DAERUNE_API UDRAnimNotifyState_LimbGlow : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration,
		const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	/** 빛나는 구의 중심 본 (최대 2개 — 양손). 비면 아무것도 하지 않는다 */
	UPROPERTY(EditAnywhere, Category = "Glow")
	TArray<FName> Bones;

	/** 구 중심을 본 공간에서 옮긴다 — 손가락 본은 발톱 뿌리라 발톱 가운데로 (두더지: 본 +Z 가 발톱 방향) */
	UPROPERTY(EditAnywhere, Category = "Glow")
	FVector BoneOffset = FVector::ZeroVector;

	/** 구 반지름(월드 단위) — 이 안에서 중심으로 갈수록 진하다 */
	UPROPERTY(EditAnywhere, Category = "Glow", meta = (ClampMin = "1.0"))
	float Radius = 80.f;

	/** 세기(0~1) — 머티리얼의 LimbGlowColor · LimbGlowOpacity 에 곱한다 */
	UPROPERTY(EditAnywhere, Category = "Glow", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Strength = 1.f;

	UPROPERTY(EditAnywhere, Category = "Glow", meta = (ClampMin = "0.0"))
	float FadeInTime = 0.12f;

	UPROPERTY(EditAnywhere, Category = "Glow", meta = (ClampMin = "0.0"))
	float FadeOutTime = 0.25f;
};

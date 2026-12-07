// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "DRAnimNotifyState_GroundTelegraph.generated.h"

class UMaterialInterface;
class UNiagaraSystem;

/**
 * 구간 동안 발밑에 공격 범위를 그린다 — 엘리트 곰 휩쓸기(AM_Bear_Skill1_1, 준비 소리 ~ 판정 이벤트).
 *
 * M_DRFX_SoftDecal 인스턴스를 액터 앞쪽을 향한 부채꼴(ArcAngle)로 그리고, 채움이 가운데에서 차올라 구간 끝(= 판정 순간)에 고리에 닿는다.
 * 끝까지 재생되면 채움이 번쩍인 뒤 옅어지고 CompleteEffect 를 바닥에 띄운다. 몽타주가 끊기면(기절 · 사망) 번쩍임 없이 옅어진다.
 * 몽타주는 모든 머신에서 재생되므로(ASC 몽타주 복제) 각 머신이 자기 화면에 그린다 — 복제 없음.
 * 위치 · 방향 = 루트(캡슐) 바닥 · 액터 정면, 붙어 다닌다 (판정도 액터 위치 · 정면 기준 — UDREliteSweepAttack).
 */
UCLASS(meta = (DisplayName = "Ground Telegraph (DR)"))
class DAERUNE_API UDRAnimNotifyState_GroundTelegraph : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration,
		const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	/** M_DRFX_SoftDecal 인스턴스 (MI_DRFX_SoftDecal_SweepWarn). 반경 · 부채꼴 · 진행은 여기서 MID 로 넣는다 */
	UPROPERTY(EditAnywhere, Category = "Telegraph")
	TObjectPtr<UMaterialInterface> DecalMaterial;

	/** 판정 반경(uu) — 어빌리티 값과 같게 (GA_Bear_SweepAttack.SweepRadius 800) */
	UPROPERTY(EditAnywhere, Category = "Telegraph", meta = (ClampMin = "1.0"))
	float Radius = 800.f;

	/** 판정 각도(도, 전체) — 액터 정면 중심. 360 = 원 (GA_Bear_SweepAttack.SweepAngle 180) */
	UPROPERTY(EditAnywhere, Category = "Telegraph", meta = (ClampMin = "1.0", ClampMax = "360.0"))
	float ArcAngle = 180.f;

	/** 투영 깊이(위아래, uu) — 크면 주변 소품 · 기둥 옆면에 세로 줄로 번진다 */
	UPROPERTY(EditAnywhere, Category = "Telegraph", meta = (ClampMin = "10.0"))
	float DecalDepth = 100.f;

	/** 끝난 뒤 옅어지는 시간 */
	UPROPERTY(EditAnywhere, Category = "Telegraph", meta = (ClampMin = "0.0"))
	float FadeOutTime = 0.3f;

	/** 끝까지 재생되면(판정 순간) 바닥에 띄우는 이펙트 — 액터 정면 · 발밑, User Radius 로 반경을 넣는다 (NS_DRFX_BearSweepSlash) */
	UPROPERTY(EditAnywhere, Category = "Telegraph")
	TObjectPtr<UNiagaraSystem> CompleteEffect;
};

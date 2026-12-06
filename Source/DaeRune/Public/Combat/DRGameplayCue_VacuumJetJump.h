// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "GameplayCueNotify_Static.h"
#include "DRGameplayCue_VacuumJetJump.generated.h"

class UNiagaraSystem;

/**
 * 청소기 제트 점프 연출 (GameplayCue.Skill.VacuumJetJump → GC_Skill_VacuumJetJump, 2026-12-06 원신 풍).
 *
 * 서버(UDRVacuumJetJump)가 자리 · 바닥/공중 · 파동 반경을 큐 파라미터로 정해 보낸다 (모든 머신이 같은 자리에 띄운다):
 *  - Location            = 바닥에서 쓰면 발밑의 보이는 바닥, 공중이면 몸 아래 끝
 *  - NormalizedMagnitude = 1 공중 / 0 바닥
 *  - RawMagnitude        = 바람 파동이 퍼지는 반경 (= 피해 바깥 반경)
 *
 * 바닥: 발밑에서 바람이 짧게 빨려 들었다(압축) 바깥으로 터지고, 바닥에 누운 얇은 바람 파동이 피해 범위까지 퍼지고, 지면 먼지가 밀려난다.
 * 공중: 같은 압축 → 터짐 + 공중 바람 고리 + 사방으로 퍼지는 작은 입자 (지면 먼지 없음).
 */
UCLASS()
class DAERUNE_API UDRGameplayCue_VacuumJetJump : public UGameplayCueNotify_Static
{
	GENERATED_BODY()

public:
	UDRGameplayCue_VacuumJetJump();

	virtual bool OnExecute_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters) const override;

protected:
	// 바닥에서 쓸 때 (NS_DRFX_JetJump)
	UPROPERTY(EditDefaultsOnly, Category = "VFX")
	TObjectPtr<UNiagaraSystem> GroundSystem;

	// 공중에서 쓸 때 (NS_DRFX_JetJumpAir)
	UPROPERTY(EditDefaultsOnly, Category = "VFX")
	TObjectPtr<UNiagaraSystem> AirSystem;

	// 큐에 반경이 없을 때(RawMagnitude 0) 쓰는 파동 반경 — GA_VacuumJetJump OuterRadius 와 같게
	UPROPERTY(EditDefaultsOnly, Category = "VFX", meta = (ClampMin = "0"))
	float DefaultWaveRadius = 400.f;
};

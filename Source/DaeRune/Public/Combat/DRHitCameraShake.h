// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraShakeBase.h"
#include "DRHitCameraShake.generated.h"

/**
 * 적을 맞혔을 때 때린 사람 카메라만 아주 짧게 튀기는 흔들림 (UDRGameplayCue_EnemyHit 기본값).
 *
 * 회전만 흔든다(위치 · 시야각은 0) — 1인칭이라 조준선과 팔이 같이 움직여야 멀미가 덜하다. 세기는 큐가 타격 등급별 배율로 준다.
 * 한 번에 하나만 돈다(bSingleInstance) — 다시 맞히면 처음부터 다시 시작할 뿐 겹쳐 커지지 않는다.
 */
UCLASS()
class DAERUNE_API UDRHitCameraShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	UDRHitCameraShake(const FObjectInitializer& ObjectInitializer);
};

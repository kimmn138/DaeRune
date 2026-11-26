// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraShakeBase.h"
#include "DRRumbleCameraShake.generated.h"

/**
 * 땅울림 — 두더지 보스가 땅속에 있는 동안(잠수를 마친 뒤 ~ 솟아오르기 전) 근처 플레이어 카메라를 잔잔히 떨게 한다
 * (ADRS2MoleBoss::PlayBurrowRumble).
 *
 * 피격 흔들림(UDRHitCameraShake)보다 빠르고 작은 떨림을 길게 — 회전 위주에 위아래 위치를 조금. 길이는 부르는 쪽이
 * DurationOverride 로 정한다(경고 + 융기 전 공백). 한 번에 하나만 돈다.
 */
UCLASS()
class DAERUNE_API UDRRumbleCameraShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	UDRRumbleCameraShake(const FObjectInitializer& ObjectInitializer);
};

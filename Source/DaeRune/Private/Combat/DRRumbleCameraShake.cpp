// Copyright DaeRune

#include "Combat/DRRumbleCameraShake.h"
#include "Shakes/WaveOscillatorCameraShakePattern.h"

UDRRumbleCameraShake::UDRRumbleCameraShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UWaveOscillatorCameraShakePattern>(TEXT("RootShakePattern")))
{
	bSingleInstance = true;

	UWaveOscillatorCameraShakePattern* Wave = Cast<UWaveOscillatorCameraShakePattern>(GetRootShakePattern());
	if (!Wave) return;

	// 길이는 부르는 쪽 DurationOverride 가 덮는다 (기본 = 경고 0.8 + 공백 0.4)
	Wave->Duration = 1.2f;
	Wave->BlendInTime = 0.25f;
	Wave->BlendOutTime = 0.3f;

	// 위치: 위아래로만 조금 (땅이 울리는 느낌). 앞뒤 · 좌우 · 시야각은 흔들지 않는다
	Wave->LocationAmplitudeMultiplier = 1.f;
	Wave->X.Amplitude = 0.f;
	Wave->Y.Amplitude = 0.f;
	Wave->Z.Amplitude = 1.5f;
	Wave->Z.Frequency = 17.f;
	Wave->FOV.Amplitude = 0.f;

	// ★엔진 생성자가 RotationAmplitudeMultiplier 를 0 으로 둔다★ — 1 로 켜야 회전이 먹는다 (UDRHitCameraShake 와 같은 함정)
	Wave->RotationAmplitudeMultiplier = 1.f;

	// 각도(도). 빠르고 작게 — 조준이 흐트러질 만큼은 아니다
	Wave->Pitch.Amplitude = 0.5f;
	Wave->Pitch.Frequency = 19.f;
	Wave->Yaw.Amplitude = 0.12f;
	Wave->Yaw.Frequency = 23.f;
	Wave->Roll.Amplitude = 0.4f;
	Wave->Roll.Frequency = 15.f;
}

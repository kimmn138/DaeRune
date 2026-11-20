// Copyright DaeRune

#include "Combat/DRHitCameraShake.h"
#include "Shakes/WaveOscillatorCameraShakePattern.h"

UDRHitCameraShake::UDRHitCameraShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UWaveOscillatorCameraShakePattern>(TEXT("RootShakePattern")))
{
	bSingleInstance = true;

	UWaveOscillatorCameraShakePattern* Wave = Cast<UWaveOscillatorCameraShakePattern>(GetRootShakePattern());
	if (!Wave) return;

	Wave->Duration = 0.15f;
	Wave->BlendInTime = 0.f;
	Wave->BlendOutTime = 0.12f;

	// 위치 · 시야각은 흔들지 않는다 (진동자 기본 진폭이 1 이다)
	Wave->LocationAmplitudeMultiplier = 0.f;
	Wave->X.Amplitude = 0.f;
	Wave->Y.Amplitude = 0.f;
	Wave->Z.Amplitude = 0.f;
	Wave->FOV.Amplitude = 0.f;

	// ★엔진 생성자가 RotationAmplitudeMultiplier 를 0 으로 둔다(기본 = 위치만 흔들기)★ — 1 로 켜야 아래 회전이 먹는다
	Wave->RotationAmplitudeMultiplier = 1.f;

	// 각도(도). 0 에서 시작해야(Zero) 첫 프레임에 화면이 홱 꺾이지 않는다
	Wave->Pitch.Amplitude = 0.4f;
	Wave->Pitch.Frequency = 10.f;
	Wave->Pitch.InitialOffsetType = EInitialWaveOscillatorOffsetType::Zero;
	Wave->Yaw.Amplitude = 0.15f;
	Wave->Yaw.Frequency = 13.f;
	Wave->Yaw.InitialOffsetType = EInitialWaveOscillatorOffsetType::Zero;
	Wave->Roll.Amplitude = 0.25f;
	Wave->Roll.Frequency = 7.f;
	Wave->Roll.InitialOffsetType = EInitialWaveOscillatorOffsetType::Zero;
}

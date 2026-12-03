// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DRSoundEditorTools.generated.h"

class USoundCue;
class USoundWave;

/**
 * 사운드 큐 그래프 편집 도우미 (Python 원격 실행용).
 * 큐의 노드(ChildNodes · FirstNode)와 그래프는 Python 에서 만질 수 없어 C++ 로 둔다.
 *
 *   cue = unreal.EditorAssetLibrary.duplicate_asset('/Game/.../SC_ChipEquip', '/Game/.../SC_New')
 *   unreal.DRSoundEditorTools.set_sound_cue_waves(cue, [wave_a, wave_b], False, 0.05, 0.0)
 *   print(unreal.DRSoundEditorTools.describe_sound_cue(cue))    # 그다음 저장
 */
UCLASS()
class DAERUNEEDITOR_API UDRSoundEditorTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 큐 그래프를 통째로 다시 만든다 — 웨이브 1개 = Wave Player 하나, 여러 개 = Random(직전과 겹치지 않게 돌아가며) → Wave Player 들.
	 * bLooping 이면 Wave Player 마다 반복. PitchVariance · VolumeVariance 가 0 보다 크면 맨 앞에 Modulator(1 ± 값, 볼륨은 위로 1 을 넘지 않음).
	 * 큐의 다른 설정(볼륨 · 사운드 클래스 · 감쇠 · 동시 재생 · 가상화)은 그대로 둔다. 저장은 따로.
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool SetSoundCueWaves(USoundCue* Cue, const TArray<USoundWave*>& Waves, bool bLooping = false,
		float PitchVariance = 0.f, float VolumeVariance = 0.f);

	/** 큐 그래프 요약 — 루트부터 노드 종류 · 웨이브 이름 · 반복 여부 (확인용) */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static FString DescribeSoundCue(USoundCue* Cue);

	/**
	 * PIE 뷰포트의 정규화 위치(0~1)로 "실제" 마우스 이동 하나를 Slate 에 넣는다 — 입력 전처리기(UI hover 음)까지 거친다.
	 * OS 커서는 움직이지 않는다. DRWardrobeEditorTools.SimulateCursorInPIE 는 전처리기를 건너뛰어 hover 음 시험에 못 쓴다.
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool SendMouseMoveInPIE(FVector2D NormalizedPos);
};

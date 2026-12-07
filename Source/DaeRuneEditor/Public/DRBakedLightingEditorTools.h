// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DRBakedLightingEditorTools.generated.h"

/**
 * 그래픽 품질 낮음 ~ 높음용 "구운 대체 조명" 도우미 (2026-12-07).
 * 맵에는 라이트가 (거의) 없고 발광 재질이 조명의 전부라, Lumen 을 끄는 단계에서는 발광 재질로 미리 구운
 * 볼륨 라이트맵(공간 격자 간접광)을 쓴다. 에픽 · 최상은 Lumen 이고, Lumen GI 가 켜지면 엔진이 구운 간접광을 0 으로 만든다.
 *
 * 맵 메시는 라이트맵 UV 가 없어(UV 0 하나) 표면 라이트맵 대신 볼륨 라이트맵만 쓴다 (ForceVolumetric).
 * 맵을 고친 뒤에는 에디터 콘솔에서 다시 굽는다:  DRBakeFallbackLighting [preview|production]
 * 구운 뒤 맵과 <맵>_BuiltData 를 저장한다 (자동 저장은 하지 않는다).
 *   tools = unreal.DRBakedLightingEditorTools
 *   print(tools.prepare_world_for_baked_fallback(world, False))   # 바뀔 것만 보고
 */
UCLASS()
class DAERUNEEDITOR_API UDRBakedLightingEditorTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 열린 레벨(서브레벨 포함)의 정적 메시를 "볼륨 라이트맵만" 으로, 발광 재질이 있는 메시를 굽기 광원으로 바꾸고
	 * 월드 설정의 Lightmass 값을 맞춘다. 정적 · 고정 라이트는 무버블로 바꾼다 — Lumen 이 켜지면 엔진이 구운 빛을 0 으로 만들어
	 * 정적 라이트의 직접광까지 사라지기 때문이다. bApply=false 면 바뀔 것만 센다. 결과 요약을 돌려준다
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static FString PrepareWorldForBakedFallback(UWorld* World, bool bApply);

	/** PrepareWorldForBakedFallback 후 조명을 굽는다 (끝날 때까지 기다린다). 저장은 하지 않는다 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static FString BakeFallbackLighting(UWorld* World, bool bProductionQuality);

	/** 이 머티리얼이 발광하는가 — glTF 재질은 EmissiveFactor × EmissiveStrength, 그 밖에는 Unlit 이거나 Emissive 핀이 이어져 있으면 */
	static bool IsEmissiveMaterial(const UMaterialInterface* Material);
};

// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "DRObjectiveGlowComponent.generated.h"

class UMaterialInstanceDynamic;

/**
 * 목표 발광 — 바닥에 납작한 목표(튜토리얼 발판 · 시작 타일)를 숨 쉬듯 빛낸다
 *
 * 외곽선(UDROutlineHighlightComponent, 스텐실 10)은 납작한 판에서는 가는 선뿐이라 멀리서 잘 안 보인다.
 * 켜져 있는 동안 주인 스태틱 메시 재질의 발광 파라미터(기본 EmissiveFactor — 맵의 glTF 재질 MI_Default_Opaque_DS 의 것)에
 * GlowColor × (MinStrength ~ MaxStrength) 를 PulsePeriod 마다 오르내리며 더한다. 켜고 끌 때는 FadeTime 동안 번지고,
 * 꺼지면 원래 값으로 돌아간다. 그동안만 틱한다. 복제하지 않는다 — 켜는 쪽이 보여 줄 머신에서 부른다.
 */
UCLASS(ClassGroup = (DaeRune), meta = (BlueprintSpawnableComponent))
class DAERUNE_API UDRObjectiveGlowComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDRObjectiveGlowComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION(BlueprintCallable, Category = "Objective Glow")
	void SetGlowing(bool bNewGlowing);

	UFUNCTION(BlueprintPure, Category = "Objective Glow")
	bool IsGlowing() const { return bGlowing; }

	// 더하는 발광 색. 밝기는 아래 세기가 곱해진다 (기본 = 발판 판의 하늘색)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Objective Glow")
	FLinearColor GlowColor = FLinearColor(0.04f, 0.42f, 1.f);

	// 가장 어두울 때 / 밝을 때의 세기. 장면이 밝아(자동 노출) 2 를 넘기면 하늘색이 하얗게 바랜다
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Objective Glow", meta = (ClampMin = "0.0"))
	float MinStrength = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Objective Glow", meta = (ClampMin = "0.0"))
	float MaxStrength = 1.5f;

	// 한 번 밝아졌다 어두워지는 시간(초)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Objective Glow", meta = (ClampMin = "0.1"))
	float PulsePeriod = 1.6f;

	// 켜고 끌 때 번지는 시간(초)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Objective Glow", meta = (ClampMin = "0.0"))
	float FadeTime = 0.4f;

	// 재질의 발광 벡터 파라미터 이름 — 이 파라미터가 있는 재질 칸만 빛낸다
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Objective Glow")
	FName EmissiveParameterName = TEXT("EmissiveFactor");

protected:
	virtual void BeginPlay() override;

private:
	// 발광을 넣을 재질 칸을 MID 로 바꾸고 원래 발광 값을 기억한다 (BeginPlay — 플레이 도중 재질을 갈아 끼우지 않게)
	void SetupMaterials();

	// Amount = GlowColor 에 곱할 세기 (0 = 원래 값)
	void ApplyGlow(float Amount) const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> GlowMaterials;

	// GlowMaterials 와 같은 순서
	TArray<FLinearColor> OriginalEmissives;

	bool bGlowing = false;

	// 0 = 꺼짐 · 1 = 켜짐 (FadeTime 동안 따라간다)
	float Fade = 0.f;

	// 켠 뒤 흐른 시간 — 맥동 위상
	float PulseTime = 0.f;
};

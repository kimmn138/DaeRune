// Copyright DaeRune

#include "Rendering/DRObjectiveGlowComponent.h"

#include "Components/StaticMeshComponent.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"

UDRObjectiveGlowComponent::UDRObjectiveGlowComponent()
{
	// 켜져 있거나 꺼지는 동안만 틱한다 (SetGlowing)
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UDRObjectiveGlowComponent::BeginPlay()
{
	Super::BeginPlay();

	SetupMaterials();

	// BeginPlay 전에 켜졌다면 이제 재질이 준비됐다
	if (bGlowing)
	{
		SetComponentTickEnabled(!GlowMaterials.IsEmpty());
	}
}

void UDRObjectiveGlowComponent::SetupMaterials()
{
	AActor* Owner = GetOwner();
	if (!Owner) return;

	const FHashedMaterialParameterInfo ParameterInfo(EmissiveParameterName);

	Owner->ForEachComponent<UStaticMeshComponent>(false, [this, &ParameterInfo](UStaticMeshComponent* Mesh)
	{
		for (int32 Index = 0; Index < Mesh->GetNumMaterials(); ++Index)
		{
			const UMaterialInterface* Material = Mesh->GetMaterial(Index);
			FLinearColor OriginalEmissive;
			if (!Material || !Material->GetVectorParameterValue(ParameterInfo, OriginalEmissive)) continue;

			if (UMaterialInstanceDynamic* MID = Mesh->CreateDynamicMaterialInstance(Index))
			{
				GlowMaterials.Add(MID);
				OriginalEmissives.Add(OriginalEmissive);
			}
		}
	});
}

void UDRObjectiveGlowComponent::SetGlowing(bool bNewGlowing)
{
	if (bGlowing == bNewGlowing) return;

	bGlowing = bNewGlowing;

	// 완전히 꺼진 뒤 다시 켜면 맥동을 처음(가장 어두운 때)부터
	if (bGlowing && Fade <= 0.f)
	{
		PulseTime = 0.f;
	}

	SetComponentTickEnabled(!GlowMaterials.IsEmpty());
}

void UDRObjectiveGlowComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const float TargetFade = bGlowing ? 1.f : 0.f;
	Fade = FadeTime > 0.f ? FMath::FInterpConstantTo(Fade, TargetFade, DeltaTime, 1.f / FadeTime) : TargetFade;
	PulseTime += DeltaTime;

	// 0 → 1 → 0 을 PulsePeriod 마다
	const float Pulse = 0.5f - 0.5f * FMath::Cos(UE_TWO_PI * PulseTime / PulsePeriod);
	ApplyGlow(Fade * FMath::Lerp(MinStrength, MaxStrength, Pulse));

	// 다 꺼졌다 — ApplyGlow(0) 으로 원래 값이 돌아갔다
	if (!bGlowing && Fade <= 0.f)
	{
		SetComponentTickEnabled(false);
	}
}

void UDRObjectiveGlowComponent::ApplyGlow(float Amount) const
{
	for (int32 Index = 0; Index < GlowMaterials.Num(); ++Index)
	{
		if (!GlowMaterials[Index]) continue;

		FLinearColor Emissive = OriginalEmissives[Index] + GlowColor * Amount;
		Emissive.A = OriginalEmissives[Index].A;
		GlowMaterials[Index]->SetVectorParameterValue(EmissiveParameterName, Emissive);
	}
}

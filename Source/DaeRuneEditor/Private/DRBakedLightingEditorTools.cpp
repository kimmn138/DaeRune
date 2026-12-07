// Copyright DaeRune

#include "DRBakedLightingEditorTools.h"
#include "DaeRune/DRLogChannels.h"
#include "Components/LightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "LevelEditorSubsystem.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstance.h"

namespace DRBakedLighting
{
	// 굽기 값 — 볼륨 라이트맵 칸 50uu(벽 사이 새는 빛 · 얼룩이 100uu 보다 확연히 적다), 반사 4번(흰 방이라 여러 번 튄다)
	constexpr int32 NumIndirectBounces = 4;
	constexpr float IndirectLightingQuality = 2.f;
	constexpr float VolumetricDetailCellSize = 50.f;
	constexpr float VolumetricMaxBrickMemoryMb = 150.f;

	// glTF 재질(M_Default)이 발광으로 볼 최소 밝기 (EmissiveFactor 휘도 × EmissiveStrength)
	constexpr float MinEmissiveLuminance = 0.01f;

	FAutoConsoleCommandWithWorldAndArgs GBakeFallbackCommand(
		TEXT("DRBakeFallbackLighting"),
		TEXT("그래픽 낮음~높음용 구운 대체 조명: 열린 맵의 메시 · 라이트 · Lightmass 값을 맞추고 굽는다. 인자: [preview|production] (기본 production). 저장은 직접"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const bool bProduction = !(Args.Num() > 0 && Args[0].Equals(TEXT("preview"), ESearchCase::IgnoreCase));
			UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : World;
			const FString Report = UDRBakedLightingEditorTools::BakeFallbackLighting(EditorWorld, bProduction);
			TArray<FString> Lines;
			Report.ParseIntoArrayLines(Lines);
			for (const FString& Line : Lines)
			{
				UE_LOG(LogDR, Display, TEXT("[BakeFallback] %s"), *Line);
			}
		}));
}

bool UDRBakedLightingEditorTools::IsEmissiveMaterial(const UMaterialInterface* Material)
{
	if (!Material)
	{
		return false;
	}

	FLinearColor Factor;
	if (Material->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("EmissiveFactor")), Factor))
	{
		float Strength = 1.f;
		Material->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("EmissiveStrength")), Strength);
		return Factor.GetLuminance() * Strength > DRBakedLighting::MinEmissiveLuminance;
	}

	if (Material->GetShadingModels().IsUnlit())
	{
		return true;
	}

	const UMaterial* Base = Material->GetMaterial_Concurrent();
	return Base && Base->GetEditorOnlyData() && Base->GetEditorOnlyData()->EmissiveColor.IsConnected();
}

FString UDRBakedLightingEditorTools::PrepareWorldForBakedFallback(UWorld* World, bool bApply)
{
	if (!World)
	{
		return TEXT("월드가 없습니다");
	}
	if (GEditor && GEditor->PlayWorld)
	{
		return TEXT("PIE 중에는 바꾸지 않습니다 — PIE 를 끝내고 다시 실행하세요");
	}

	int32 NumStatic = 0, NumEmissive = 0, NumChanged = 0, NumLightsMadeMovable = 0;
	TArray<FString> LightNames;

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		bool bActorModified = false;
		auto ModifyOnce = [&]()
		{
			if (bApply && !bActorModified)
			{
				Actor->Modify();
				bActorModified = true;
			}
		};

		TArray<UStaticMeshComponent*> Meshes;
		Actor->GetComponents(Meshes);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (!Mesh->GetStaticMesh() || Mesh->Mobility != EComponentMobility::Static)
			{
				continue;
			}
			++NumStatic;

			bool bEmissive = false;
			for (int32 i = 0; i < Mesh->GetNumMaterials() && !bEmissive; ++i)
			{
				bEmissive = IsEmissiveMaterial(Mesh->GetMaterial(i));
			}
			NumEmissive += bEmissive ? 1 : 0;

			const bool bNeedsChange = Mesh->GetLightmapType() != ELightmapType::ForceVolumetric
				|| Mesh->LightmassSettings.bUseEmissiveForStaticLighting != bEmissive;
			if (!bNeedsChange)
			{
				continue;
			}
			++NumChanged;
			if (bApply)
			{
				ModifyOnce();
				Mesh->Modify();
				Mesh->SetLightmapType(ELightmapType::ForceVolumetric);
				Mesh->LightmassSettings.bUseEmissiveForStaticLighting = bEmissive;
				Mesh->MarkRenderStateDirty();
			}
		}

		TArray<ULightComponent*> Lights;
		Actor->GetComponents(Lights);
		for (ULightComponent* Light : Lights)
		{
			if (Light->Mobility == EComponentMobility::Movable)
			{
				continue;
			}
			++NumLightsMadeMovable;
			LightNames.Add(FString::Printf(TEXT("%s.%s"), *Actor->GetActorLabel(), *Light->GetName()));
			if (bApply)
			{
				ModifyOnce();
				Light->Modify();
				Light->SetMobility(EComponentMobility::Movable);
			}
		}
	}

	AWorldSettings* Settings = World->GetWorldSettings();
	FLightmassWorldInfoSettings& Lightmass = Settings->LightmassSettings;
	const bool bWorldNeedsChange = Lightmass.NumIndirectLightingBounces != DRBakedLighting::NumIndirectBounces
		|| Lightmass.IndirectLightingQuality != DRBakedLighting::IndirectLightingQuality
		|| Lightmass.VolumetricLightmapDetailCellSize != DRBakedLighting::VolumetricDetailCellSize
		|| Lightmass.VolumetricLightmapMaximumBrickMemoryMb != DRBakedLighting::VolumetricMaxBrickMemoryMb
		|| Settings->bForceNoPrecomputedLighting;
	if (bApply && bWorldNeedsChange)
	{
		Settings->Modify();
		Lightmass.NumIndirectLightingBounces = DRBakedLighting::NumIndirectBounces;
		Lightmass.IndirectLightingQuality = DRBakedLighting::IndirectLightingQuality;
		Lightmass.VolumetricLightmapDetailCellSize = DRBakedLighting::VolumetricDetailCellSize;
		Lightmass.VolumetricLightmapMaximumBrickMemoryMb = DRBakedLighting::VolumetricMaxBrickMemoryMb;
		Settings->bForceNoPrecomputedLighting = false;
	}

	FString Report = FString::Printf(TEXT("%s: 정적 메시 %d 개 (발광 %d) · 바꿀 것 %d 개 · 무버블로 바꿀 라이트 %d 개 · 월드 Lightmass 값 %s%s"),
		*World->GetMapName(), NumStatic, NumEmissive, NumChanged, NumLightsMadeMovable,
		bWorldNeedsChange ? TEXT("바꿈") : TEXT("그대로"), bApply ? TEXT("") : TEXT(" (미리보기 — 바꾸지 않음)"));
	for (const FString& Name : LightNames)
	{
		Report += FString::Printf(TEXT("\n  라이트 → 무버블: %s"), *Name);
	}
	return Report;
}

FString UDRBakedLightingEditorTools::BakeFallbackLighting(UWorld* World, bool bProductionQuality)
{
	FString Report = PrepareWorldForBakedFallback(World, true);
	if (!World || (GEditor && GEditor->PlayWorld))
	{
		return Report;
	}

	ULevelEditorSubsystem* LevelEditor = GEditor ? GEditor->GetEditorSubsystem<ULevelEditorSubsystem>() : nullptr;
	if (!LevelEditor)
	{
		return Report + TEXT("\n굽지 못했습니다: LevelEditorSubsystem 이 없습니다");
	}

	const double Start = FPlatformTime::Seconds();
	const bool bBuilt = LevelEditor->BuildLightMaps(bProductionQuality ? ELightingBuildQuality::Quality_Production : ELightingBuildQuality::Quality_Preview, false);
	Report += FString::Printf(TEXT("\n굽기 %s (%s, %.0f 초) — 맵과 %s_BuiltData 를 저장하세요"),
		bBuilt ? TEXT("완료") : TEXT("실패"), bProductionQuality ? TEXT("production") : TEXT("preview"),
		FPlatformTime::Seconds() - Start, *World->GetMapName());
	return Report;
}

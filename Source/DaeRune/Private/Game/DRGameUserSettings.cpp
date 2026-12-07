// Copyright DaeRune


#include "Game/DRGameUserSettings.h"
#include "Engine/Engine.h"
#include "DynamicRHI.h"
#include "RHIStats.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Scalability.h"
#include "DaeRune/DRLogChannels.h"

namespace
{
	constexpr float MinDisplayGamma = 0.5f;
	constexpr float MaxDisplayGamma = 5.0f;

	// Keep legacy UI default (80) close to UE default display gamma (~2.2).
	float ToDisplayGamma(float UIGammaPercent)
	{
		constexpr float Slope = 1.7f / 80.0f; // 80 -> +1.7 over 0.5 => 2.2
		return FMath::Clamp(MinDisplayGamma + (UIGammaPercent * Slope), MinDisplayGamma, MaxDisplayGamma);
	}
}

UDRGameUserSettings* UDRGameUserSettings::GetDRGameUserSettings()
{
    return GEngine ? Cast<UDRGameUserSettings>(GEngine->GetGameUserSettings()) : nullptr;
}

void UDRGameUserSettings::ApplyCustomSettings()
{
    // 여기선 데이터 유효성 검증
    MasterVolume = FMath::Clamp(MasterVolume, 0.0f, 1.0f);
    BGMVolume = FMath::Clamp(BGMVolume, 0.0f, 1.0f);
    SFXVolume = FMath::Clamp(SFXVolume, 0.0f, 1.0f);
    MouseSensitivity = FMath::Clamp(MouseSensitivity, DRSettingsDefaults::MinMouseSensitivity, DRSettingsDefaults::MaxMouseSensitivity);
    Gamma = FMath::Clamp(Gamma, 0.0f, 100.0f);

    if (GEngine)
    {
        GEngine->DisplayGamma = ToDisplayGamma(Gamma);
    }
}

void UDRGameUserSettings::SetToDefaults()
{
    Super::SetToDefaults();

    // 설정 화면의 기본값과 같은 출처 (DRSettingsDefaults)
    MasterVolume = DRSettingsDefaults::VolumeFromPercent(DRSettingsDefaults::MasterVolumePercent);
    BGMVolume = DRSettingsDefaults::VolumeFromPercent(DRSettingsDefaults::MusicVolumePercent);
    SFXVolume = DRSettingsDefaults::VolumeFromPercent(DRSettingsDefaults::SFXVolumePercent);
    MouseSensitivity = DRSettingsDefaults::SensitivityFromPercent(DRSettingsDefaults::CameraSensitivityPercent);
    Gamma = DRSettingsDefaults::GammaPercent;
    PreferredCulture = TEXT("ko");

    // 그래픽도 설정 화면 기본값으로 (엔진 기본은 프레임 무제한 · VSync 꺼짐)
    FrameRateLimit = static_cast<float>(DRSettingsDefaults::FrameRateLimit);
    bUseVSync = DRSettingsDefaults::bVSyncEnabled;
    ScalabilityQuality.SetFromSingleQualityLevel(GetDefaultScalabilityLevel());
}

int32 UDRGameUserSettings::GetDefaultScalabilityLevel() const
{
    return RecommendedScalabilityLevel >= 0 ? RecommendedScalabilityLevel : DRSettingsDefaults::ScalabilityLevel;
}

bool UDRGameUserSettings::ApplyAutoQualityOnce()
{
#if !UE_BUILD_SHIPPING
    // 시험용: -DRAutoQualityRerun 은 다시 고르고, -DRAutoQualityGPU=70 은 GPU 점수를 그 값으로 본다 (약한 GPU 흉내)
    const bool bForceRerun = FParse::Param(FCommandLine::Get(), TEXT("DRAutoQualityRerun"));
#else
    const bool bForceRerun = false;
#endif
    if ((AutoQualityVersion >= DRAutoQuality::Version && !bForceRerun) || !GDynamicRHI)
    {
        return false;
    }

    // 벤치마크가 ScalabilityQuality 를 덮어쓰므로 지금 품질을 먼저 기억한다.
    // 설정 화면은 늘 한 단계로 저장하므로, 섞인 값(-1)은 새로 설치한 상태(엔진 기본값)다 — 기본값과 같이 본다
    const Scalability::FQualityLevels UserQuality = ScalabilityQuality;
    const int32 UserLevel = GetOverallScalabilityLevel();
    const bool bUserKeptDefault = UserLevel == DRSettingsDefaults::ScalabilityLevel || UserLevel < 0;

    const double Start = FPlatformTime::Seconds();
    // 작업량 5: 엔진 기본 10 은 GPU 측정을 여러 번 되풀이해 첫 실행이 5초 멈췄다
    RunHardwareBenchmark(5);
    float GPUIndex = GetLastGPUBenchmarkResult();
    const float CPUIndex = GetLastCPUBenchmarkResult();
#if !UE_BUILD_SHIPPING
    FParse::Value(FCommandLine::Get(), TEXT("DRAutoQualityGPU="), GPUIndex);
#endif

    // 같은 GPU 라도 해상도가 크면 그만큼 무겁다 — 1080p 보다 큰 화면은 점수를 픽셀 비율만큼 깎는다
    FIntPoint Resolution = GetScreenResolution();
    if (Resolution.X <= 0 || Resolution.Y <= 0)
    {
        Resolution = GetDesktopResolution();
    }
    const float Pixels = FMath::Max(1.f, static_cast<float>(Resolution.X) * static_cast<float>(Resolution.Y));
    const float EffectiveGPUIndex = GPUIndex * FMath::Min(1.f, DRAutoQuality::ReferencePixels / Pixels);

    int32 Level = EffectiveGPUIndex >= DRAutoQuality::EpicMinGPUIndex ? 3
        : EffectiveGPUIndex >= DRAutoQuality::HighMinGPUIndex ? 2
        : EffectiveGPUIndex >= DRAutoQuality::MediumMinGPUIndex ? 1 : 0;
    if (Level == 3 && CPUIndex < DRAutoQuality::EpicMinCPUIndex)
    {
        Level = 2;
    }

    FTextureMemoryStats MemoryStats;
    RHIGetTextureMemoryStats(MemoryStats);
    const int64 VideoMemoryMB = MemoryStats.DedicatedVideoMemory > 0 ? MemoryStats.DedicatedVideoMemory / (1024 * 1024) : -1;
    if (VideoMemoryMB > 0 && VideoMemoryMB < DRAutoQuality::MinVideoMemoryMBForHigh)
    {
        Level = FMath::Min(Level, 1);
    }

    RecommendedScalabilityLevel = Level;
    AutoQualityVersion = DRAutoQuality::Version;

    if (bUserKeptDefault)
    {
        SetOverallScalabilityLevel(Level);
    }
    else
    {
        ScalabilityQuality = UserQuality;
    }
    // 게임 인스턴스 Init 시점에는 엔진 초기화 전이라 ApplySettings 가 품질을 적용하지 않고(GEngine->IsInitialized),
    // SaveSettings 는 실제로 적용된 품질을 저장한다 — 직접 적용해야 저장까지 된다
    Scalability::SetQualityLevels(ScalabilityQuality);
    SaveSettings();

    UE_LOG(LogDR, Display, TEXT("[AutoQuality] GPU %.0f (화면 %dx%d 보정 %.0f) · CPU %.0f · VRAM %lld MB → 추천 %d · %s (%.2f초)"),
        GPUIndex, Resolution.X, Resolution.Y, EffectiveGPUIndex, CPUIndex, VideoMemoryMB, Level,
        bUserKeptDefault ? TEXT("적용") : TEXT("사용자가 고른 품질 유지"), FPlatformTime::Seconds() - Start);
    return bUserKeptDefault;
}

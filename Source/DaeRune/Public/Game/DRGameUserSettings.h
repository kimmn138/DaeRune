// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameUserSettings.h"
#include "DRGameUserSettings.generated.h"

/**
 * 설정 기본값 · 화면 값(%) ↔ 저장 값 변환 — ★단일 출처★.
 * 설정 화면 정의(UDRSettingsManager::BuildDefinitions)와 UDRGameUserSettings::SetToDefaults 가 함께 쓴다.
 * (예전에는 둘이 따로 놀아 첫 실행 화면 값과 "탭 초기화" 값이 달랐다 — 초기화하면 감도가 4배로 뛰었다)
 */
namespace DRSettingsDefaults
{
	// 화면에 보이는 값 (%)
	inline constexpr float MasterVolumePercent = 100.f;
	inline constexpr float MusicVolumePercent = 80.f;
	inline constexpr float SFXVolumePercent = 80.f;
	inline constexpr float CameraSensitivityPercent = 18.f;   // 저장 값 ≈ 0.98 (예전 첫 실행 기본 1.0 과 거의 같다)
	inline constexpr float GammaPercent = 80.f;

	inline constexpr int32 FrameRateLimit = 120;               // 설정 화면 선택지 [30, 60, 120, 무제한(0)]
	inline constexpr bool bVSyncEnabled = true;
	inline constexpr int32 ScalabilityLevel = 3;               // 0 낮음 · 1 보통 · 2 높음 · 3 에픽 · 4 최상

	// 카메라 감도 저장 값 범위
	inline constexpr float MinMouseSensitivity = 0.1f;
	inline constexpr float MaxMouseSensitivity = 5.0f;

	inline float SensitivityFromPercent(float Percent)
	{
		return FMath::Lerp(MinMouseSensitivity, MaxMouseSensitivity, FMath::Clamp(Percent / 100.f, 0.f, 1.f));
	}

	inline float PercentFromSensitivity(float Sensitivity)
	{
		const float Clamped = FMath::Clamp(Sensitivity, MinMouseSensitivity, MaxMouseSensitivity);
		return (Clamped - MinMouseSensitivity) / (MaxMouseSensitivity - MinMouseSensitivity) * 100.f;
	}

	// 볼륨: 화면 0~100 ↔ 저장 0~1
	inline float VolumeFromPercent(float Percent) { return FMath::Clamp(Percent / 100.f, 0.f, 1.f); }
	inline float PercentFromVolume(float Volume) { return FMath::Clamp(Volume, 0.f, 1.f) * 100.f; }
}

/**
 * 첫 실행 자동 품질 (2026-12-07) — 엔진 합성 벤치마크(SynthBenchmark) 점수로 낮음 ~ 에픽 중 하나를 고른다.
 * 엔진 기본 규칙은 GPU 115 이상이면 에픽이라 GTX 1060 도 Lumen 으로 시작한다 → 이 게임의 단계별 GPU 비용으로 다시 잡았다.
 * 기준: RTX 4060 Laptop = GPU 356 · CPU 243 (E코어 4개 흉내 173), 패키지 1080p GPU 높음 3.3ms · 에픽 8.5ms.
 * 추정 점수: GTX 1050 Ti ≈ 75 · 1060 ≈ 150 · 1080 ≈ 290 · RTX 3060 ≈ 350. 목표: GTX 1050 Ti 가 높음.
 * 기준을 바꾸면 Version 을 올린다 — 다음 실행 때 한 번 다시 고른다(사용자가 고른 품질은 그대로 둔다)
 */
namespace DRAutoQuality
{
	inline constexpr int32 Version = 1;
	inline constexpr float EpicMinGPUIndex = 250.f;     // 에픽 GPU ≈ 8.5ms × 356 / 점수 ≤ 12ms
	inline constexpr float HighMinGPUIndex = 60.f;      // GTX 1050 Ti(≈75)까지 높음
	inline constexpr float MediumMinGPUIndex = 35.f;
	inline constexpr float EpicMinCPUIndex = 150.f;     // 아주 오래된 CPU 는 에픽(Lumen)을 고르지 않는다
	inline constexpr int64 MinVideoMemoryMBForHigh = 3000;  // 높음 VRAM ≈ 2.2GB — 2GB 카드는 보통까지
	inline constexpr float ReferencePixels = 1920.f * 1080.f;  // 해상도가 이보다 크면 점수를 그만큼 깎는다
}

/**
 * DaeRune 커스텀 설정 저장 클래스
 */
UCLASS()
class DAERUNE_API UDRGameUserSettings : public UGameUserSettings
{
	GENERATED_BODY()

public:
	// 싱글톤 접근자 (엔진 초기화 전이면 null)
	static UDRGameUserSettings* GetDRGameUserSettings();

	// 커스텀 설정 적용
	void ApplyCustomSettings();

	// 기본값으로 초기화
	virtual void SetToDefaults() override;

	/**
	 * 첫 실행(또는 DRAutoQuality::Version 이 오른 뒤 첫 실행) 때 한 번 하드웨어 벤치마크로 품질을 고른다.
	 * 품질이 아직 기본값(에픽)일 때만 바꾼다 — 사용자가 고른 품질은 그대로. 바꿨으면 true. 게임 인스턴스 Init 에서 부른다
	 */
	bool ApplyAutoQualityOnce();

	/** 이 PC 에 맞는 품질(0~3) — 자동 선택 전이면 DRSettingsDefaults::ScalabilityLevel. 설정 화면의 기본값 · 초기화가 쓴다 */
	int32 GetDefaultScalabilityLevel() const;

public:
	UPROPERTY(Config, BlueprintReadWrite, Category = "Settings|Audio")
	float MasterVolume = DRSettingsDefaults::MasterVolumePercent / 100.f;

	UPROPERTY(Config, BlueprintReadWrite, Category = "Settings|Audio")
	float BGMVolume = DRSettingsDefaults::MusicVolumePercent / 100.f;

	UPROPERTY(Config, BlueprintReadWrite, Category = "Settings|Audio")
	float SFXVolume = DRSettingsDefaults::SFXVolumePercent / 100.f;

	UPROPERTY(Config, BlueprintReadWrite, Category = "Settings|Gameplay")
	float MouseSensitivity = 1.0f;   // SetToDefaults 가 DRSettingsDefaults 로 맞춘다

	UPROPERTY(Config, BlueprintReadWrite, Category = "Settings|Graphics")
	float Gamma = DRSettingsDefaults::GammaPercent;

	/** Preferred UI culture code: "ko" (Korean) or "en" (English). Saved to GameUserSettings.ini. */
	UPROPERTY(Config, BlueprintReadWrite, Category = "Settings|Localization")
	FString PreferredCulture = TEXT("ko");

	/** 자동 품질을 고른 기준 버전 (0 = 아직 안 고름) */
	UPROPERTY(Config)
	int32 AutoQualityVersion = 0;

	/** 벤치마크로 고른 품질 (0~3, -1 = 아직 없음) */
	UPROPERTY(Config)
	int32 RecommendedScalabilityLevel = -1;
};

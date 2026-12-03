// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "DRSoundDataAsset.generated.h"

/**
 * 게임 사운드 데이터를 관리하는 DataAsset
 * Primary Asset으로 등록되어 패키징 시 자동으로 쿠킹됨
 */
UCLASS()
class DAERUNE_API UDRSoundDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	// Primary Asset ID 반환 (AssetManager에서 사용)
	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("SoundData"), GetFName());
	}

#if WITH_EDITOR
	// BGM 사운드의 Virtualization Mode 가 Play When Silent 가 아니면 저장 · 데이터 검증 때 알린다
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

	// ===== 공용 재생 헬퍼 — "에셋 매니저 → SoundData → 사운드 확인 → 재생" 반복을 한 줄로 =====

	using FSoundMember = TObjectPtr<USoundBase> UDRSoundDataAsset::*;

	// 시작 시 에셋 매니저가 로드한 사운드 데이터 (없으면 null)
	static const UDRSoundDataAsset* Get();

	// 사운드 하나 (데이터 · 사운드가 없으면 null)
	static USoundBase* Find(FSoundMember Sound);

	// 위치 / 2D 재생 — 데이터 · 사운드가 없으면 조용히 넘어간다
	static void PlayAtLocation(const UObject* WorldContext, FSoundMember Sound, const FVector& Location);
	static void Play2D(const UObject* WorldContext, FSoundMember Sound);

	// 게임 진행
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Game")
	TObjectPtr<USoundBase> PhaseStartSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Game")
	TObjectPtr<USoundBase> WaveStartSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Game")
	TObjectPtr<USoundBase> GameClearSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Game")
	TObjectPtr<USoundBase> GameOverSound;

	// UI — 버튼 클릭음은 모든 UMG 버튼에 전역으로 붙는다 (UDRUIClickSoundSubsystem)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI")
	TObjectPtr<USoundBase> UIButtonClickSound;

	// UI — 마우스를 올리면 반응하는 UI(버튼 · 체크박스 · 슬라이더 · 칩 카드 · 스테이지 카드 등)에 올렸을 때 (UDRUIClickSoundSubsystem)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI")
	TObjectPtr<USoundBase> UIHoverSound;

	// 업그레이드 화면에서 칩이 슬롯에 들어갈 때 (장착 · 교체 · 칸 이동)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI")
	TObjectPtr<USoundBase> ChipEquipSound;

	// 업그레이드 화면에서 칩을 슬롯에서 뺄 때
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI")
	TObjectPtr<USoundBase> ChipUnequipSound;

	// 업그레이드 화면에서 칩 슬롯을 해금할 때
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI")
	TObjectPtr<USoundBase> ChipSlotUnlockSound;

	// 화면을 열 때 — 업그레이드(칩) 화면 / 스테이지 선택 화면 (ADRPlayerController::OpenScreen)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI")
	TObjectPtr<USoundBase> UpgradeScreenOpenSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI")
	TObjectPtr<USoundBase> StageSelectOpenSound;

	// 플레이어 — 체력이 회복될 때 (어떤 회복이든, ADRCharacter 가 체력 변화를 보고 낸다)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Player")
	TObjectPtr<USoundBase> PlayerHealSound;

	// 클렌저/액터
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Actor")
	TObjectPtr<USoundBase> CleanserOperatingSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Actor")
	TObjectPtr<USoundBase> PartPickupSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Actor")
	TObjectPtr<USoundBase> PartInstallSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Actor")
	TObjectPtr<USoundBase> PartInstallCompleteSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Actor")
	TObjectPtr<USoundBase> SeedExplosionSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Actor")
	TObjectPtr<USoundBase> WaterGainSound;

	// 물 공급지가 쓸 수 있는 동안 계속 나는 물소리 (루프 · 거리 감쇠는 큐에 — ADRWaterSource)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Actor")
	TObjectPtr<USoundBase> WaterSourceLoopSound;

	// 자판기 로봇
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "VendingMachine")
	TObjectPtr<USoundBase> VendingCoinShotSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "VendingMachine")
	TObjectPtr<USoundBase> VendingJackpotPopSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "VendingMachine")
	TObjectPtr<USoundBase> VendingGainSilverSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "VendingMachine")
	TObjectPtr<USoundBase> VendingGainGoldSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "VendingMachine")
	TObjectPtr<USoundBase> VendingSkillUseSound;

	// 독가스 (Phase3)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PoisonGas")
	TObjectPtr<USoundBase> PoisonGasWarningSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PoisonGas")
	TObjectPtr<USoundBase> PoisonGasActiveLoopSound;

	// 적(아르마딜로)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Enemy|Armadillo")
	TObjectPtr<USoundBase> ArmadilloRollLoopSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Enemy|Armadillo")
	TObjectPtr<USoundBase> ArmadilloImpactSound;

	// BGM — 사운드 큐의 Virtualization Mode 는 Play When Silent 여야 한다 (IsDataValid 참고)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "BGM")
	TObjectPtr<USoundBase> BGM_MainMenu;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "BGM")
	TObjectPtr<USoundBase> BGM_Lobby;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "BGM")
	TObjectPtr<USoundBase> BGM_Tutorial;

	// 스테이지 BGM 플레이리스트 (순차 재생)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "BGM")
	TArray<TObjectPtr<USoundBase>> BGM_StagePlaylist;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "BGM")
	TObjectPtr<USoundBase> BGM_Boss;
};

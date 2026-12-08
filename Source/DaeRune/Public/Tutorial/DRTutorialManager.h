// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DRTutorialManager.generated.h"

class ADRTutorialGate;
class ADRTutorialPressurePlate;
class ADRTutorialStartTile;
class ADREnemy;
class ADRCleanserSite;
class ADRWaterSource;
class UOverlayWidgetController;
class UDRAbilitySystemComponent;
class UGameplayAbility;

// 튜토리얼 구간 열거형
UENUM(BlueprintType)
enum class ETutorialSection : uint8
{
	Section1_Parkour     UMETA(DisplayName = "Section1 Parkour"),
	Section2_Combat      UMETA(DisplayName = "Section2 Combat"),
	Section3_PartCollect UMETA(DisplayName = "Section3 Part Collection"),
	Completed            UMETA(DisplayName = "Tutorial Completed")
};

// 구간 2 전투 목표 열거형
UENUM(BlueprintType)
enum class ECombatObjective : uint8
{
	None,
	Objective0_ReadCharacterInfo, // Tab 키로 캐릭터 설명창 확인
	Objective1_MeleeAttack,    // 기본 공격 5회
	Objective2_WaterPump,      // 물대포 3초
	Objective2_5_WaterRefill,  // 수원지에서 물 회복
	Objective3_SeedCannon,     // SeedCannon 동시 적중
	AllComplete
};

/**
 * 튜토리얼 전체 진행을 관리하는 중앙 액터
 * 구간/목표 상태를 추적하고, 문/발판/적/UI를 제어한다.
 */
UCLASS(Blueprintable)
class DAERUNE_API ADRTutorialManager : public AActor
{
	GENERATED_BODY()

public:
	ADRTutorialManager();

	// ========== 구간 진행 ==========

	UFUNCTION(BlueprintPure, Category = "Tutorial")
	ETutorialSection GetCurrentSection() const { return CurrentSection; }

	UFUNCTION(BlueprintPure, Category = "Tutorial")
	ECombatObjective GetCurrentObjective() const { return CurrentObjective; }

	// 발판이 밟혔을 때 호출
	UFUNCTION(BlueprintCallable, Category = "Tutorial")
	void OnPressurePlateActivated(int32 SectionIndex);

	// ========== 구간 2 전투 훈련 ==========

	// Tab 키로 캐릭터 설명창 열림 보고 (목표 0)
	UFUNCTION(BlueprintCallable, Category = "Tutorial|Combat")
	void ReportCharacterInfoOpened();

	// 샌드백 적에게 데미지 적중 시 호출 (AbilityTag로 어빌리티 구분)
	UFUNCTION(BlueprintCallable, Category = "Tutorial|Combat")
	void ReportDamageHit(const FGameplayTagContainer& AbilityTags);

	// SeedCannon 폭발 적중 수 보고
	UFUNCTION(BlueprintCallable, Category = "Tutorial|Combat")
	void ReportSeedCannonHits(int32 HitCount);

	// ========== 구간 3 부품 수집 ==========

	// 시작 타일 밟힘 보고
	UFUNCTION(BlueprintCallable, Category = "Tutorial|Parts")
	void OnStartTileActivated();

	// 부품 설치 보고
	UFUNCTION()
	void OnPartInstalledToSite(ADRCleanserSite* Site);

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;

	// ========== 에디터 설정: 문/발판 참조 ==========

	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Tutorial|References")
	TObjectPtr<ADRTutorialGate> Gate1;

	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Tutorial|References")
	TObjectPtr<ADRTutorialGate> Gate2;

	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Tutorial|References")
	TObjectPtr<ADRTutorialPressurePlate> PressurePlate1;

	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Tutorial|References")
	TObjectPtr<ADRTutorialPressurePlate> PressurePlate2;

	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Tutorial|References")
	TObjectPtr<ADRTutorialPressurePlate> PressurePlate3;

	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Tutorial|References")
	TObjectPtr<ADRTutorialStartTile> StartTile;

	// ========== 에디터 설정: 적 참조 ==========

	// 구간 2 중앙 샌드백 적 (레벨에 미리 배치)
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Tutorial|References")
	TObjectPtr<ADREnemy> DummyEnemy_Center;

	// 수원지 회복 목표 — 스폰될 수원지 클래스
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tutorial|Config")
	TSubclassOf<ADRWaterSource> WaterSourceClass;

	// 수원지 회복 목표 — 스폰 위치(레벨에 빈 액터 배치하여 지정)
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Tutorial|References")
	TObjectPtr<AActor> WaterSourceSpawnPoint;

	// 구간 3 부품 적 (레벨에 미리 배치)
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Tutorial|References")
	TArray<TObjectPtr<ADREnemy>> PartEnemies;

	// 구간 3 클렌저사이트
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Tutorial|References")
	TObjectPtr<ADRCleanserSite> TutorialCleanserSite;

	// ========== 어빌리티 부여 설정 ==========

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tutorial|Abilities")
	TSubclassOf<UGameplayAbility> ClawSwipeAbilityClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tutorial|Abilities")
	TSubclassOf<UGameplayAbility> WaterPumpAbilityClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tutorial|Abilities")
	TSubclassOf<UGameplayAbility> SeedCannonAbilityClass;

	// ========== 목표 수치 설정 ==========

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tutorial|Config")
	int32 RequiredMeleeHits = 5;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tutorial|Config")
	float RequiredWaterPumpSeconds = 3.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tutorial|Config")
	int32 RequiredSimultaneousHits = 1;

private:
	// ========== 상태 ==========

	ETutorialSection CurrentSection = ETutorialSection::Section1_Parkour;
	ECombatObjective CurrentObjective = ECombatObjective::None;

	bool bSection1Cleared = false;
	bool bSection2Cleared = false;
	bool bSection3Cleared = false;

	// 구간 3 시작 타일을 밟아 부품 수집이 시작됐다
	bool bPartCollectionStarted = false;

	int32 MeleeHitCount = 0;
	float WaterPumpAccumulatedTime = 0.f;

	UPROPERTY()
	TObjectPtr<ADRWaterSource> SpawnedWaterSource;

	// ========== 내부 함수 ==========

	void TransitionToSection(ETutorialSection NewSection);
	void TransitionToObjective(ECombatObjective NewObjective);

	void GrantAbilityToPlayer(TSubclassOf<UGameplayAbility> AbilityClass);

	void DrainPlayerWater();
	void SpawnTutorialWaterSource();
	void CleanupTutorialWaterSource();

	UFUNCTION()
	void OnTutorialWaterSourceUsed(AActor* User);

	void SetupDummyEnemy(ADREnemy* Enemy);
	void SetupPartCarriers();   // 부품 적을 스테이지1 통로의 부품 운반자로 (BeginPlay 다음 틱)
	void StopPartEnemyAI();
	void StartPartEnemyAI();

	void UpdateObjectiveUI(const FText& Title, const FText& ProgressFormat, int32 Current, int32 Max);

	// ========== 목표 대상 강조 ==========

	// 지금 목표가 가리키는 액터 — 발판 · 시작 타일 · 훈련 봇 · 수원지 · 부품을 든 적 · 떨어진 부품 · (부품을 들었으면) 클렌저사이트
	void GatherObjectiveTargets(TArray<AActor*>& OutTargets) const;

	// 대상을 다시 골라 바뀐 것만 켜고 끈다. 적이 죽어 부품이 떨어지고 플레이어가 그것을 줍는 것까지 따라가도록 타이머로 계속 부른다
	void RefreshObjectiveHighlights();

	// 외곽선(맵의 PPV_InteractOutline 이 그린다) + 바닥 목표(발판 · 시작 타일)는 판 발광
	static void SetObjectiveHighlight(AActor* Target, bool bOn);

	TArray<TWeakObjectPtr<AActor>> HighlightedTargets;
	FTimerHandle HighlightRefreshTimerHandle;

	// 마지막으로 보낸 목표 제목 — 바뀌면 "목표 완료" 연출을 틀어 위젯이 대기 중인 새 제목을 띄우게 한다
	FText LastObjectiveTitle;

	UOverlayWidgetController* GetOverlayWidgetController() const;

	// 첫 목표 UI — HUD 오버레이 컨트롤러가 준비될 때까지 잠시 간격으로 다시 시도한다
	void ShowInitialObjectiveWhenReady();
	FTimerHandle InitialObjectiveTimerHandle;
	int32 InitialObjectiveRetries = 0;
	UDRAbilitySystemComponent* GetPlayerASC() const;
};

// Copyright DaeRune


#include "Tutorial/DRTutorialManager.h"
#include "Tutorial/DRTutorialGate.h"
#include "Tutorial/DRTutorialPressurePlate.h"
#include "Tutorial/DRTutorialStartTile.h"
#include "Character/DREnemy.h"
#include "Character/DRCharacter.h"
#include "Actor/DRCleanserSite.h"
#include "Actor/DRCleanserPart.h"
#include "Actor/DRWaterSource.h"
#include "Interaction/CombatInterface.h"
#include "Rendering/DROutlineHighlightComponent.h"
#include "Rendering/DRObjectiveGlowComponent.h"
#include "EngineUtils.h"
#include "AbilitySystem/DRAbilitySystemComponent.h"
#include "AbilitySystem/DRAttributeSet.h"
#include "AbilitySystem/Abilities/DRGameplayAbility.h"
#include "AbilitySystem/DRAbilitySystemLibrary.h"
#include "DRGameplayTags.h"
#include "UI/HUD/DRHUD.h"
#include "UI/WidgetController/OverlayWidgetController.h"
#include "Game/DRTutorialGameMode.h"
#include "Player/DRPlayerController.h"
#include "Player/DRPlayerState.h"
#include "AbilitySystemInterface.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "Kismet/GameplayStatics.h"

ADRTutorialManager::ADRTutorialManager()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;   // 물대포 목표 단계에서만 켠다 (TransitionToObjective)
	PrimaryActorTick.bStartWithTickEnabled = true;
	bReplicates = true;
}

void ADRTutorialManager::BeginPlay()
{
	Super::BeginPlay();

	if (!HasAuthority()) return;

	// 구간 1은 조건 없이 클리어 가능 (발판에 도달하면 바로 통과)
	bSection1Cleared = true;

	// 샌드백 적 설정
	if (DummyEnemy_Center)
	{
		SetupDummyEnemy(DummyEnemy_Center);
	}

	// 부품 적 AI 비활성화 (시작 타일 밟기 전까지)
	StopPartEnemyAI();

	// 부품 적을 스테이지1 통로의 부품 운반자처럼 — 등에 부품, 이동 속도 절반, 죽으면 부품을 떨어뜨린다.
	// 속도 베이스는 각 적의 어트리뷰트 초기화(BeginPlay) 뒤에 고쳐야 하는데 레벨 액터의 BeginPlay 순서는 정해져 있지 않아 한 틱 미룬다
	GetWorldTimerManager().SetTimerForNextTick(this, &ADRTutorialManager::SetupPartCarriers);

	// 클렌저사이트 델리게이트 바인딩
	if (TutorialCleanserSite)
	{
		TutorialCleanserSite->ActivateSite();
		TutorialCleanserSite->OnPartInstalled.AddDynamic(this, &ADRTutorialManager::OnPartInstalledToSite);
	}

	// 초기 UI 설정 (HUD 초기화 대기)
	ShowInitialObjectiveWhenReady();

	// 목표 대상 강조 — 첫 갱신도 타이머로 미룬다 (레벨 액터의 BeginPlay 순서가 정해져 있지 않다:
	// 적은 자기 BeginPlay 에서 웨이브 외곽선을 다시 적용하며 커스텀 뎁스를 끈다)
	static constexpr float HighlightRefreshInterval = 0.15f;
	GetWorldTimerManager().SetTimer(HighlightRefreshTimerHandle, this,
		&ADRTutorialManager::RefreshObjectiveHighlights, HighlightRefreshInterval, true);
}

void ADRTutorialManager::ShowInitialObjectiveWhenReady()
{
	static constexpr float RetryInterval = 0.25f;
	static constexpr int32 MaxRetries = 40;   // 10초

	if (!GetOverlayWidgetController())
	{
		if (++InitialObjectiveRetries <= MaxRetries)
		{
			GetWorldTimerManager().SetTimer(InitialObjectiveTimerHandle, this,
				&ADRTutorialManager::ShowInitialObjectiveWhenReady, RetryInterval, false);
		}
		return;
	}

	UpdateObjectiveUI(
		NSLOCTEXT("Tutorial", "Obj_Section1", "장애물을 넘어 다음 구역으로 가시오"),
		FText::GetEmpty(), 0, 0
	);
}

void ADRTutorialManager::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!HasAuthority()) return;

	// 목표 2: WaterPump 활성 시간 누적
	if (CurrentObjective != ECombatObjective::Objective2_WaterPump) return;

	UDRAbilitySystemComponent* ASC = GetPlayerASC();
	if (!ASC) return;

	FGameplayAbilitySpec* WaterPumpSpec = ASC->FindAbilitySpecByInputTag(FDRGameplayTags::Get().InputTag_RMB);

	if (WaterPumpSpec && WaterPumpSpec->IsActive())
	{
		WaterPumpAccumulatedTime += DeltaTime;

		UpdateObjectiveUI(
			NSLOCTEXT("Tutorial", "Obj2", "훈련 봇에게 물대포 3초 공격"),
			NSLOCTEXT("Tutorial", "Obj2Fmt", "초"),
			FMath::FloorToInt(WaterPumpAccumulatedTime),
			FMath::FloorToInt(RequiredWaterPumpSeconds)
		);

		if (WaterPumpAccumulatedTime >= RequiredWaterPumpSeconds)
		{
			TransitionToObjective(ECombatObjective::Objective2_5_WaterRefill);
		}
	}
}

// ========== 구간 진행 ==========

void ADRTutorialManager::OnPressurePlateActivated(int32 SectionIndex)
{
	if (!HasAuthority()) return;

	switch (SectionIndex)
	{
	case 1:
		if (bSection1Cleared)
		{
			if (PressurePlate1) PressurePlate1->MarkActivated();
			if (Gate1) Gate1->OpenGate();
			TransitionToSection(ETutorialSection::Section2_Combat);
		}
		break;

	case 2:
		if (bSection2Cleared)
		{
			if (PressurePlate2) PressurePlate2->MarkActivated();
			if (Gate2) Gate2->OpenGate();
			TransitionToSection(ETutorialSection::Section3_PartCollect);
		}
		break;

	case 3:
		if (bSection3Cleared)
		{
			if (PressurePlate3) PressurePlate3->MarkActivated();
			TransitionToSection(ETutorialSection::Completed);   // 남은 목표가 없다 — 발판 강조도 꺼진다
			if (ADRTutorialGameMode* GM = Cast<ADRTutorialGameMode>(GetWorld()->GetAuthGameMode()))
			{
				GM->TriggerTutorialComplete();
			}
		}
		break;

	default:
		break;
	}
}

void ADRTutorialManager::TransitionToSection(ETutorialSection NewSection)
{
	CurrentSection = NewSection;

	switch (NewSection)
	{
	case ETutorialSection::Section2_Combat:
		// 구간 2 진입 시 캐릭터 설명창 확인 목표부터 시작 (Tab 누르면 첫 전투 목표로 진행)
		TransitionToObjective(ECombatObjective::Objective0_ReadCharacterInfo);
		break;

	case ETutorialSection::Section3_PartCollect:
		CurrentObjective = ECombatObjective::None;
		UpdateObjectiveUI(
			NSLOCTEXT("Tutorial", "Obj_Section3", "시작 타일을 밟아 부품 수집을 시작하세요"),
			FText::GetEmpty(), 0, 0
		);
		break;

	case ETutorialSection::Completed:
		break;

	default:
		break;
	}
}

// ========== 전투 목표 ==========

void ADRTutorialManager::TransitionToObjective(ECombatObjective NewObjective)
{
	CurrentObjective = NewObjective;

	// Tick 은 물대포 사용 시간을 재는 목표에서만 일한다
	SetActorTickEnabled(HasAuthority() && NewObjective == ECombatObjective::Objective2_WaterPump);

	switch (NewObjective)
	{
	case ECombatObjective::Objective0_ReadCharacterInfo:
		UpdateObjectiveUI(
			NSLOCTEXT("Tutorial", "Obj_ReadInfo", "tab키를 눌러 설명창을 읽고 캐릭터를 숙지하시오"),
			FText::GetEmpty(), 0, 0
		);
		break;

	case ECombatObjective::Objective1_MeleeAttack:
		// ClawSwipe 어빌리티 부여 (UI에 아이콘 표시)
		GrantAbilityToPlayer(ClawSwipeAbilityClass);
		MeleeHitCount = 0;
		UpdateObjectiveUI(
			NSLOCTEXT("Tutorial", "Obj1", "훈련 봇에게 기본 공격 5회 진행"),
			NSLOCTEXT("Tutorial", "Obj1Fmt", "적중"),
			0, RequiredMeleeHits
		);
		break;

	case ECombatObjective::Objective2_WaterPump:
		// WaterPump 어빌리티 부여 (UI에 아이콘 표시)
		GrantAbilityToPlayer(WaterPumpAbilityClass);
		WaterPumpAccumulatedTime = 0.f;
		UpdateObjectiveUI(
			NSLOCTEXT("Tutorial", "Obj2", "훈련 봇에게 물대포 3초 공격"),
			NSLOCTEXT("Tutorial", "Obj2Fmt", "초"),
			0, FMath::FloorToInt(RequiredWaterPumpSeconds)
		);
		break;

	case ECombatObjective::Objective2_5_WaterRefill:
		DrainPlayerWater();
		SpawnTutorialWaterSource();
		UpdateObjectiveUI(
			NSLOCTEXT("Tutorial", "Obj_WaterRefill", "수원지에 다가가 물을 회복하시오"),
			FText::GetEmpty(), 0, 0
		);
		break;

	case ECombatObjective::Objective3_SeedCannon:
		// SeedCannon 어빌리티 부여 (UI에 아이콘 표시)
		GrantAbilityToPlayer(SeedCannonAbilityClass);
		UpdateObjectiveUI(
			NSLOCTEXT("Tutorial", "Obj3", "씨앗 폭탄으로 훈련 봇을 맞추시오"),
			NSLOCTEXT("Tutorial", "Obj3Fmt", "적중"),
			0, RequiredSimultaneousHits
		);
		break;

	case ECombatObjective::AllComplete:
		bSection2Cleared = true;
		UpdateObjectiveUI(
			NSLOCTEXT("Tutorial", "Obj_CombatDone", "전투 훈련 완료! 발판을 밟으세요"),
			FText::GetEmpty(), 0, 0
		);
		break;

	default:
		break;
	}
}

void ADRTutorialManager::ReportCharacterInfoOpened()
{
	if (!HasAuthority()) return;

	if (CurrentObjective != ECombatObjective::Objective0_ReadCharacterInfo) return;

	TransitionToObjective(ECombatObjective::Objective1_MeleeAttack);
}

void ADRTutorialManager::ReportDamageHit(const FGameplayTagContainer& AbilityTags)
{
	const FDRGameplayTags& GameplayTags = FDRGameplayTags::Get();

	// 목표 1: ClawSwipe 적중만 카운트 (AbilityTag로 구분)
	if (CurrentObjective == ECombatObjective::Objective1_MeleeAttack)
	{
		if (!AbilityTags.HasTag(GameplayTags.Abilities_GardenRobot_ClawSwipe)) return;

		MeleeHitCount++;
		UpdateObjectiveUI(
			NSLOCTEXT("Tutorial", "Obj1", "훈련 봇에게 기본 공격 5회 진행"),
			NSLOCTEXT("Tutorial", "Obj1Fmt", "적중"),
			MeleeHitCount, RequiredMeleeHits
		);

		if (MeleeHitCount >= RequiredMeleeHits)
		{
			TransitionToObjective(ECombatObjective::Objective2_WaterPump);
		}
	}
}

void ADRTutorialManager::ReportSeedCannonHits(int32 HitCount)
{
	if (CurrentObjective != ECombatObjective::Objective3_SeedCannon) return;

	if (HitCount >= RequiredSimultaneousHits)
	{
		TransitionToObjective(ECombatObjective::AllComplete);
	}
	else
	{
		// 실패 시 현재 적중 수 표시 (재시도 유도)
		UpdateObjectiveUI(
			NSLOCTEXT("Tutorial", "Obj3", "씨앗 폭탄으로 훈련 봇을 맞추시오"),
			NSLOCTEXT("Tutorial", "Obj3Fmt", "적중"),
			HitCount, RequiredSimultaneousHits
		);
	}
}

// ========== 구간 3 부품 수집 ==========

void ADRTutorialManager::OnStartTileActivated()
{
	if (!HasAuthority()) return;

	bPartCollectionStarted = true;
	StartPartEnemyAI();

	UpdateObjectiveUI(
		NSLOCTEXT("Tutorial", "Obj_Parts", "부품을 들고 있는 적을 잡아 부품을 수집하세요"),
		FText::GetEmpty(), 0, 0
	);
}

void ADRTutorialManager::OnPartInstalledToSite(ADRCleanserSite* Site)
{
	if (!Site) return;

	int32 Installed = Site->GetInstalledPartsCount();
	UpdateObjectiveUI(
		NSLOCTEXT("Tutorial", "Obj_Install", "부품을 클렌저사이트에 설치하세요"),
		NSLOCTEXT("Tutorial", "Obj_InstallFmt", "설치 완료"),
		Installed, Site->GetRequiredPartsCount()
	);

	if (Site->IsPartInstallationComplete())
	{
		bSection3Cleared = true;
		UpdateObjectiveUI(
			NSLOCTEXT("Tutorial", "Obj_AllDone", "튜토리얼 완료! 발판을 밟으세요"),
			FText::GetEmpty(), 0, 0
		);
	}
}

// ========== 어빌리티 부여 ==========

void ADRTutorialManager::GrantAbilityToPlayer(TSubclassOf<UGameplayAbility> AbilityClass)
{
	if (!AbilityClass) return;

	UDRAbilitySystemComponent* ASC = GetPlayerASC();
	if (!ASC) return;

	FGameplayAbilitySpec AbilitySpec(AbilityClass, 1);
	if (const UDRGameplayAbility* DRAbility = Cast<UDRGameplayAbility>(AbilitySpec.Ability))
	{
		AbilitySpec.GetDynamicSpecSourceTags().AddTag(DRAbility->StartupInputTag);
		ASC->GiveAbility(AbilitySpec);
	}

	// BroadcastAbilityInfo가 일찍 return하지 않도록 플래그 설정
	ASC->bStartupAbilitiesGiven = true;

	// UI 아이콘 갱신
	ASC->AbilitiesGivenDelegate.Broadcast();

	if (UOverlayWidgetController* WC = GetOverlayWidgetController())
	{
		WC->BroadcastAbilityInfo();
	}
}

// ========== 수원지 회복 목표 ==========

void ADRTutorialManager::DrainPlayerWater()
{
	UDRAbilitySystemComponent* ASC = GetPlayerASC();
	if (!ASC) return;

	const UDRAttributeSet* AS = Cast<UDRAttributeSet>(ASC->GetAttributeSet(UDRAttributeSet::StaticClass()));
	if (!AS) return;

	ASC->SetNumericAttributeBase(AS->GetWaterAttribute(), 0.f);
}

void ADRTutorialManager::SpawnTutorialWaterSource()
{
	if (!WaterSourceClass || !WaterSourceSpawnPoint) return;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

	SpawnedWaterSource = GetWorld()->SpawnActor<ADRWaterSource>(
		WaterSourceClass,
		WaterSourceSpawnPoint->GetActorLocation(),
		WaterSourceSpawnPoint->GetActorRotation(),
		SpawnParams
	);

	if (SpawnedWaterSource)
	{
		SpawnedWaterSource->OnWaterSourceUsedDelegate.AddDynamic(this, &ADRTutorialManager::OnTutorialWaterSourceUsed);
	}
}

void ADRTutorialManager::CleanupTutorialWaterSource()
{
	if (IsValid(SpawnedWaterSource))
	{
		SpawnedWaterSource->OnWaterSourceUsedDelegate.RemoveDynamic(this, &ADRTutorialManager::OnTutorialWaterSourceUsed);
		SpawnedWaterSource->Destroy();
	}
	SpawnedWaterSource = nullptr;
}

void ADRTutorialManager::OnTutorialWaterSourceUsed(AActor* User)
{
	if (!HasAuthority()) return;
	if (CurrentObjective != ECombatObjective::Objective2_5_WaterRefill) return;

	CleanupTutorialWaterSource();
	TransitionToObjective(ECombatObjective::Objective3_SeedCannon);
}

// ========== 적 설정 ==========

void ADRTutorialManager::SetupDummyEnemy(ADREnemy* Enemy)
{
	if (!Enemy) return;

	Enemy->bIsTutorialDummy = true;
	Enemy->TutorialManagerRef = this;
}

void ADRTutorialManager::SetupPartCarriers()
{
	// BP_Dog_WithPart 는 2026-06 페이즈1·2 통합 때 "부품 들고 도망치는 적"에서 일반 개(부품 없음)로 바뀌었고
	// 스테이지1은 페이즈1이 런타임에 운반자를 정한다 — 튜토리얼은 아무도 안 정해 부품 없는 개만 남아 있었다
	for (ADREnemy* Enemy : PartEnemies)
	{
		if (IsValid(Enemy))
		{
			Enemy->BecomePartCarrier();   // 부품 클래스는 적의 PartActorClass 그대로 (스테이지1 페이즈1과 같은 BP_Part)
		}
	}
}

void ADRTutorialManager::StopPartEnemyAI()
{
	for (ADREnemy* Enemy : PartEnemies)
	{
		if (!Enemy) continue;

		// 시작 타일 밟기 전까지 무적 처리 (데미지 받음 차단)
		Enemy->bIsTutorialDummy = true;

		if (AAIController* AIC = Cast<AAIController>(Enemy->GetController()))
		{
			if (UBrainComponent* Brain = AIC->GetBrainComponent())
			{
				Brain->StopLogic(TEXT("Tutorial: Waiting for StartTile"));
			}
		}
	}
}

void ADRTutorialManager::StartPartEnemyAI()
{
	for (ADREnemy* Enemy : PartEnemies)
	{
		if (!Enemy) continue;

		// 무적 해제 (정상 데미지 적용 가능)
		Enemy->bIsTutorialDummy = false;

		if (AAIController* AIC = Cast<AAIController>(Enemy->GetController()))
		{
			if (UBrainComponent* Brain = AIC->GetBrainComponent())
			{
				Brain->RestartLogic();
			}
		}
	}
}

// ========== UI ==========

void ADRTutorialManager::UpdateObjectiveUI(const FText& Title, const FText& ProgressFormat, int32 Current, int32 Max)
{
	UOverlayWidgetController* WC = GetOverlayWidgetController();
	if (!WC) return;

	// 목표 위젯(WBP_PhaseObjective)은 제목이 이미 떠 있으면 새 제목을 대기에만 두고 "목표 완료" 연출(OnObjectiveCompleted)이
	// 끝날 때 띄운다. 스테이지는 페이즈 끝 · 서브 목표 교체 때 그 연출이 오지만 튜토리얼은 아무도 틀지 않아
	// 첫 목표 제목이 끝까지 남고 진행 숫자만 바뀌었다 → 제목이 바뀌면 여기서 튼다 (스테이지 서브 목표와 같은 방식)
	const bool bTitleChanged = !LastObjectiveTitle.IsEmpty() && !Title.EqualTo(LastObjectiveTitle);
	LastObjectiveTitle = Title;

	// 스테이지와 동일한 형식: Title + ProgressFormat(라벨), 숫자는 별도 전달
	WC->OnObjectiveTextChanged.Broadcast(Title, ProgressFormat);
	WC->OnObjectiveProgressChanged.Broadcast(Current, Max);
	// Max==0인 경우(진행 숫자가 무의미한 단계) 진행도 텍스트 숨김
	WC->OnObjectiveProgressVisibilityChanged.Broadcast(Max > 0);

	if (bTitleChanged)
	{
		WC->OnObjectiveCompleted.Broadcast();
	}
}

// ========== 목표 대상 강조 ==========

void ADRTutorialManager::GatherObjectiveTargets(TArray<AActor*>& OutTargets) const
{
	switch (CurrentSection)
	{
	case ETutorialSection::Section1_Parkour:
		OutTargets.Add(PressurePlate1.Get());
		break;

	case ETutorialSection::Section2_Combat:
		switch (CurrentObjective)
		{
		case ECombatObjective::Objective1_MeleeAttack:
		case ECombatObjective::Objective2_WaterPump:
		case ECombatObjective::Objective3_SeedCannon:
			OutTargets.Add(DummyEnemy_Center.Get());
			break;

		case ECombatObjective::Objective2_5_WaterRefill:
			OutTargets.Add(SpawnedWaterSource.Get());
			break;

		case ECombatObjective::AllComplete:
			OutTargets.Add(PressurePlate2.Get());
			break;

		default:   // 설명창(Tab) 목표는 가리킬 액터가 없다
			break;
		}
		break;

	case ETutorialSection::Section3_PartCollect:
		if (bSection3Cleared)
		{
			OutTargets.Add(PressurePlate3.Get());
		}
		else if (!bPartCollectionStarted)
		{
			OutTargets.Add(StartTile.Get());
		}
		else
		{
			// 부품을 든 적 → 죽으면 바닥에 떨어진 부품 → 주워 들면 클렌저사이트
			for (ADREnemy* Enemy : PartEnemies)
			{
				if (IsValid(Enemy) && Enemy->HasPart() && !ICombatInterface::Execute_IsDead(Enemy))
				{
					OutTargets.Add(Enemy);
				}
			}

			for (TActorIterator<ADRCleanserPart> It(GetWorld()); It; ++It)
			{
				if (!It->IsCarriedNow())
				{
					OutTargets.Add(*It);
				}
			}

			const APlayerController* PC = GetWorld()->GetFirstPlayerController();
			const ADRCharacter* Player = PC ? Cast<ADRCharacter>(PC->GetPawn()) : nullptr;
			if (Player && Player->IsCarryingPart())
			{
				OutTargets.Add(TutorialCleanserSite.Get());
			}
		}
		break;

	default:
		break;
	}
}

void ADRTutorialManager::RefreshObjectiveHighlights()
{
	TArray<AActor*> Targets;
	GatherObjectiveTargets(Targets);
	Targets.RemoveAll([](const AActor* Target) { return !IsValid(Target); });

	// 목표에서 빠진 대상은 끄고 (이미 사라진 대상 — 쓴 수원지 · 설치한 부품 — 은 건너뛴다)
	for (const TWeakObjectPtr<AActor>& Highlighted : HighlightedTargets)
	{
		AActor* Actor = Highlighted.Get();
		if (Actor && !Targets.Contains(Actor))
		{
			SetObjectiveHighlight(Actor, false);
		}
	}

	// 새로 목표가 된 대상만 켠다
	for (AActor* Target : Targets)
	{
		if (!HighlightedTargets.Contains(Target))
		{
			SetObjectiveHighlight(Target, true);
		}
	}

	HighlightedTargets.Reset();
	for (AActor* Target : Targets)
	{
		HighlightedTargets.Add(Target);
	}
}

void ADRTutorialManager::SetObjectiveHighlight(AActor* Target, bool bOn)
{
	// 외곽선 — 맵의 PPV_InteractOutline(MI_PP_InteractOutline)이 스텐실 10 의 보이는 가장자리를 금색으로 칠한다
	UDROutlineHighlightComponent::ApplyTo(Target, bOn);

	// 발판 · 시작 타일은 바닥에 납작해 외곽선이 가는 선뿐이다 → 판 자체도 숨 쉬듯 빛낸다
	if (UDRObjectiveGlowComponent* Glow = Target->FindComponentByClass<UDRObjectiveGlowComponent>())
	{
		Glow->SetGlowing(bOn);
	}
}

UOverlayWidgetController* ADRTutorialManager::GetOverlayWidgetController() const
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC) return nullptr;

	ADRHUD* HUD = Cast<ADRHUD>(PC->GetHUD());
	if (!HUD) return nullptr;

	// ★이미 만들어진 컨트롤러만 쓴다★ — 생성용 게터에 빈 ASC 를 넘기면 오버레이 초기화 전에 불렸을 때
	// ASC 없는 컨트롤러가 만들어져 바인딩에서 터지고, 그 고장 난 컨트롤러가 이후 InitOverlay 에 재사용된다.
	// 아직 없으면(오버레이 초기화 전) null — 호출자는 다음 갱신 때 다시 시도한다.
	return HUD->GetOverlayWidgetControllerCached();
}

UDRAbilitySystemComponent* ADRTutorialManager::GetPlayerASC() const
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC) return nullptr;

	APawn* Pawn = PC->GetPawn();
	if (!Pawn) return nullptr;

	IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(Pawn);
	if (!ASI) return nullptr;

	return Cast<UDRAbilitySystemComponent>(ASI->GetAbilitySystemComponent());
}

// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Character/DRCharacter.h"
#include "Interaction/DRInteractable.h"
#include "DRRobotVacuumCharacter.generated.h"

class ADREnemy;
class UAnimMontage;
class USphereComponent;
class UStaticMeshComponent;
class UAudioComponent;
class USoundBase;

/** 돌진 충돌 델리게이트 — 캐릭터(C++)가 충돌만 감지하고 데미지 처리는 GA가 담당 (Armadillo FOnRollImpact 패턴) */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnDashImpact, AActor*, HitActor, const FHitResult&, Hit);

/**
 * 로봇 청소기 플레이어 캐릭터 (Plan3)
 * - 패시브: 다른 플레이어가 F키로 탑승 (마운트 측 상태 관리)
 * - 돌진: 이동/충돌 감지는 캐릭터, 게이지/버프/데미지는 GA_VacuumDash (Armadillo 역할 분담 이식)
 * - 더블 점프: 공중 사용 플래그 관리 (Landed에서 리셋)
 */
UCLASS()
class DAERUNE_API ADRRobotVacuumCharacter : public ADRCharacter, public IDRInteractable
{
	GENERATED_BODY()

public:
	ADRRobotVacuumCharacter();
	virtual void Tick(float DeltaTime) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// 착지 시 공중 Q 사용 플래그 리셋
	virtual void Landed(const FHitResult& Hit) override;

	// 사망 시 라이더 강제 하차 + 자신이 탑승 중이면 링크 해제
	virtual void MulticastHandleDeath_Implementation(const FVector& DeathImpulse) override;

	// ========== 탑승 (마운트 측) ==========

	// 라이더가 붙는 메시 본 소켓 이름 (CombatSocket처럼 BP에서 지정).
	// 씬 컴포넌트가 아닌 본 소켓이라 청소기 애니메이션 재생 시 라이더도 함께 움직인다.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mount")
	FName RideSocketName = FName("RideSocket");

	// 내 위에 탄 캐릭터 (nullptr = 빈자리)
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Mount")
	TObjectPtr<ADRCharacter> RiderOnTop;

	// 탑승 가능 검증 (서버) — 라이더 유무/중복 탑승/순환/사망/부품/스턴 검사 (Plan3 §5.2)
	bool CanBeMountedBy(ADRCharacter* Candidate) const;

	// 탑승 실행 (서버 전용)
	void MountRider(ADRCharacter* Rider);

	// 하차 실행 (서버 전용). bLaunchOff = 폴짝 뛰어내리는 임펄스 적용 여부
	void DismountRider(bool bLaunchOff);

	// IDRInteractable — 다른 플레이어가 이 청소기를 볼 때의 화면 안내 ("탑승하기")
	virtual FText GetInteractionPromptText(const ADRCharacter* Interactor, bool& bOutUsable) const override;

	// 이 청소기에 타고 있는 사람의 화면 안내 ("내리기" — 점프키)
	const FText& GetDismountPromptText() const { return DismountPromptText; }

	// 오버랩 상태 재평가 후 로컬 PC에 감지 등록/해제.
	// 오버랩 콜백 외에 ADRCharacter::RefreshNearbyInteractions 도 부른다 — 조종이 붙기 전부터 겹쳐 있던 경우
	void RefreshMountOverlapStateFor(ADRCharacter* Character);

	// ========== 탑승 칩 (Plan5(탑승칩)) ==========

	// 내 위로 쌓인 인원(RiderOnTop 사슬 길이). 맨 아래 기준 최대 3
	int32 GetRiderCountAbove() const;

	// MountedOn 을 끝까지 내려간 청소기 (내가 맨 아래면 나)
	const ADRRobotVacuumCharacter* GetStackBottom() const;

	// 서버: ① 감속 GE 를 ★태그로★ 지우고, 맨 아래 && 칩① && 인원 > 0 이면 다시 건다 (Plan5 D-80). 몇 번 불러도 안전
	void RefreshRideLoad();

	// 서버: ③ 바로 위 탑승자를 비상 탈출시킨다 — 하차 → 둘 다 회복 → 이 청소기 탑승 금지 (Plan5 D-89)
	void EmergencyEjectRider();

	// 상하 시야각 제한 (±도) — 다른 클래스(±89)와 달리 청소기만 좁게 제한.
	// 적용은 ADRPlayerController::HandlePossessedPawnChanged (폰 교체 시 갱신, 타 캐릭터 복귀 시 기본값 복원)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Camera")
	float ViewPitchLimit = 30.f;

	// 1인칭: 아래를 볼 때 청소기 모델을 카메라와 같이 숙이지 않고 정면을 볼 때 자세로 둔다 (2026-11-26).
	// 모델이 카메라에 붙어 있어 내려다보면 청소기 헤드가 바닥을 뚫었다. 정면 · 위를 볼 때는 그대로 카메라를 따라간다
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Camera")
	bool bKeepFirstPersonMeshLevelWhenLookingDown = true;

	// ========== 돌진 (이동/충돌 담당 — GA_VacuumDash와 협업) ==========

	// 충돌 발생 시 GA에 통지 (서버에서만 브로드캐스트)
	UPROPERTY(BlueprintAssignable, Category = "Dash")
	FOnDashImpact OnDashImpact;

	// 지속 돌진이 적을 관통할 때 GA에 통지 (서버에서만, 같은 적은 DashPassThroughRehitInterval 마다) — 돌진은 멈추지 않는다
	UPROPERTY(BlueprintAssignable, Category = "Dash")
	FOnDashImpact OnDashPassThrough;

	// 지속 돌진 중 — 적을 막지 않고 관통한다(UpdateEnemyPassThrough) (RepNotify: 루프 사운드/VFX — Phase F)
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Dash")
	bool bSustainedDash = false;

	// GA가 버프 적용/해제 시 호출 (서버) — 활성 중에만 충돌 판정
	void SetDashCollisionEnabled(bool bEnabled);

	// 돌진 중 (게이지 해소 ~ 돌진 종료, 일반 · 지속 공통) — 모든 머신이 OnRep 으로 돌진 이펙트를 켜고 끈다
	UPROPERTY(ReplicatedUsing = OnRep_IsDashing, BlueprintReadOnly, Category = "Dash")
	bool bIsDashing = false;

	void SetDashing(bool bEnabled);   // 서버 전용 (GA_VacuumDash 가 해소 · 종료 · 강제 취소에서 부른다)

	UFUNCTION()
	void OnRep_IsDashing();

	// 지금 충전 · 돌진 칸 (서버가 GA 게이지를 그대로 넣는다 — 0 = 충전 막 시작 · 돌진 끝). 게이지는 소유 클라에만
	// Client RPC 로 가므로, 남의 화면 이펙트 세기를 위해 따로 복제한다
	// (이펙트는 Tick 이 이 값을 따라가므로 RepNotify 가 없다)
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Dash")
	uint8 DashStage = 0;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Dash")
	uint8 DashStageMax = 5;

	void SetDashStage(int32 Stage, int32 MaxStage);   // 서버 전용 (UDRVacuumDash::NotifyGauge)

	// ========== 돌진 이펙트 (2026-12-06 — 1인칭 = 화면 효과, 3인칭 = 몸 이펙트) ==========
	// 세기는 칸(DashStage)을 따라 DashVFXBlendTime 동안 부드럽게 오른다 — 칸마다 바람 속도 · 잔상 길이 · 밝기가 조금씩 커진다

	// 3인칭: 충전 중 흡입구(헤드 슬롯 AirShotPort)로 바람과 초록 빛 에너지가 서서히 모인다 (NS_DRFX_DashCharge, OwnerNoSee)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VFX|Dash")
	TObjectPtr<class UNiagaraComponent> DashChargeVFX;

	// 1인칭: 같은 흡입구 이펙트를 1인칭 헤드 슬롯에 — 작고 옅게, 초록 알갱이 없이 바람 · 약간의 빛만 (OnlyOwnerSee)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VFX|Dash")
	TObjectPtr<class UNiagaraComponent> DashChargeFirstPersonVFX;

	// 3인칭: 돌진 중 몸 뒤로 짧은 바람 자취 + 바닥 가까이 밀려나는 흰 먼지 (NS_DRFX_DashTrail, OwnerNoSee — 1인칭은 화면 효과)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VFX|Dash")
	TObjectPtr<class UNiagaraComponent> DashTrailVFX;

	// 1인칭 화면 효과 머티리얼 (UI) — 충전 · 돌진 중 화면 가장자리 얇은 바람 흐름 · 돌진 중 집중선 · 충돌 순간 좌우로 터지는 바람결 (UDRDashScreenWidget)
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Dash")
	TObjectPtr<class UMaterialInterface> DashScreenMaterial;

	// 이펙트 세기가 목표(충전 시작 · 칸 오름 · 돌진 끝)를 따라가는 시간 (초) — 짧으면 칸마다 툭 튄다
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Dash", meta = (ClampMin = "0.01"))
	float DashVFXBlendTime = 0.3f;

	// 1인칭 충돌 화면 효과 길이 (초) — 부딪힌 순간 화면 가운데에서 좌우로 바람결이 터져 나간다.
	// 1인칭은 충돌점이 카메라 바로 앞(약 17uu)이라 충돌 이펙트(DashImpactEffect)가 근접 페이드로 거의 지워진다
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Dash", meta = (ClampMin = "0.05"))
	float DashScreenImpactDuration = 0.3f;

	// GA가 지속 돌진 시작/종료 시 호출 (서버) — 복제 플래그 + State.RobotVacuum.SustainedDash 태그 동기화
	void SetSustainedDash(bool bEnabled);

	// ★Plan5(돌진칩)★ ② 돌진 중 아군 통과. GA 가 서버에서 켜고 끈다 → 모든 머신의 OnRep 이 이동 무시 목록을 맞춘다 (Plan5 D-115)
	UPROPERTY(ReplicatedUsing = OnRep_DashPassThroughAllies, BlueprintReadOnly, Category = "Dash")
	bool bDashPassThroughAllies = false;

	void SetDashPassThroughAllies(bool bEnabled);   // 서버 전용

	UFUNCTION()
	void OnRep_DashPassThroughAllies();

	// 돌진 충돌 소리 + 충돌 지점에서 바람이 옆으로 터지는 이펙트 (Armadillo MulticastPlayRollImpactSound 패턴 — GA가 FinishDash에서 호출).
	// Location · Normal = 부딪힌 점 · 그 면의 바깥(청소기 쪽) 법선
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayDashImpact(FVector_NetQuantize Location, FVector_NetQuantizeNormal Normal);

	// ========== 더블 점프 ==========

	// 공중 Q 사용 횟수 (서버 전용 판정 값 — 복제 불필요). Landed()에서 0 으로
	// ★Plan5(물점프칩)★ bool(bAirJumpUsed) → 횟수. 한도는 GA 의 MaxAirJumps(칩③ SkillAirUseCount +1) (Plan5 D-107)
	uint8 AirJumpsUsed = 0;

	// ========== 애님 전용 복제 플래그 (Plan3 §13.6 — ABP가 매 프레임 폴링) ==========

	// 대쉬 게이지 충전 중 (GA_VacuumDash가 서버에서 세팅) — ABP Dash_Charge 상태 전이용 + 충전 루프 사운드(OnRep)
	UPROPERTY(ReplicatedUsing = OnRep_IsDashCharging, BlueprintReadOnly, Category = "Animation")
	bool bIsDashCharging = false;

	UFUNCTION()
	void OnRep_IsDashCharging();

	// 대쉬 게이지가 가득 찬 채 충전 키를 누르고 있다 (GA_VacuumDash 가 서버에서 세팅 · 충전이 끝나면 함께 꺼진다)
	// — 충전 루프 대신 최대 충전 루프 사운드(OnRep)
	UPROPERTY(ReplicatedUsing = OnRep_IsDashChargeFull, BlueprintReadOnly, Category = "Animation")
	bool bIsDashChargeFull = false;

	UFUNCTION()
	void OnRep_IsDashChargeFull();

	// 더블 점프(제트 점프) 체공 중 (GA_VacuumJetJump가 세팅, Landed()에서 해제)
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Animation")
	bool bIsJetJumping = false;

	// 제트 점프 발동 횟수 카운터 (서버 전용 증가, 랩어라운드 무해).
	// FP ABP가 값 "변화"를 엣지로 감지해 Jump_Start 재진입 — bIsJetJumping은 착지까지 true 유지라
	// "지상 Q → 공중 Q" 2연속에서 엣지가 안 생기므로 이 카운터가 필요 (Plan5 §4.6)
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Animation")
	uint8 JetJumpCounter = 0;

	void SetDashCharging(bool bNew);   // 서버 전용 — 끄면 bIsDashChargeFull 도 끈다
	void SetDashChargeFull(bool bNew); // 서버 전용 — 충전 중일 때만 켜진다
	void SetJetJumping(bool bNew);     // 서버 전용

	// ========== 사운드 ==========
	// 재생 경로 두 가지:
	//  - 예측형(공격 · 점프 · 제트 점프): 입력 머신이 바로 재생하고, 서버가 나머지 머신에 멀티캐스트한다 (소유 클라는 건너뜀)
	//  - 상태형(돌진 충전 · 최대 충전 · 돌진 중 · 공격 충전 · 걷기): 복제 플래그 / 이동 상태를 보고 각 머신이 루프를 켜고 끈다

	// 공기탄 발사음 — GA_VacuumAirShot 이 ReleaseAndFire 에서 (클라 · 서버 인스턴스 모두) 부른다
	void PlayAirShotSound(bool bEnhanced);

	// 공기탄 충전음 켜기/끄기 — GA_VacuumAirShot 이 충전 시작 · 발사 · 종료에서 (클라 · 서버 인스턴스 모두) 부른다
	void SetAttackChargingSound(bool bCharging);

	// 제트 점프음 — GA_VacuumJetJump 가 발동 확정(Commit) 뒤 (클라 · 서버 인스턴스 모두) 부른다
	void PlayJetJumpSound();

	// 돌진 브레이크음 (서버 전용 — GA_VacuumDash::OnBrakePressed)
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayDashBrakeSound();

	// ========== FP 애니메이션 (Plan5 §5.2) ==========

	// 돌진 종료 FP 몽타주 — S 브레이크 급정거 (BP_DRVacuumCleaner에서 AM_FP_VC_Dash_Stop 지정)
	UPROPERTY(EditDefaultsOnly, Category = "Dash|Animation")
	TObjectPtr<UAnimMontage> FPDashStopMontage;

	// 돌진 충돌 FP 몽타주 — 일반/지속 돌진 충돌 공통 (AM_FP_VC_Crush 지정)
	UPROPERTY(EditDefaultsOnly, Category = "Dash|Animation")
	TObjectPtr<UAnimMontage> FPDashCrushMontage;

	// 서버(GA FinishDash) → 소유 클라: FP 메시에 돌진 종료 몽타주 재생.
	// Reliable — 1회성 저빈도 연출이지만 유실 시 FP만 뻣뻣하게 남아 눈에 띔
	UFUNCTION(Client, Reliable)
	void ClientPlayDashEndFPMontage(bool bFromImpact);

	// ========== FP 기준 발사 (Plan5 §6) ==========

	// 공기탄 발사 기준 소켓 — FP 메시 청소기 헤드 앞면의 슬롯(발사구).
	// 2026-12-06: 헤드 뒤 위쪽의 옛 "Muzzle" 에서 쏘아 1인칭에서 바람이 헤드 위로 솟아 나왔다 → 슬롯 "AirShotPort"(CleanerHead 뼈)
	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	FName FPMuzzleSocketName = FName("AirShotPort");

	// 3인칭 메시의 같은 슬롯 — 남의 화면에서 공기탄 이펙트가 시작하는 자리 (헤드가 FP 보다 80uu 넘게 뒤에 있다)
	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	FName TPMuzzleSocketName = FName("AirShotPort");

	// CombatSocket.LeftHand(GA_VacuumAirShot의 FireSocketTag) 요청을 FP 메시 슬롯으로 라우팅
	// — 발사 위치/반동 기준을 1인칭 모델에 맞춤 (GetAirShotSpawnLocation)
	virtual FVector GetCombatSocketLocation_Implementation(const FGameplayTag& MontageTag) override;

	// 이 머신 화면에 보이는 공기탄 발사구 — 내 1인칭이면 FP 헤드 슬롯, 아니면 3인칭 헤드 슬롯.
	// 공기탄 비행 이펙트가 여기서 시작해 투사체로 따라붙는다 (ADRVacuumAirProjectile)
	FVector GetAirShotPortLocation() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ★Plan5(탑승칩)★ 로드아웃 변경 · 빙의 때 ① 감속을 다시 맞춘다 (Plan5 D-81)
	virtual void OnUpgradeEffectsRefreshed() override;
	virtual void RefreshTagDrivenVFX() override;

	// 캡슐 충돌 콜백 — 돌진 충돌 감지 (서버 전용 판정)
	UFUNCTION()
	void OnCapsuleHit(UPrimitiveComponent* HitComponent, AActor* OtherActor,
	                  UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	// 탑승 감지 오버랩 콜백 — 로컬 PC에 감지 후보 등록/해제 (부품 DetectionSphere 패턴)
	UFUNCTION()
	void OnMountDetectionBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	                                  UPrimitiveComponent* OtherComp, int32 OtherBodyIndex,
	                                  bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void OnMountDetectionEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	                                UPrimitiveComponent* OtherComp, int32 OtherBodyIndex);

	// 근접 감지 스피어 — 부품 감지 패턴과 동일 (PC가 후보 등록, Phase B에서 오버랩 바인딩)
	UPROPERTY(VisibleAnywhere, Category = "Mount")
	TObjectPtr<USphereComponent> MountDetectionSphere;

	// 화면 상호작용 안내 — 이 청소기를 볼 때 (F = 탑승)
	UPROPERTY(EditDefaultsOnly, Category = "Mount")
	FText MountPromptText;

	// 화면 상호작용 안내 — 이 청소기에 타고 있을 때 (점프키 = 하차)
	UPROPERTY(EditDefaultsOnly, Category = "Mount")
	FText DismountPromptText;

	// 서버: 돌진 버프 활성 중에만 충돌 판정 (1회 발화 후 스스로 해제)
	bool bDashCollisionArmed = false;

	// 돌진 충돌 오판 방지 최소 속도 — 벽/지형(수직면)에만 적용. Pawn(적/타 플레이어) 충돌은
	// armed(돌진 중)만으로 유효하므로 이 값의 영향을 받지 않는다 (OnCapsuleHit 참고).
	// 기본 이속 550 · 최소 돌진(1칸) 순항 660 기준. 충돌 직전 갱신 속도와 충돌 프레임 속도 중 큰 쪽과 비교한다.
	UPROPERTY(EditDefaultsOnly, Category = "Dash")
	float DashImpactMinSpeed = 350.f;

	// 지속 돌진 적 관통: 같은 적에게 다시 피해를 주기까지의 시간(초). 한 번 맞은 적은 이 시간이 지난 뒤
	// 다시 부딪혀야 또 맞는다 — 계속 겹쳐 있으면 이 간격마다 맞는다
	UPROPERTY(EditDefaultsOnly, Category = "Dash", meta = (ClampMin = "0.0"))
	float DashPassThroughRehitInterval = 1.f;

	// 돌진 충돌 임팩트 사운드 (SC_VacuumCrash — BP 기본값)
	UPROPERTY(EditDefaultsOnly, Category = "Dash")
	TObjectPtr<USoundBase> DashImpactSound;

	// 돌진 충돌 지점에서 바람이 옆으로 터지는 짧은 타격 (NS_DRFX_DashImpact, +X = 면 법선) · 비우면 없음
	UPROPERTY(EditDefaultsOnly, Category = "Dash")
	TObjectPtr<class UNiagaraSystem> DashImpactEffect;

	// ---------- 사운드 (BP_DRVacuumCleaner 기본값으로 지정) ----------

	UPROPERTY(EditDefaultsOnly, Category = "Sound")
	TObjectPtr<USoundBase> AttackSound;            // 공기탄 0~2단계

	UPROPERTY(EditDefaultsOnly, Category = "Sound")
	TObjectPtr<USoundBase> AttackEnhancedSound;    // 공기탄 최종 단계(강화탄)

	UPROPERTY(EditDefaultsOnly, Category = "Sound")
	TObjectPtr<USoundBase> AttackChargingSound;    // 공기탄 충전 (1회 재생, 놓으면 끊김)

	UPROPERTY(EditDefaultsOnly, Category = "Sound")
	TObjectPtr<USoundBase> DashChargingSound;      // 돌진 게이지 충전 (루프)

	UPROPERTY(EditDefaultsOnly, Category = "Sound")
	TObjectPtr<USoundBase> DashFullChargeSound;    // 돌진 게이지 최대 — 놓을 때까지 (루프, 충전 루프 대신)

	UPROPERTY(EditDefaultsOnly, Category = "Sound")
	TObjectPtr<USoundBase> DashStartSound;         // 돌진 시작 1회

	UPROPERTY(EditDefaultsOnly, Category = "Sound")
	TObjectPtr<USoundBase> DashLoopSound;          // 돌진 중 (루프)

	UPROPERTY(EditDefaultsOnly, Category = "Sound")
	TObjectPtr<USoundBase> DashBrakeSound;         // S 브레이크

	UPROPERTY(EditDefaultsOnly, Category = "Sound")
	TObjectPtr<USoundBase> JumpSound;              // 일반 점프 (스페이스)

	UPROPERTY(EditDefaultsOnly, Category = "Sound")
	TObjectPtr<USoundBase> JetJumpSound;           // 더블 점프 스킬 (Q)

	UPROPERTY(EditDefaultsOnly, Category = "Sound")
	TObjectPtr<USoundBase> WalkSound;              // 지면 이동 중 (루프)

	// 이보다 느리면 걷기 소리를 끈다 (수평 속도)
	UPROPERTY(EditDefaultsOnly, Category = "Sound", meta = (ClampMin = "0.0"))
	float WalkSoundMinSpeed = 50.f;

#if WITH_EDITOR
	// 에셋 기본값(예전 생성자 하드코딩 경로 → BP 기본값)이 비었는지 저장 · 데이터 검증 때 알린다
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

	// 일반 점프 — 소유 클라 · 서버에서 불린다 (시뮬 프록시는 서버 멀티캐스트로 듣는다)
	virtual void OnJumped_Implementation() override;

private:
	// ★Plan5(탑승칩)★ 서버: 탑승 · 하차 직후 — Rider(청소기면) + 나부터 맨 아래까지 RefreshRideLoad (Plan5 D-81 · T-85)
	void RefreshRideLoadsAfterLinkChange(ADRCharacter* Rider);

	// ★Plan5(돌진칩)★ 이 머신에서 "서로 이동 무시"로 넣은 아군 — 끌 때 정확히 이것만 되돌린다 (이동 무시는 복제되지 않는다)
	TArray<TWeakObjectPtr<ADRCharacter>> PassThroughAllies;

	// ★Plan5(돌진칩)★ 내 캡슐 ↔ 아군 캡슐을 서로 IgnoreActorWhenMoving (켜기 · 끄기 공통, 이 머신에서만)
	void ApplyAllyPassThrough(bool bEnable);

	// 내 캡슐 ↔ Other 캡슐 서로 이동 무시 켜기/끄기 (이 머신에서만 — 이동 무시는 복제되지 않는다)
	void SetMutualMoveIgnore(ACharacter* Other, bool bIgnore);

	// ---------- 지속 돌진 적 관통 ----------

	// 이 머신에서 "서로 이동 무시"로 넣은 적 — 지속 돌진이 끝나면 이것만 되돌린다
	TSet<TWeakObjectPtr<ADREnemy>> PassThroughEnemies;

	// 서버: 이번 지속 돌진에서 적마다 마지막으로 관통 피해를 통지한 시각 (월드 시간)
	TMap<TWeakObjectPtr<ADREnemy>, double> DashPassHitTimes;

	// 서버: 관통 판정 스윕의 시작점 = 지난 틱 캡슐 위치
	FVector PassThroughSweepStart = FVector::ZeroVector;
	bool bHasPassThroughSweepStart = false;

	// Tick (모든 머신): 지속 돌진이면 새로 나타난 적까지 서로 이동 무시에 넣고, 끝나면 전부 되돌린다.
	// 서버는 지난 틱 위치 → 지금 위치를 쓸어 지나간 적을 OnDashPassThrough 로 알린다
	void UpdateEnemyPassThrough();
	void AddEnemyPassThrough(ADREnemy* Enemy);
	void ClearEnemyPassThrough();

	// 서버: 그 적에게 처음이거나 마지막 관통 피해 뒤 DashPassThroughRehitInterval 이 지났으면 OnDashPassThrough 를 알린다
	void NotifyDashPassThrough(ADREnemy* Enemy, const FHitResult& Hit);

	// ---------- 사운드 ----------

	// 공기탄 충전 중 — 소유 클라는 직접 재생하므로 나머지 머신에만 복제한다 (COND_SkipOwner)
	UPROPERTY(ReplicatedUsing = OnRep_AttackCharging)
	bool bIsAttackCharging = false;

	UFUNCTION()
	void OnRep_AttackCharging();

	// 예측형 사운드: 입력 머신은 바로, 서버는 나머지 머신에 멀티캐스트
	void PlayPredictedSound(USoundBase* Sound);

	// 소유 클라(이미 직접 재생)는 건너뛴다
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayPredictedSound(USoundBase* Sound);

	// 몸에 붙여 1회 재생 (이 머신에서만)
	void PlayAttachedSound(USoundBase* Sound) const;

	// 루프 컴포넌트 켜기/끄기 (이 머신에서만). 같은 상태로 여러 번 불러도 안전
	void SetLoopSound(TObjectPtr<UAudioComponent>& Audio, USoundBase* Sound, bool bPlay);

	// 재생 중이고 페이드 아웃 중이 아니면 true
	static bool IsLoopSoundActive(const UAudioComponent* Audio);

	// 걷기 루프 갱신 (Tick)
	void UpdateWalkSound();

	// 돌진 충전 / 최대 충전 루프 갱신 (두 플래그의 OnRep 공용 — 둘 중 하나만 난다)
	void UpdateDashChargeSound();

	// 돌진 이펙트 (Tick, 보이는 머신만): 충전 · 돌진 세기를 부드럽게 따라가고, 3인칭 이펙트 · 1인칭 화면 효과에 넣는다
	void UpdateDashVFX(float DeltaTime);

	// 1인칭 화면 효과 (로컬 조종자만) — 필요할 때 만들고, 세기 0 이면 접는다
	void UpdateDashScreenEffect(float Charge, float Dash, float Stage01, float DeltaTime);

	// 지금 이펙트 세기 (0~1, 부드럽게 따라간다) — 충전 · 돌진 · 칸
	float DashChargeFX = 0.f;
	float DashMoveFX = 0.f;
	float DashStageFX = 0.f;
	// 1인칭 화면 바람 흐름 위상 (속도가 바뀌어도 튀지 않게 쌓는다) · 집중선 다시 뽑기 위상
	float DashScreenFlowPhase = 0.f;
	float DashScreenFocusPhase = 0.f;
	// 1인칭 충돌 화면 효과 경과 시간 (초, 음수 = 없음) — MulticastPlayDashImpact 가 0 으로 시작한다
	float DashScreenImpactAge = -1.f;

	UPROPERTY(Transient)
	TObjectPtr<class UDRDashScreenWidget> DashScreenWidget;

	// 1인칭 모델 수평 유지 (Tick, 로컬 조종자만) — bKeepFirstPersonMeshLevelWhenLookingDown
	void UpdateFirstPersonMeshLevel();

	// 서버: 공기탄 스폰 자리 — 그 플레이어 화면과 같은 (수평 유지한) FP 헤드 슬롯. 벽 너머면 벽 앞으로 당긴다
	FVector GetAirShotSpawnLocation() const;

	// BP 에 놓인 1인칭 모델의 카메라 기준 자세 (BeginPlay 에서 기록)
	FTransform FirstPersonMeshBaseRelative;
	bool bHasFirstPersonMeshBase = false;
	// 지금 보정된 자세를 쓰는 중 (정면으로 돌아오면 한 번 원래 자세로 되돌린다 — 시작 연출 팔 올리기와 겹치지 않게 평소엔 손대지 않는다)
	bool bFirstPersonMeshLevelApplied = false;

	// 사망 · 파괴 시 모든 루프 정지
	void StopAllLoopSounds();

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> WalkAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> DashChargeAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> DashFullChargeAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> DashLoopAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> AttackChargeAudio;
};

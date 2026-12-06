// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Character/DRCharacterBase.h"
#include "AbilitySystem/Data/CharacterClassInfo.h"
#include "Engine/NetSerialization.h"
#include "GameplayEffectTypes.h"
#include "DRCharacter.generated.h"

class UWidgetComponent;
class ADRCleanserPart;
class ADRRobotVacuumCharacter;
class UNiagaraComponent;
class UNiagaraSystem;
class UStaticMesh;
class UDRFacialExpressionComponent;
class UDRWaterCannonVFXComponent;
class UAnimMontage;
struct FGameplayEffectContextHandle;

/**
 * 플레이어 캐릭터 클래스
 */
UCLASS()
class DAERUNE_API ADRCharacter : public ADRCharacterBase
{
	GENERATED_BODY()
	
public:
	// 이동 컴포넌트를 UDRCharacterMovementComponent 로 바꾼다 (점프 중 공중 방향 전환)
	ADRCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// 플레이어 캐릭터 클래스 (EPlayerCharacterClass)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "Character Class Defaults")
	EPlayerCharacterClass PlayerCharacterClass = EPlayerCharacterClass::Gardener;

	// 서버에서 컨트롤러가 빙의될 때 호출 (서버용 GAS 초기화)
	virtual void PossessedBy(AController* NewController) override;
	// PlayerState 리플리케이션 시 호출 (클라이언트용 GAS 초기화)
	virtual void OnRep_PlayerState() override;

	// 플레이어 전용 디버프 RepNotify 함수들
	virtual void OnRep_Stunned() override;
	virtual void OnRep_Burned() override;

	// ========== 사망 애니메이션 ==========

	// 사망 시 재생할 몽타주들. 비어있으면 기존 동작(몽타주 미재생).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Death")
	TArray<TObjectPtr<UAnimMontage>> DeathMontages;

	// 사망 몽타주 재생 속도
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Death", meta = (ClampMin = "0.1"))
	float DeathMontagePlayRate = 1.0f;

	// 서버가 결정한 사망 몽타주 인덱스 (모든 머신에서 동일한 몽타주 재생)
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Combat|Death")
	int32 DeathMontageIndex = INDEX_NONE;

	// BP에서 사망 시점에 추가 연출을 붙이고 싶을 때 사용 (선택)
	UFUNCTION(BlueprintImplementableEvent, Category = "Combat|Death", meta = (DisplayName = "On Character Died"))
	void K2_OnCharacterDied();

	// 사망 처리 override (인덱스 결정 + BP 이벤트 호출)
	virtual void MulticastHandleDeath_Implementation(const FVector& DeathImpulse) override;

	// 부활 시 1인칭/3인칭 메시 가시성 원복 (Plan6 §5.9)
	virtual void MulticastHandleRevive_Implementation() override;

protected:
	// 플레이어는 오염 상태에서만 죽는다 — 부활 전에 오염을 풀어 최대 체력을 원래대로 돌린다
	virtual void PrepareRevive() override;

public:

	// 사망 상태 동기화 override (bDead가 true가 되면 몽타주 재생)
	virtual void OnRep_Dead() override;

	UFUNCTION(BlueprintCallable, Category = "Camera")
	UCameraComponent* GetFollowCamera() const { return FollowCamera; }

	// ========== 업그레이드 칩 반영 (Plan2.md 7.2 / 8.4) ==========

	// 장착 칩 수치를 캐릭터에 반영한다. 멱등이라 몇 번 호출해도 안전하다.
	//  - 모든 머신: 컨테이너 체력 재계산 (컨테이너 UI 가 클라에서도 맞아야 하므로)
	//  - 서버: GE_Upgrade_Stats 재적용 (MaxHealth / MaxWater / MoveSpeed)
	// 반드시 InitializeDefaultAttributes() 이후에 호출해야 한다
	// (InitializePlayerDefaultAttributes 가 활성 GE 를 제거하고 BaseValue 를 0으로 리셋한다).
	void RefreshUpgradeEffects();

	// ========== 코스메틱 외형 (Plan(옷장) D-6 · D-7) ==========

	/**
	 * 카테고리별 스킨 4종을 이 캐릭터에 반영한다. ★멱등★ — 몇 번 호출해도 안전하다.
	 *
	 * 부착물 컴포넌트는 ★복제하지 않는다★. 각 머신이 자기 목록을 보고 로컬로 만든다.
	 * 그래서 이 함수는 인게임(복제된 PlayerState) · 대기실 디스플레이 · 옷장 3D 프리뷰가
	 * 전부 공유하는 단일 적용 경로다.
	 *
	 * 메시/머티리얼은 비동기로 로드되므로 적용이 한두 프레임 늦을 수 있다.
	 * @param SkinIds 길이가 EDRCosmeticCategory::Count 여야 한다. 짧으면 없는 칸은 비어 있는 것으로 본다.
	 */
	void ApplyCosmeticSkins(const TArray<FName>& SkinIds);

	// 마지막으로 적용한 목록으로 다시 적용한다.
	// ★부활 직후 반드시 호출해야 한다★ — Dissolve 가 본체 머티리얼 슬롯 0 을 덮어쓰기 때문이다.
	void RefreshSkinVisuals();

	// 지금 적용돼 있는 목록 (디버그/재적용용)
	const TArray<FName>& GetAppliedSkins() const { return AppliedSkinIds; }

	/**
	 * ★대기실 디스플레이 캐릭터 전용★ — 서버가 그 플레이어의 PlayerState 옷 목록을 실어 보낸다 (Plan(옷장) M5 · T-24).
	 * 디스플레이 캐릭터는 아무도 빙의하지 않아 PlayerState 가 없으므로 M3 경로(PossessedBy · OnRep_PlayerState)를 못 탄다.
	 * 서버 전용. 리슨 호스트에서는 RepNotify 가 안 불리므로 서버에서 바로 입힌다 (T-23).
	 */
	void SetDisplaySkinIds(const TArray<FName>& InSkinIds);

	/**
	 * 부착물의 가시성 플래그를 부모 메시와 맞춘다.
	 *
	 * ★UpdateMeshVisibility() / SetWaitingRoomVisibility() 가 부모 메시의 플래그를 뒤집으므로
	 *   그 두 곳에서 반드시 함께 호출해야 한다★ — 안 하면 대기실에서 자기 모자가 안 보이거나
	 *   1인칭 전환 시 부착물만 남는다.
	 */
	void SyncCosmeticVisibility();

	// 컨테이너 시스템 설정
	UPROPERTY(EditDefaultsOnly, Category = "Container System")
	int32 NumContainers = 4;

	UPROPERTY(EditDefaultsOnly, Category = "Container System")
	float ContainerHealth = 100.f;

	// ========== 부품 시스템 ==========

	// 부품 보유 상태 조회
	UFUNCTION(BlueprintCallable, Category = "Part System")
	bool IsCarryingPart() const { return bIsCarryingPart; }

	// 들고 있는 부품 (없으면 null)
	class ADRCleanserPart* GetCarriedPart() const { return CarriedPart; }

	// 지금 떨어뜨릴 수 있나 — 주운 직후 PartDropCooldown 동안은 서버(DropCarriedPart)가 거절한다.
	// 화면 상호작용 안내용이다 (클라는 들게 된 순간을 OnRep_bIsCarryingPart 에서 잰다)
	bool CanDropCarriedPartNow() const;

	// 부품 획득 처리
	UFUNCTION(BlueprintCallable, Category = "Part System")
	bool PickupPart(class ADRCleanserPart* Part);

	// 부품 설치 처리
	UFUNCTION(BlueprintCallable, Category = "Part System")
	void InstallCarriedPart();

	// 부품 떨어뜨리기
	UFUNCTION(BlueprintCallable, Category = "Part System")
	void DropCarriedPart();

	// 피격 등으로 인한 강제 드롭 (드롭 쿨다운을 무시하고 즉시 부품을 내려놓음)
	void ForceDropCarriedPart();

	// 지금 겹쳐 있는 CleanserSite · CleanserPart · 청소기의 상호작용 감지를 재평가 (로컬 조종 캐릭터만)
	// - 부품 보유 상태가 바뀐 직후 (오버랩 영역 안에서 집어들기/내려놓기 시 감지가 갱신되지 않는 문제)
	// - 조종이 붙은 직후 (UDRInteractionComponent) — 컨트롤러 없이 스폰 중에 시작된 오버랩은 감지를 켜지 못했다
	void RefreshNearbyInteractions();

	// ========== 탑승 시스템 (라이더 측) ==========

	// 내가 타고 있는 로봇 청소기 (nullptr = 미탑승). 서버가 설정, RepNotify로 클라 attach/이동모드 보정.
	UPROPERTY(ReplicatedUsing = OnRep_MountedOn, BlueprintReadOnly, Category = "Mount")
	TObjectPtr<ADRRobotVacuumCharacter> MountedOn;

	UFUNCTION()
	void OnRep_MountedOn();

	UFUNCTION(BlueprintCallable, Category = "Mount")
	bool IsMounted() const { return MountedOn != nullptr; }

	// ========== 열차 좌석 (Plan6 §4.9.4 / §5.7) ==========
	// 마운트 시스템을 미러링한 병렬 상태다.
	// 마운트 타입이 ADRRobotVacuumCharacter 로 고정되어 있어 일반화보다 병렬 추가가 안전하다.

	UPROPERTY(ReplicatedUsing = OnRep_SeatedOn, BlueprintReadOnly, Category = "Train")
	TObjectPtr<class ADRS2TrainCar> SeatedOn;

	UFUNCTION()
	void OnRep_SeatedOn();

	UFUNCTION(BlueprintCallable, Category = "Train")
	bool IsSeatedOnTrain() const { return SeatedOn != nullptr; }

	// 서버: 좌석에 attach + 이동 잠금 / 해제 시 원복
	void SetSeatedOn(class ADRS2TrainCar* Car);

	// 내 메시에서 탑승 접점(발바닥 등)이 되는 소켓 이름 (CombatSocket처럼 BP에서 지정).
	// 탑승 높이 결정에 이 소켓의 액터 공간 Z만 사용 — 좌우 회전 시 공전을 막기 위해 XY는 무시.
	// None이거나 소켓이 없으면 캡슐 바닥(반높이)이 탑승 소켓 위에 오도록 올린다.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mount")
	FName MountAlignSocketName = NAME_None;

	// 마운트에 attach (서버 MountRider + 클라 OnRep_MountedOn 공용).
	// 부모는 기울지 않는 청소기 캡슐(루트) — 본 소켓에 직접 붙이면 본 회전이 매 프레임
	// 라이더 회전에 합성돼 자세가 오염되므로, 소켓은 위치 기준으로만 쓴다
	// (매 프레임 위치 추적은 ADRRobotVacuumCharacter::Tick).
	void AttachToMountSocket(ADRRobotVacuumCharacter* Mount);

	// 탑승 시 소켓 위치에서 루트를 올릴 수직 오프셋 — 발(접점)이 소켓 위에 오게 한다.
	// MountAlignSocketName 소켓이 있으면 그 소켓의 액터 공간 높이, 없으면 캡슐 반높이.
	float GetMountZOffset() const;

	// 서버 전용: 피격 데미지를 마운트 링크(위/아래 1홉)로 전파 (Damage.MountShared 태그로 재전파 방지)
	void PropagateSharedDamage(float Damage, const FGameplayEffectContextHandle& SourceContext);

	// ★Plan5(탑승칩)★ 서버: Target 에게 탑승 공유 피해 1건(MountSharedDamageEffectClass · 물리 · Damage.MountShared · 소스 = 나).
	// PropagateSharedDamage 의 GE 적용부를 뽑아낸 것 — 칩② 이전분도 이 함수로 건다 (Plan5 D-83 · D-91).
	// 못 걸면(대상 사망 · ASC/GE 없음) false. Damage ≤ 0 이면 아무것도 안 하고 true
	bool ApplyMountSharedDamageTo(ADRCharacter* Target, float Damage);

	// 탑승 공유 데미지에 사용할 GE (기존 공용 GE_Damage 지정 — BP에서 설정)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mount")
	TSubclassOf<UGameplayEffect> MountSharedDamageEffectClass;

	// ========== 카메라 ==========

	// 죽음 카메라 연출
	UFUNCTION(BlueprintImplementableEvent, Category = "Death")
	void PlayDeathCameraAnimation();

	// ========== WaterPump 3P 빔 (리플리케이트 상태) ==========

	// 물대포 활성화 상태 (서버에서 설정, RepNotify로 비소유 클라이언트에서 3P 빔 관리)
	UPROPERTY(ReplicatedUsing=OnRep_WaterPumpActive, BlueprintReadOnly, Category = "Effects")
	bool bWaterPumpActive = false;

	// 물대포 빔 끝점 (서버에서 갱신, 비소유 클라이언트에서 3P 빔 위치 업데이트용)
	// VFX 끝점이라 0.1 정밀도 양자화로 충분 (NetQuantize 계열은 BlueprintType이 아니므로 BP 노출 제외)
	UPROPERTY(Replicated)
	FVector_NetQuantize10 WaterPumpBeamEndPoint = FVector::ZeroVector;

	// 물대포 사거리 (어빌리티 활성화 시 서버가 UDRWaterPump::WeaponRange 값으로 동기화)
	// 1P/3P 빔 길이 정규화가 같은 값을 쓰게 해서 타 플레이어 시점의 빔 길이 왜곡 방지
	UPROPERTY(Replicated)
	float WaterPumpWeaponRange = 1000.f;

	// 3P 빔 부착 소켓 이름 (WaterPump 어빌리티의 MuzzleSocketName과 동일하게 설정)
	UPROPERTY(EditDefaultsOnly, Category = "Effects")
	FName WaterPumpMuzzleSocket = FName("TestRightHand");

	UFUNCTION()
	void OnRep_WaterPumpActive();

	/** 물대포 물줄기 · 착탄 이펙트 — 1P 는 물대포 어빌리티가, 3P 는 OnRep_WaterPumpActive 가 켜고 끈다 */
	UDRWaterCannonVFXComponent* GetWaterCannonVFX() const { return WaterCannonVFX; }

	// ========== 1인칭/3인칭 메쉬 시스템 ==========

	// 1인칭 메쉬
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Mesh")
	TObjectPtr<USkeletalMeshComponent> FirstPersonMesh;

	// 1인칭 시점에서 보이는 부품 메시 (주인에게만 보임)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Part System")
	TObjectPtr<UStaticMeshComponent> FirstPersonPartMesh;

	// Third-person carried part visual. Hidden from the owning player.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Part System")
	TObjectPtr<UStaticMeshComponent> ThirdPersonPartMesh;

	/**
	 * ★Plan8(FP)★ 소유 클라가 FirstPersonMesh 에 트는 피격 몽타주. 비우면 FP 피격 없음(기본값).
	 * Effects.HitReact 태그가 붙을 때 재생 — GA_HitReact 가 실제로 켜질 때만 붙으므로 슈퍼아머·스킬 중 차단을 그대로 따른다 (Plan8 D-40)
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mesh|FirstPerson")
	TObjectPtr<UAnimMontage> FirstPersonHitReactMontage;

	// 메쉬 가시성 업데이트
	void UpdateMeshVisibility();

	// 1인칭 부품 메시 표시 (부품 픽업 시 호출)
	void ShowFirstPersonPart(UStaticMesh* InPartMesh);

	// 1인칭 부품 메시 숨기기 (부품 드롭/설치 시 호출)
	void HideFirstPersonPart();

	// Third-person carried part visual.
	void ShowThirdPersonPart(UStaticMesh* InPartMesh);
	void HideThirdPersonPart();
	void RefreshCarriedPartVisuals();

	// 대기실 메시 가시성 전환 (고정 카메라에서 3P 메시를 보여주기 위해)
	void SetWaitingRoomVisibility(bool bInWaitingRoom);

	// 오버헤드 닉네임 위젯 가시성 제어 (WaitingRoom에서는 숨김, FreeRoam부터 표시)
	void SetOverheadWidgetVisibility(bool bVisible);

	// 오버헤드 위젯 컴포넌트 캐시 (호출마다 GetComponents 검색 방지, BeginPlay에서 1회 수집)
	UPROPERTY()
	TArray<TObjectPtr<UWidgetComponent>> CachedOverheadWidgets;

	// ========== 표정 시스템 ==========

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Facial Expression")
	TObjectPtr<UDRFacialExpressionComponent> FacialExpressionComponent;

	// ========== 대기실 슬롯 텔레포트 ==========

	/** 서버에서 호출 → 모든 클라이언트(+서버)에서 즉시 위치 설정 (CMC 우회) */
	UFUNCTION(NetMulticast, Reliable)
	void MulticastTeleportToSlot(FVector Location, FRotator Rotation);

	// ========== 자판기 사운드 동기화 (Plan2.md §3.3) ==========

	/** 일반 공격(코인) 발사 사운드. 서버에서 호출 → 모든 클라이언트 재생.
	    Unreliable: 0.3초당 1회 발사이므로 RPC 누락 시 큰 문제 없음. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayVendingCoinShot(FVector_NetQuantize Location);

	/** 잭팟 캡슐 발사 사운드. CapsuleTier=0(Bronze)/1(Silver)/2(Gold).
	    Reliable: 잭팟은 드물고 임팩트가 큰 이벤트이므로 누락되면 어색함. */
	UFUNCTION(NetMulticast, Reliable)
	void MulticastPlayVendingCapsuleShot(uint8 CapsuleTier, FVector_NetQuantize Location);

	/** 자판기 스킬 버프 사용 사운드. Stacks에 따라 피치 증가.
	    Reliable: 1회성, Stacks가 정확히 전달되어야 함. */
	UFUNCTION(NetMulticast, Reliable)
	void MulticastPlayVendingSkillUse(uint8 NewStacks);

	/** 피격 표정 트리거. 서버에서 호출 → 모든 클라이언트에서 Heat 표정 표시.
	    Unreliable: 표정은 보조 연출이므로 1회 누락 허용. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayHitReactFacial();

protected:
	// ★Plan8(FP)★ Effects.HitReact 태그 → FP 피격 몽타주. 로컬 제어 검사는 호출 시점에 (Plan8 T-38)
	void FirstPersonHitReactTagChanged(const FGameplayTag CallbackTag, int32 NewCount);

	// ========== 공속 버프 몸 이펙트 ==========

	/**
	 * 공속 버프를 받는 동안 몸에 붙는 이펙트 — 자기 버프(Buff.VendingMachine.AttackSpeed)든
	 * 칩 ② 공유 버프(Buff.AttackSpeed.Shared)든 하나라도 있으면 켠다.
	 * 태그는 GE 가 붙이고 모든 클라로 복제되므로 버프를 받은 아군의 몸에서도 다른 사람 화면에 보인다.
	 * 본인 화면(1인칭)에서는 보이지 않는다 — 3인칭 몸과 같은 OwnerNoSee.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Buff")
	TObjectPtr<UNiagaraSystem> AttackSpeedBuffVFX;

#if WITH_EDITOR
	// 에셋 기본값(예전 생성자 하드코딩 경로 → BP 기본값)이 비었는지 저장 · 데이터 검증 때 알린다
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

	/** 이펙트를 붙일 3인칭 메시 소켓. 비우면 메시 원점(발밑) */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Buff")
	FName AttackSpeedBuffVFXSocket = NAME_None;

	/** 스택이 오를수록 버프 이펙트(몸 · 발사구 글로우)가 빨라진다 — 1스택 1배, 최대 스택에서 이 배속 */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Buff", meta = (ClampMin = "1.0"))
	float AttackSpeedBuffMaxPlayRate = 1.5f;

	// ---- 발사구 조명 (자판기 — 비우면 없음): 스택이 쌓일수록 단계적으로 밝아지고 스택이 사라질 때까지 유지 ----
	// 발사구 발광 띠(VendingMachine_YellowLight)는 원래부터 색이 포화라 세기를 올려도 화면이 안 바뀐다 — 글로우 + 점광원으로 보인다

	/** 발사구 글로우 — 3인칭(다른 사람 화면)은 3인칭 메시 소켓에, 1인칭(본인 화면)은 1인칭 메시 소켓에 붙는다 */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Buff|Port")
	TObjectPtr<UNiagaraSystem> AttackSpeedPortVFX;

	UPROPERTY(EditDefaultsOnly, Category = "VFX|Buff|Port")
	FName AttackSpeedPortSocket = NAME_None;

	UPROPERTY(EditDefaultsOnly, Category = "VFX|Buff|Port")
	FName AttackSpeedPortFirstPersonSocket = NAME_None;

	/** 1인칭 글로우 · 점광원 위치 보정(소켓 기준, 메시 배율 전) — 1인칭 포구 가운데는 화면 위 밖이라 보이는 포신 링 아래 테두리로 옮긴다 */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Buff|Port")
	FVector AttackSpeedPortFirstPersonOffset = FVector::ZeroVector;

	/** 1인칭 글로우 크기 배율 (카메라 바로 앞이라 작게) */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Buff|Port", meta = (ClampMin = "0.0"))
	float AttackSpeedPortFirstPersonScale = 0.35f;

	/**
	 * 발사구 점광원의 최대 스택 밝기(0 = 점광원 없음) — 다른 사람 화면: 발사구 둘레 몸통 · 발밑을 비춘다.
	 * 노출로 나눈 값(InverseExposureBlend 1)이라 방 밝기와 관계없이 화면에서 같은 세기 — 칸델라 그대로가 아니다.
	 * 간접광(Lumen)은 0 — 켜 두면 반사광이 방 전체를 하얗게 띄웠다(끈 뒤에도 GI 누적으로 1~2초 남음)
	 */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Buff|Port", meta = (ClampMin = "0.0"))
	float AttackSpeedPortLightMaxIntensity = 0.f;

	UPROPERTY(EditDefaultsOnly, Category = "VFX|Buff|Port", meta = (ClampMin = "0.0"))
	float AttackSpeedPortLightRadius = 100.f;

	/** 본인 화면: 점광원을 1인칭 포신 링 아래에 붙여 링만 비춘다 (3인칭 발사구 위치에 두면 앞 바닥이 화면 가득 밝아졌다) */
	UPROPERTY(EditDefaultsOnly, Category = "VFX|Buff|Port", meta = (ClampMin = "0.0"))
	float AttackSpeedPortFirstPersonLightMaxIntensity = 0.f;

	UPROPERTY(EditDefaultsOnly, Category = "VFX|Buff|Port", meta = (ClampMin = "0.0"))
	float AttackSpeedPortFirstPersonLightRadius = 60.f;

	UPROPERTY(EditDefaultsOnly, Category = "VFX|Buff|Port")
	FLinearColor AttackSpeedPortLightColor = FLinearColor(1.f, 0.72f, 0.3f);

	/**
	 * 공속 버프 스택(자기 + 공유)과 그 한도 — 서버가 버프가 있는 동안 0.1초마다 ASC 에서 읽어 복제한다.
	 * 플레이어 ASC 는 Mixed 라 GE(스택)는 소유 클라에만 가고 다른 클라는 태그만 받는다 — 3인칭 단계 표시는 이 값으로
	 */
	UPROPERTY(ReplicatedUsing = OnRep_AttackSpeedBuffStacks)
	uint8 AttackSpeedBuffStacks = 0;

	UPROPERTY(ReplicatedUsing = OnRep_AttackSpeedBuffStacks)
	uint8 AttackSpeedBuffMaxStacks = 0;

	UFUNCTION()
	void OnRep_AttackSpeedBuffStacks();

	// 서버: ASC 의 스택을 복제값에 옮긴다 (바뀌었으면 이 머신에도 바로 반영)
	void UpdateAttackSpeedBuffStacks();

	// 모든 머신: 복제된 스택으로 버프 이펙트 속도 · 발사구 글로우 · 점광원을 맞춘다
	void ApplyAttackSpeedBuffLevel();

	FTimerHandle AttackSpeedStackPollTimer;

	void AttackSpeedBuffTagChanged(const FGameplayTag CallbackTag, int32 NewCount);
	virtual void RefreshTagDrivenVFX() override;

	// ========== 회복음 (DA_SoundData.PlayerHealSound) ==========
	// 체력이 오르면 모든 머신이 이 캐릭터 몸에서 낸다 — 힐 · 자연 회복 · 칩 · 탑승 사출 등 어떤 회복이든 체력 어트리뷰트 변화로 본다.
	// 회복이 아닌 상승은 뺀다: 같은 프레임에 최대 체력이 바뀐 것(칩 · 오염의 최대 체력 조정 · 만피 채우기), 0 에서 오른 것(시작 · 부활 초기화).

	// 이만큼(최대 체력 비율) 이상 한 번에 차면 늘 낸다 (0.1 = 10%)
	UPROPERTY(EditDefaultsOnly, Category = "Sound|Heal", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HealSoundBigHealFraction = 0.1f;

	// 그보다 작은 회복은 직전 회복에서 이 시간(초)이 지났을 때만 낸다 — 1초마다 차는 자연 회복은 시작할 때 한 번만 난다
	UPROPERTY(EditDefaultsOnly, Category = "Sound|Heal", meta = (ClampMin = "0.0"))
	float HealSoundQuietTime = 2.f;

	// 회복음끼리 최소 간격(초) — 같은 순간 여러 힐이 겹쳐도 한 번
	UPROPERTY(EditDefaultsOnly, Category = "Sound|Heal", meta = (ClampMin = "0.0"))
	float HealSoundMinInterval = 0.3f;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// 사망 몽타주가 이미 재생되었는지 (멀티캐스트와 RepNotify가 둘 다 도착해도 1회만 재생)
	bool bDeathMontagePlayed = false;

	// 사망 몽타주 재생 실제 구현 (모든 머신에서 호출 가능, 내부에서 중복 방지)
	virtual void PlayDeathMontage_Internal();

	// UPlayerCharacterClassInfo 기반 어트리뷰트 초기화
	virtual void InitializeDefaultAttributes() const override;

	// ========== 업그레이드 칩 ==========

	// 업그레이드 스탯을 얹는 Infinite GE (SetByCaller). BP 에서 GE_Upgrade_Stats 지정.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Upgrade")
	TSubclassOf<UGameplayEffect> UpgradeStatEffectClass;

	// 업그레이드 적용 전후로 체력/물의 현재값 비율을 유지할지.
	// 스폰 시점엔 만피라 그대로 만피가 되고, 중간 재적용에서 공짜 회복이 생기지 않는다.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Upgrade")
	bool bPreserveVitalRatioOnUpgradeApply = true;

	// ★Plan5(탑승칩)★ RefreshUpgradeEffects 가 모든 머신에서 부른다. 청소기가 탑승칩① 감속 GE 를 다시 맞춘다 (Plan5 D-81)
	virtual void OnUpgradeEffectsRefreshed() {}

	// 현재 적용 중인 업그레이드 GE 핸들 (재적용 시 먼저 제거 — ASC 가 PlayerState 에 있어 리스폰 후에도 남는다)
	FActiveGameplayEffectHandle UpgradeStatEffectHandle;

	// 시너지 오라(칩 CM.Asc.Synergy) 구동 컴포넌트. 칩이 없으면 타이머가 돌지 않는다.
	// (Plan3(공용칩) §17.7)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Upgrade")
	TObjectPtr<class UDRSynergyAuraComponent> SynergyAuraComponent;

	// ========== 부품 상태 ==========

	// 부품 보유 여부
	UPROPERTY(ReplicatedUsing = OnRep_bIsCarryingPart, BlueprintReadOnly, Category = "Part System")
	bool bIsCarryingPart;

	// 들고 있는 부품
	UPROPERTY(ReplicatedUsing = OnRep_CarriedPart, BlueprintReadOnly, Category = "Part System")
	TObjectPtr<class ADRCleanserPart> CarriedPart;

	// 부품 획득 시간 기록
	float LastPartPickupTime = 0.f;

	// 부품 떨어트리기 쿨다운 시간
	UPROPERTY(EditDefaultsOnly, Category = "Part System", meta = (ClampMin = "0.0", ClampMax = "5.0"))
	float PartDropCooldown = 2.0f;

	// ========== 리플리케이션 콜백 ==========

	UFUNCTION()
	void OnRep_bIsCarryingPart();

	UFUNCTION()
	void OnRep_CarriedPart();

private:
	// ========== 코스메틱 외형 (내부) ==========

	// PlayerState 에 복제된 옷 목록을 입는다 — PossessedBy / OnRep_PlayerState 공용 (Plan(옷장) M3)
	void ApplyCosmeticsFromPlayerState();

	// 대기실 디스플레이 캐릭터의 옷 (복제 — 다른 플레이어 화면에서도 같은 옷이 보인다). 인게임 폰은 비어 있다 (Plan(옷장) M5)
	UPROPERTY(ReplicatedUsing = OnRep_DisplaySkinIds)
	TArray<FName> DisplaySkinIds;

	UFUNCTION()
	void OnRep_DisplaySkinIds();

	// 로드가 끝난 뒤 실제로 컴포넌트를 만들고 머티리얼을 얹는다
	void BuildCosmeticVisuals();

	// 옷 위치를 고를 때 쓰는 "이 몸은 어느 로봇인가" — BP 클래스 기준 (Plan(옷장) D-32)
	EPlayerCharacterClass ResolveCosmeticClass() const;

	// 기존 부착물 컴포넌트를 전부 파괴한다
	void ClearCosmeticAttachments();

	// 부착 명세대로 컴포넌트 1개를 만들어 붙인다. 붙일 메시가 없으면 nullptr.
	class UMeshComponent* SpawnCosmeticAttachment(const struct FDRSkinAttachSpec& Spec,
		USkeletalMeshComponent* Parent, bool bFirstPerson);

	// 슬롯 인덱스 기반 머티리얼 오버라이드 적용
	void ApplyCosmeticMaterials(class UMeshComponent* Target,
		const TArray<struct FDRSkinMaterialOverride>& Overrides);

	// Target 의 머티리얼을 Source(=BP CDO 의 같은 컴포넌트) 값으로 되돌린다.
	// ★이 리셋이 없으면 옷을 벗어도 이전 머티리얼이 남는다★
	void ResetMeshMaterialsFrom(class UMeshComponent* Target, const class UMeshComponent* Source);

	// 지금 적용 중인 스킨 (길이 = EDRCosmeticCategory::Count)
	UPROPERTY(Transient)
	TArray<FName> AppliedSkinIds;

	// 카테고리별 부착물 컴포넌트. 런타임 생성이며 복제하지 않는다.
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UMeshComponent>> CosmeticAttachTP;

	UPROPERTY(Transient)
	TArray<TObjectPtr<class UMeshComponent>> CosmeticAttachFP;

	// 비동기 로드 핸들 + 세대 번호.
	// 로드 도중 다른 옷을 고르면 늦게 도착한 콜백이 엉뚱한 외형을 입히므로,
	// 세대가 어긋난 콜백은 버린다.
	TSharedPtr<struct FStreamableHandle> CosmeticLoadHandle;
	uint32 CosmeticApplyGeneration = 0;

	/**
	 * 사망 ~ 부활 사이에 부착물을 숨긴다 (Plan(옷장) T-3).
	 * Dissolve 는 본체 · 무기만 녹이므로 그냥 두면 모자 · 꼬리만 허공에 남는다.
	 * ★가시성을 직접 끄면 안 된다★ — SyncCosmeticVisibility / SpawnCosmeticAttachment 가 부모 메시의
	 * 가시성(사망 중에도 보임)을 그대로 복사하므로 시점 전환 한 번에 다시 켜진다. 그래서 플래그로 막는다.
	 * 로컬 상태다 — 사망/부활 멀티캐스트가 모든 머신에서 순서대로 돌아 그 둘로 켜고 끈다
	 * (bDead 는 복제 도착 순서가 멀티캐스트와 어긋날 수 있어 쓰지 않는다).
	 */
	bool bCosmeticHiddenForDeath = false;

	// 부품 드롭 실제 구현 (쿨다운 검사 없음, 권한/보유 검사는 호출부에서 수행)
	void DoDropCarriedPart();

	// 부품 보유 상태 전환 통합 처리 (서버 전용)
	// bIsCarryingPart + State.Carrying 태그 + 비주얼 + 주변 상호작용 재평가를 한곳에서 수행
	// (클라 측 태그 토글은 OnRep_bIsCarryingPart 에서)
	void SetCarryingState(bool bNewCarrying, ADRCleanserPart* Part = nullptr);

	// ========== WaterPump 물줄기 · 착탄 이펙트 ==========

	// 1P/3P 물줄기를 매 프레임 그린다 (에임 지연 곡선 · 착탄 위치) — UDRWaterCannonVFXComponent
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Effects", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDRWaterCannonVFXComponent> WaterCannonVFX;

	// 공속 버프 몸 이펙트 — 처음 켤 때 만들고 이후엔 켜고 끄기만 한다
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> AttackSpeedBuffVFXComponent;

	// 발사구 조명 — 3인칭 글로우(OwnerNoSee) · 1인칭 글로우(OnlyOwnerSee, 로컬 폰만) · 점광원. 처음 켤 때 만든다
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> AttackSpeedPortVFXComponent;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> AttackSpeedPortVFXComponentFP;

	UPROPERTY(Transient)
	TObjectPtr<class UPointLightComponent> AttackSpeedPortLight;


	// GAS 초기화
	virtual void InitAbilityActorInfo() override;

	// 이동 속도 바인딩 초기화 (PossessedBy, OnRep_PlayerState에서 공통 사용)
	void InitializeMoveSpeedBinding();

	// ---------- 회복음 ----------

	// 체력 · 최대 체력 변화 바인딩 (InitializeMoveSpeedBinding 과 같은 시점 — ASC 는 PlayerState 에 있어 폰이 바뀌면 다시 묶는다)
	void InitializeHealSoundBinding();
	void OnHealthChangedForHealSound(const FOnAttributeChangeData& Data);
	void OnMaxHealthChangedForHealSound(const FOnAttributeChangeData& Data);

	// 다음 틱에 판정한다 — 서버는 최대 체력 조정의 체력 변경이 최대 체력 알림보다 먼저 온다
	void EvaluatePendingHealSound();

	float PendingHealAmount = 0.f;
	uint64 PendingHealFrame = 0;
	uint64 MaxHealthChangedFrame = 0;
	bool bHealSoundEvaluationQueued = false;

	// 묶은 직후 이 시각까지는 초기화 값 복제로 보고 내지 않는다 (월드 시간)
	double HealSoundArmedTime = 0.0;
	// 마지막 회복(크기 무관) / 마지막 회복음 시각 (월드 시간, 음수 = 없음)
	double LastHealTime = -1.0;
	double LastHealSoundTime = -1.0;

	// 카메라 시스템
	UPROPERTY(VisibleAnywhere, Category = Camera)
	TObjectPtr<class USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, Category = Camera)
	TObjectPtr<class UCameraComponent> FollowCamera;
};

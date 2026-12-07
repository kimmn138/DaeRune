// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/BoneReference.h"
#include "UObject/ObjectKey.h"
#include "DRBellBoyAnimInstance.generated.h"

/**
 * 벨보이 3인칭 애님 프록시 — 그래프가 만든 최종 포즈에서 가방 본을 바닥에 고정한다.
 *
 * 액터는 bUseControllerRotationYaw 로 시점을 따라 제자리에서 돌고, 가방은 스켈레톤의 본(루트 자식)이라
 * 내려놓은 가방(BB_Idle_3)도 몸을 따라 원을 그리며 돌았다.
 * 커브(UDRBellBoyAnimInstance::BagLockCurveName)가 1 인 동안 가방을 놓인 자리에 두고,
 * 커브가 0 으로 내려가는 동안(손이 다시 잡으러 오는 구간) 몸 둘레로 호를 그리며 손 쪽 자리로 돌아온다.
 *
 * 고정 기준은 월드가 아니라 "캐릭터가 올라탄 것"이다 — 액터가 붙은 부모(청소기 탑승 · 열차 좌석),
 * 없으면 이동 기반(움직이는 바닥), 그것도 없으면 월드. 그래야 탈 것과 함께 가방도 간다.
 */
USTRUCT()
struct FDRBellBoyAnimInstanceProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FDRBellBoyAnimInstanceProxy() = default;
	explicit FDRBellBoyAnimInstanceProxy(UAnimInstance* InAnimInstance) : FAnimInstanceProxy(InAnimInstance) {}

protected:
	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual bool Evaluate_WithRoot(FPoseContext& Output, FAnimNode_Base* InRootNode) override;

private:
	void ApplyBagLock(FPoseContext& Output);

	// ── 게임 스레드(PreUpdate)에서 채운다 ──
	FName BagBoneName;
	FName LockCurveName;
	float MaxLockDistance = 500.f;
	bool bLockAllowed = false;
	FTransform ReferenceToWorld = FTransform::Identity;	// 고정 기준(스케일 없음)
	FObjectKey ReferenceKey;

	// ── 평가 스레드 ──
	FBoneReference BagBone;
	uint16 BagBoneSerial = 0;
	bool bLocked = false;
	FTransform LockedInReference = FTransform::Identity;
	FObjectKey LockedReferenceKey;
};

/**
 * ABP_BellBoy 의 부모 클래스. 그래프는 그대로 두고 프록시만 바꾼다 (가방 고정 — 위 프록시 설명).
 * 커브는 BB_Idle_3 에 있다(손을 놓은 0.45 초 ~ 다시 잡으러 오는 2.77 초 = 1, 잡는 2.97 초 = 0).
 * 플레이어 폰(PlayerState 있음)만 고정한다 — 옷장 미리보기는 모델을 돌려 보는 것이라 가방도 같이 돈다.
 */
UCLASS(Transient, Blueprintable)
class DAERUNE_API UDRBellBoyAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** 바닥에 고정할 본 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Bag Lock")
	FName BagBoneName = TEXT("Bag");

	/** 고정 세기 커브 (0 = 애니메이션 그대로, 1 = 놓인 자리) — 레이어 블렌드는 이 커브를 기본 포즈에서만 받는다(UseBasePose) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Bag Lock")
	FName BagLockCurveName = TEXT("BagWorldLock");

	/** 놓인 자리와 애니메이션 자리가 이보다 멀어지면(순간이동 · 리스폰) 고정을 새로 잡는다 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Bag Lock", meta = (ClampMin = "0.0"))
	float BagLockMaxDistance = 500.f;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
};

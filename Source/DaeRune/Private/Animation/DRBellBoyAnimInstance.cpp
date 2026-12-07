// Copyright DaeRune


#include "Animation/DRBellBoyAnimInstance.h"
#include "Animation/AnimNodeBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"

namespace DRBellBoyBagLock
{
	// 본의 컴포넌트 공간 변환 (부모 사슬을 따라 올라가며 곱한다)
	FTransform ComponentSpaceOf(const FCompactPose& Pose, const FCompactPoseBoneIndex Index)
	{
		FTransform Result = FTransform::Identity;
		for (FCompactPoseBoneIndex Bone = Index; Bone.IsValid(); Bone = Pose.GetParentBoneIndex(Bone))
		{
			Result = Result * Pose[Bone];
		}
		return Result;
	}

	// From → To 의 수평 회전각(도, 짧은 쪽). 축 가까이라 방향이 없으면 0
	float HorizontalYawBetween(const FVector& From, const FVector& To)
	{
		const FVector2D A(From.X, From.Y);
		const FVector2D B(To.X, To.Y);
		if (A.SizeSquared() < 1.f || B.SizeSquared() < 1.f)
		{
			return 0.f;
		}
		return static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(FVector2D::CrossProduct(A, B), FVector2D::DotProduct(A, B))));
	}
}

FAnimInstanceProxy* UDRBellBoyAnimInstance::CreateAnimInstanceProxy()
{
	return new FDRBellBoyAnimInstanceProxy(this);
}

void FDRBellBoyAnimInstanceProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);

	if (const UDRBellBoyAnimInstance* Instance = Cast<UDRBellBoyAnimInstance>(InAnimInstance))
	{
		BagBoneName = Instance->BagBoneName;
		LockCurveName = Instance->BagLockCurveName;
		MaxLockDistance = Instance->BagLockMaxDistance;
	}

	// 플레이어 폰의 몸 메시만 — 다른 머신에서 보는 원격 플레이어도 PlayerState 가 있어 포함된다.
	// 옷장 미리보기 · 대기실 전시 캐릭터는 PlayerState 가 없다 (미리보기는 모델째 돌려 보는 것이라 가방도 같이 돈다)
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	const APawn* Pawn = Mesh ? Cast<APawn>(Mesh->GetOwner()) : nullptr;
	const ACharacter* Character = Cast<ACharacter>(Pawn);
	bLockAllowed = Pawn && Pawn->IsPlayerControlled() && (!Character || Character->GetMesh() == Mesh);

	// 고정 기준: 붙은 부모(청소기 탑승 · 열차 좌석) → 이동 기반(움직이는 바닥) → 월드
	const USceneComponent* Reference = nullptr;
	if (bLockAllowed)
	{
		if (const USceneComponent* Root = Pawn->GetRootComponent())
		{
			Reference = Root->GetAttachParent();
		}
		if (!Reference && Character)
		{
			Reference = Character->GetMovementBase();
		}
	}
	ReferenceToWorld = Reference
		? FTransform(Reference->GetComponentQuat(), Reference->GetComponentLocation())
		: FTransform::Identity;
	ReferenceKey = FObjectKey(Reference);
}

bool FDRBellBoyAnimInstanceProxy::Evaluate_WithRoot(FPoseContext& Output, FAnimNode_Base* InRootNode)
{
	// 링크된 레이어 등 다른 루트는 원래대로
	if (InRootNode != GetRootNode())
	{
		return FAnimInstanceProxy::Evaluate_WithRoot(Output, InRootNode);
	}

	EvaluateAnimationNode_WithRoot(Output, InRootNode);
	ApplyBagLock(Output);
	return true;
}

void FDRBellBoyAnimInstanceProxy::ApplyBagLock(FPoseContext& Output)
{
	using namespace DRBellBoyBagLock;

	const float RawWeight = LockCurveName.IsNone() ? 0.f : Output.Curve.Get(LockCurveName);
	const float Weight = FMath::SmoothStep(0.f, 1.f, FMath::Clamp(RawWeight, 0.f, 1.f));
	if (!bLockAllowed || Weight <= 0.f)
	{
		bLocked = false;
		return;
	}

	FCompactPose& Pose = Output.Pose;
	const FBoneContainer& PoseBones = Pose.GetBoneContainer();
	if (BagBone.BoneName != BagBoneName || BagBoneSerial != PoseBones.GetSerialNumber())
	{
		BagBone = FBoneReference(BagBoneName);
		BagBone.Initialize(PoseBones);
		BagBoneSerial = PoseBones.GetSerialNumber();
	}
	if (!BagBone.IsValidToEvaluate(PoseBones))
	{
		bLocked = false;
		return;
	}

	const FCompactPoseBoneIndex BagIndex = BagBone.GetCompactPoseIndex(PoseBones);
	const FCompactPoseBoneIndex ParentIndex = Pose.GetParentBoneIndex(BagIndex);
	const FTransform ParentCS = ParentIndex.IsValid() ? ComponentSpaceOf(Pose, ParentIndex) : FTransform::Identity;
	const FTransform& ComponentToWorld = GetComponentTransform();
	const FTransform AnimatedWorld = Pose[BagIndex] * ParentCS * ComponentToWorld;

	// 처음 고정 · 탈 것이 바뀜 · 순간이동이면 지금 애니메이션 자리를 놓인 자리로 잡는다
	FTransform LockedWorld = LockedInReference * ReferenceToWorld;
	if (!bLocked || LockedReferenceKey != ReferenceKey
		|| FVector::DistSquared(LockedWorld.GetLocation(), AnimatedWorld.GetLocation()) > FMath::Square(MaxLockDistance))
	{
		LockedInReference = AnimatedWorld.GetRelativeTransform(ReferenceToWorld);
		LockedReferenceKey = ReferenceKey;
		bLocked = true;
		LockedWorld = AnimatedWorld;
	}

	FTransform FinalWorld = LockedWorld;
	if (Weight < 1.f)
	{
		// 돌아오는 동안 직선으로 미끄러지면 크게 돈 뒤엔 몸을 가로지른다 → 몸(액터) 축을 중심으로 호를 그리게:
		// 놓인 자리를 애니메이션 자리 쪽으로 Yaw 만큼 돌려 둘을 섞은 뒤, 남은 각도(Yaw × Weight)만큼 되돌린다
		const FVector Pivot = GetActorTransform().GetLocation();
		const float Yaw = HorizontalYawBetween(LockedWorld.GetLocation() - Pivot, AnimatedWorld.GetLocation() - Pivot);
		const FQuat Swing(FVector::UpVector, FMath::DegreesToRadians(Yaw));
		const FQuat Unswing(FVector::UpVector, FMath::DegreesToRadians(-Yaw * Weight));

		const FVector SwungLocation = Pivot + Swing.RotateVector(LockedWorld.GetLocation() - Pivot);
		const FQuat SwungRotation = Swing * LockedWorld.GetRotation();

		const FVector Blended = FMath::Lerp(AnimatedWorld.GetLocation(), SwungLocation, Weight);
		const FQuat BlendedRotation = FQuat::Slerp(AnimatedWorld.GetRotation(), SwungRotation, Weight);

		FinalWorld.SetLocation(Pivot + Unswing.RotateVector(Blended - Pivot));
		FinalWorld.SetRotation((Unswing * BlendedRotation).GetNormalized());
		FinalWorld.SetScale3D(FMath::Lerp(AnimatedWorld.GetScale3D(), LockedWorld.GetScale3D(), Weight));
	}

	Pose[BagIndex] = FinalWorld.GetRelativeTransform(ComponentToWorld).GetRelativeTransform(ParentCS);
	Pose[BagIndex].NormalizeRotation();
}

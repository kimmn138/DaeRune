// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DRHitFeedbackSubsystem.generated.h"

class APawn;
class UCameraShakeBase;
class UPrimitiveComponent;
class USkeletalMeshComponent;

/**
 * 타격감 연출 중 이 머신에서만 도는 것 — 적 몸 번쩍임 · 히트스톱 · 카메라 흔들림. 복제하지 않는다.
 * 피격 큐(UDRGameplayCue_EnemyHit)가 머신마다 부른다.
 *
 *  - 번쩍임(모두에게): 적 스켈레탈 메시에 미리 걸어 둔 오버레이(ADREnemy::HitFlashOverlayMaterial)의
 *    Custom Primitive Data[HitFlashDataIndex] 를 세기에서 0 으로 내린다. 오버레이를 맞을 때 붙이지 않는 이유는 ADREnemy::PreRegisterAllComponents
 *  - 히트스톱(때린 사람 머신만): 내 1인칭 팔과 맞은 적 메시의 애니 재생 속도(GlobalAnimRateScale)를 잠깐 0 으로.
 *    캐릭터 시간 배율(CustomTimeDilation)은 이동 예측까지 멈춰 서버 보정이 생기므로 쓰지 않는다. 움직임(넉백)은 그대로다
 *  - 흔들림(때린 사람 카메라만): 한 프레임에 여러 마리를 맞히면(범위 공격) 가장 센 것 하나만
 *  - 콘솔: dr.HitFeedback 0/1(전체 — 피격음은 그대로) · dr.HitFeedback.HitStopScale · dr.HitFeedback.ShakeScale
 */
UCLASS()
class DAERUNE_API UDRHitFeedbackSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** 번쩍임 세기를 넣는 Custom Primitive Data 칸 — M_HitFlashOverlay 의 HitFlash 파라미터와 같은 번호 */
	static constexpr int32 HitFlashDataIndex = 0;

	/** dr.HitFeedback 이 켜져 있는가 */
	static bool IsEnabled();

	/** 대상의 오버레이 메시를 Strength(0~1)로 번쩍였다가 Duration 초 동안 0 으로 내린다 */
	void PlayHitFlash(AActor* Target, float Strength, float Duration);

	/** 때린 사람 머신 전용 — Attacker 가 이 머신의 로컬 폰일 때만 히트스톱(1인칭 팔 + 맞은 적) · 카메라 흔들림 */
	void PlayAttackerFeedback(APawn* Attacker, AActor* Victim, float HitStopDuration,
		TSubclassOf<UCameraShakeBase> ShakeClass, float ShakeScale);

	// UTickableWorldSubsystem
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FActiveFlash
	{
		TWeakObjectPtr<UPrimitiveComponent> Component;
		double StartTime = 0.0;
		float Strength = 0.f;
		float Duration = 0.f;

		float GetValue(double Now) const;
	};

	struct FFrozenMesh
	{
		TWeakObjectPtr<USkeletalMeshComponent> Mesh;
		double EndTime = 0.0;
		float SavedRate = 1.f;
	};

	/** 애니를 EndTime 까지 멈춘다. 이미 멈춰 있으면 끝나는 시각만 늘린다(원래 속도는 처음 값을 지킨다) */
	void FreezeMesh(USkeletalMeshComponent* Mesh, double EndTime);

	/** 게임 시간 — 일시정지 · slomo 를 따른다 */
	double GetNow() const;

	TArray<FActiveFlash> ActiveFlashes;
	TArray<FFrozenMesh> FrozenMeshes;

	uint64 LastShakeFrame = 0;
	float LastShakeScale = 0.f;
};

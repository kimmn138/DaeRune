// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DRHitFeedbackSubsystem.generated.h"

class APawn;
class UCameraShakeBase;
class UNiagaraComponent;
class UNiagaraSystem;
class UPrimitiveComponent;
class USceneComponent;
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
 *  - 처치(ADREnemy 가 부른다): 시체 줄이기(서버가 정한 정리 시각에) · 물 보상 물방울(받은 사람에게 휘어 날아간다)
 *  - 몸 일부 빛(UDRAnimNotifyState_LimbGlow): 같은 오버레이의 손 빛 채널에 본 위치 · 세기를 매 프레임 넣는다 (두더지 보스 평타)
 *  - 콘솔: dr.HitFeedback 0/1(전체 — 피격음은 그대로) · dr.HitFeedback.HitStopScale · dr.HitFeedback.ShakeScale
 */
UCLASS()
class DAERUNE_API UDRHitFeedbackSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** 번쩍임 세기를 넣는 Custom Primitive Data 칸 — M_HitFlashOverlay 의 HitFlash 파라미터와 같은 번호 */
	static constexpr int32 HitFlashDataIndex = 0;

	/**
	 * 몸 일부 빛 채널(구 2개 — 양손) 시작 칸. M_HitFlashOverlay 의 Custom Primitive Data 칸과 같은 번호.
	 * [1] 구 A 세기 · [2] 구 B 세기 · [3] A 반지름 · [4] B 반지름 · [5..7] A 중심(월드) · [8..10] B 중심(월드)
	 */
	static constexpr int32 LimbGlowDataIndex = 1;

	/** dr.HitFeedback 이 켜져 있는가 */
	static bool IsEnabled();

	/** 대상의 오버레이 메시를 Strength(0~1)로 번쩍였다가 Duration 초 동안 0 으로 내린다 */
	void PlayHitFlash(AActor* Target, float Strength, float Duration);

	/** 때린 사람 머신 전용 — Attacker 가 이 머신의 로컬 폰일 때만 히트스톱(1인칭 팔 + 맞은 적) · 카메라 흔들림 */
	void PlayAttackerFeedback(APawn* Attacker, AActor* Victim, float HitStopDuration,
		TSubclassOf<UCameraShakeBase> ShakeClass, float ShakeScale);

	/** 시체의 보이는 스켈레탈 메시를 Duration 동안 작게 줄였다가 숨긴다 — 곧 서버가 지운다 (ADREnemy::MulticastCorpsePoof) */
	void PlayCorpseShrink(AActor* Corpse, float Duration);

	/**
	 * 처치 물 보상 — Count 개 물방울이 Source 에서 조금씩 어긋나게 출발해 Recipient 에게 휘어 날아간다.
	 * 이 머신의 내 폰이면 화면 왼쪽 아래(물 게이지 쪽)로 빨려 들고 첫 방울에 물 획득음, 남의 폰이면 몸에 닿을 때 PopVFX
	 */
	void PlayWaterReward(const FVector& Source, APawn* Recipient, int32 Count, UNiagaraSystem* OrbVFX, UNiagaraSystem* PopVFX);

	/**
	 * Mesh 의 Bone(+ 본 공간 BoneOffset) 주변 구를 FadeInTime 동안 Strength 까지 밝힌다. StopLimbGlow 가 FadeOutTime 동안 끈다.
	 * 메시마다 구 2칸 — 같은 본이 이미 빛나면 지금 밝기에서 이어 가고, 칸이 다 차 있으면 꺼지는 중인(없으면 오래된) 것을 바꾼다.
	 * MaxDuration 이 지나면 스스로 끈다
	 */
	void PlayLimbGlow(USkeletalMeshComponent* Mesh, FName Bone, const FVector& BoneOffset, float Radius, float Strength,
		float FadeInTime, float FadeOutTime, float MaxDuration);
	void StopLimbGlow(USkeletalMeshComponent* Mesh, FName Bone);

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

	struct FShrinkingMesh
	{
		TWeakObjectPtr<USceneComponent> Component;
		FVector StartScale = FVector::OneVector;
		double StartTime = 0.0;
		float Duration = 0.f;
	};

	struct FWaterOrb
	{
		TWeakObjectPtr<UNiagaraComponent> Component;
		TWeakObjectPtr<APawn> Recipient;
		TWeakObjectPtr<UNiagaraSystem> PopVFX;
		FVector Start = FVector::ZeroVector;
		FVector Bend = FVector::ZeroVector;		// 출발점에서 휘어 오르는 조절점까지
		double StartTime = 0.0;
		float Duration = 0.5f;
		bool bPlaySoundOnArrive = false;
	};

	struct FLimbGlow
	{
		TWeakObjectPtr<USkeletalMeshComponent> Mesh;
		FName Bone;
		int32 Slot = 0;				// 0 = 구 A, 1 = 구 B
		FVector BoneOffset = FVector::ZeroVector;
		float Radius = 80.f;
		float Strength = 1.f;
		float FadeInTime = 0.f;
		float FadeOutTime = 0.f;
		double StartTime = 0.0;
		double AutoStopTime = 0.0;
		float StartValue = 0.f;		// 켜기 · 끄기를 시작한 순간의 밝기 (끊김 없이 이어 간다)
		bool bStopping = false;

		float GetValue(double Now) const;
		void BeginStop(double Now);
	};

	/** 애니를 EndTime 까지 멈춘다. 이미 멈춰 있으면 끝나는 시각만 늘린다(원래 속도는 처음 값을 지킨다) */
	void FreezeMesh(USkeletalMeshComponent* Mesh, double EndTime);

	/** 물방울이 빨려 드는 곳 — 내 폰이면 카메라 앞 왼쪽 아래(물 게이지 쪽), 남의 폰이면 몸통 */
	FVector GetWaterOrbTarget(const APawn* Recipient) const;

	void TickWaterOrbs(double Now);
	void TickLimbGlows(double Now);

	/** 게임 시간 — 일시정지 · slomo 를 따른다 */
	double GetNow() const;

	TArray<FActiveFlash> ActiveFlashes;
	TArray<FFrozenMesh> FrozenMeshes;
	TArray<FShrinkingMesh> ShrinkingMeshes;
	TArray<FWaterOrb> WaterOrbs;
	TArray<FLimbGlow> LimbGlows;

	uint64 LastShakeFrame = 0;
	float LastShakeScale = 0.f;
};

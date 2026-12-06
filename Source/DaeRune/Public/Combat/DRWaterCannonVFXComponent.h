// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "DRWaterCannonVFXComponent.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;
class USceneComponent;

/**
 * 정원사 물대포의 보이는 물줄기 · 착탄 물보라 (2026-12-04) — 1P(소유 클라) · 3P(다른 사람 화면) 공용, 머신마다 따로 돈다.
 *
 * 물줄기는 총구에서 조준점(1P = 내 카메라 광선, 3P = 서버가 복제한 판정 끝점) 쪽으로 곧게 나가 처음 닿는 보이는 면에서 멈춘다.
 * (먼 끝이 조준을 늦게 따라와 휘는 연출은 2026-12-04 넣었다가 뺐다 — 사용자: 휘면 못생겼다)
 * 닿은 면이 있으면 착탄 이펙트(ImpactSystem)를 그 점 · 법선(+X)에 두고, 없으면(사거리 끝 허공) 물줄기 끝이 물방울로 부서진다.
 *
 * 트레이스: 보이는 맵 메시(Camera 채널 · 복잡 충돌 — 스테이지 메시는 단순 충돌이 없다) + 캐릭터 등 판정 형상(Visibility, 판정과 같은 채널)
 * 중 가까운 것. 이동 차단 볼륨(BlockingVolume)은 바로 뒤(40uu 안)에 보이는 면이 있으면 그 면을, 없으면 볼륨 면을 끝으로 쓴다
 * (충돌 없는 메시를 볼륨이 감싼 곳 — 로비 옷장 — 에서 뚫고 지나가지 않게). 관통 칩이면 캐릭터는 지나간다.
 *
 * 매 프레임 TG_PostUpdateWork(카메라 · 1인칭 팔 갱신 뒤)에 계산하고, 나이아가라 컴포넌트는 ForceTickLast 라 같은 프레임 값으로 그린다.
 * 나이아가라 쪽 User 파라미터 이름은 cpp 위쪽 상수 — 에셋을 바꿀 때 같이 맞춘다. 콘솔 dr.WaterCannon.Debug 1 = 물줄기 · 끝점 그리기.
 */
UCLASS(ClassGroup = (DaeRune), meta = (BlueprintSpawnableComponent))
class DAERUNE_API UDRWaterCannonVFXComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDRWaterCannonVFXComponent();

	/**
	 * 물줄기를 켠다 (켜져 있으면 새로 켠다). MuzzleParent 의 MuzzleSocket 에 붙는다.
	 * bFirstPerson = 소유 클라 1P(조준 = 내 카메라, OnlyOwnerSee) / 아니면 3P(조준 = 서버가 복제한 판정 끝점, OwnerNoSee)
	 */
	void StartBeam(USceneComponent* MuzzleParent, FName MuzzleSocket, bool bInFirstPerson, float InRange);

	/** 물줄기를 끈다 — 물줄기 몸통은 바로 사라지고, 날던 물방울 · 물보라는 끝까지 떨어진다 */
	void StopBeam();

	bool IsBeamActive() const { return bActive; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** 물줄기 · 물줄기 주변 물방울 · 분무 · 사거리 끝 부서짐 */
	UPROPERTY(EditDefaultsOnly, Category = "WaterCannon|VFX")
	TSoftObjectPtr<UNiagaraSystem> StreamSystem;

	/** 착탄 물보라 — 닿은 면의 점에 법선을 +X 로 놓인다 */
	UPROPERTY(EditDefaultsOnly, Category = "WaterCannon|VFX")
	TSoftObjectPtr<UNiagaraSystem> ImpactSystem;

	/**
	 * 물줄기 지름(uu) — X = 총구, Y = 먼 끝(FullWidthLength 에서). 굵기는 총구로부터 거리에 비례해 는다.
	 * 1P 총구는 카메라 앞 ~33uu 라 X 3.2 · 기울기 (Y-X)/FullWidthLength ≈ 0.088 이면 화면상 굵기(~60px)가 끝까지 거의 같다
	 * (총구 쪽이 갑자기 부푸는 "병목" 모양이 안 생긴다)
	 */
	UPROPERTY(EditDefaultsOnly, Category = "WaterCannon|VFX")
	FVector2D FirstPersonWidth = FVector2D(3.2, 56.0);

	UPROPERTY(EditDefaultsOnly, Category = "WaterCannon|VFX")
	FVector2D ThirdPersonWidth = FVector2D(16.0, 50.0);

	/** 끝 지름이 Width.Y 에 이르는 물줄기 길이(uu) — 가까운 벽에 쏠 때 끝이 과하게 굵어지지 않게 */
	UPROPERTY(EditDefaultsOnly, Category = "WaterCannon|VFX", meta = (ClampMin = "1"))
	float FullWidthLength = 600.f;

	/** 1P 에서 총구로부터 이 거리 안에는 물방울 · 분무를 내지 않는다 (카메라 바로 앞이라 크게 보인다) */
	UPROPERTY(EditDefaultsOnly, Category = "WaterCannon|VFX", meta = (ClampMin = "0"))
	float FirstPersonSprayNearCut = 70.f;

	/** 3P 조준점 보간 속도 — 서버 갱신(20Hz)을 매 프레임으로 */
	UPROPERTY(EditDefaultsOnly, Category = "WaterCannon|VFX", meta = (ClampMin = "0"))
	float RemoteAimInterpSpeed = 14.f;

	/** 착탄 ↔ 허공 전환 때 물줄기 끝 부서짐이 바뀌는 시간(초) */
	UPROPERTY(EditDefaultsOnly, Category = "WaterCannon|VFX", meta = (ClampMin = "0"))
	float EndBreakupBlendTime = 0.12f;

private:
	void UpdateBeam(float DeltaTime);
	void ComputeAimPoint(const FVector& Muzzle, FVector& OutAimPoint, FVector& OutAimDir) const;
	bool TraceVisual(const FVector& Start, const FVector& End, FHitResult& OutHit) const;
	UNiagaraComponent* SpawnEffect(UNiagaraSystem* System, USceneComponent* AttachTo, FName Socket, bool bFollowAttachment) const;
	void ReleaseEffects(bool bImmediate);

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> StreamComponent;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ImpactComponent;

	TWeakObjectPtr<USceneComponent> MuzzleParentComponent;
	FName MuzzleSocketName;
	bool bActive = false;
	bool bFirstPerson = false;
	bool bPierceCharacters = false;
	float Range = 1000.f;

	/** 3P 조준점 (복제값을 보간한 것) */
	FVector RemoteAimSmoothed = FVector::ZeroVector;
	bool bHasRemoteAim = false;

	/** 0 = 면에 닿음, 1 = 사거리 끝 허공 (부드럽게 바뀐다) */
	float EndBreakup = 0.f;

	/** BeginPlay 에서 미리 올린 이펙트 에셋을 붙잡아 둔다 */
	TSharedPtr<struct FStreamableHandle> PreloadHandle;
};

// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DRS2Barrier.generated.h"

class UBoxComponent;
class UStaticMeshComponent;

/**
 * 전투 구간 차단벽 (Plan6 §4.9.6 / §14.6.5)
 *
 * 장애물이 보스 등장과 동시에 부서지므로 전방·후방 양쪽을 배리어로 막아 전투 구간을 한정한다.
 * (원안은 후방만 담당했으나 확정 사양에서 전방도 필요해졌다.)
 *
 * 콜리전은 Pawn 만 Block 한다. 열차(WorldDynamic)와 투사체는 통과하므로
 * 열차 주행과 사격을 방해하지 않는다.
 *
 * ★홀로그램 벽 (2026-11-26)★ — 켜져 있는 동안 "못 지나간다"를 보여 주는 반투명 벽(HoloMesh, 엔진 Plane + M_DRFX_HoloBarrier).
 * 크기는 BeginPlay 에서 통로에 맞춘다: BlockBox 중심에서 좌우 · 아래 · 위로 Camera 채널 complex 트레이스(스테이지 메시는
 * 단순 충돌이 없다)해 벽 · 바닥 · 천장까지, BlockBox 범위와 HoloMaxHeight 로 자른다. 켜고 끌 때 아래에서 위로 그려지며 나타나고 사라진다
 * (Custom Primitive Data 0/1 = 폭 · 높이(uu), 2 = 나타남 0~1).
 */
UCLASS()
class DAERUNE_API ADRS2Barrier : public AActor
{
	GENERATED_BODY()

public:
	ADRS2Barrier();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// 서버 전용. 멱등.
	UFUNCTION(BlueprintCallable, Category = "S2|Barrier")
	void SetBarrierEnabled(bool bNewEnabled);

	UFUNCTION(BlueprintCallable, Category = "S2|Barrier")
	bool IsBarrierEnabled() const { return bEnabled; }

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "S2|Barrier")
	TObjectPtr<UBoxComponent> BlockBox;

	// 홀로그램 벽 — 메시(엔진 Plane, 100x100 · 법선 +Z) · 머티리얼은 BP_S2Barrier 에서 정한다. 비어 있으면 보이지 않는 벽 그대로
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "S2|Barrier|Hologram")
	TObjectPtr<UStaticMeshComponent> HoloMesh;

	// 나타나기 · 사라지기 시간(초)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "S2|Barrier|Hologram", meta = (ClampMin = "0.01"))
	float HoloFadeDuration = 0.6f;

	// 바닥 위 최대 높이 — 통로 천장(1100~1200)까지 올리지 않고 같은 높이의 벽으로 맞춘다. 천장이 더 낮으면 천장까지
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "S2|Barrier|Hologram", meta = (ClampMin = "100"))
	float HoloMaxHeight = 750.f;

	// 벽 · 바닥 · 천장과 겹치지 않게 안쪽으로 줄이는 여유(uu)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "S2|Barrier|Hologram", meta = (ClampMin = "0"))
	float HoloInset = 2.f;

	UPROPERTY(ReplicatedUsing = OnRep_bEnabled, BlueprintReadOnly, Category = "S2|Barrier")
	bool bEnabled = false;

	UFUNCTION()
	void OnRep_bEnabled();

	// 역장 시각화 등
	UFUNCTION(BlueprintImplementableEvent, Category = "S2|Barrier")
	void OnBarrierEnabledChanged(bool bNowEnabled);

private:
	// 통로 단면에 홀로그램 크기 · 위치를 맞춘다 (모든 머신, BeginPlay)
	void FitHologramToPassage();

	// 나타남 정도를 목표(켜짐 1 / 꺼짐 0)로 옮기기 시작한다. bInstant 면 바로
	void StartHoloFade(bool bInstant);

	void ApplyHoloReveal();

	float HoloReveal = 0.f;
	float HoloRevealTarget = 0.f;
};

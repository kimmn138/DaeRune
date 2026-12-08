// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "DROutlineHighlightComponent.generated.h"

/**
 * 외곽선 강조 — "이것이 조작 대상이다"를 물체의 가장자리만 빛내서 알린다
 *
 * 켜면 주인 액터와 연결한 액터(퍼즐 레버 · 금고 버튼 등)의 메시를 커스텀 뎁스에 StencilValue 로 그린다.
 * 그 스텐실의 바깥 가장자리만 맵의 포스트 프로세스 볼륨에 넣은 MI_PP_InteractOutline 이 칠한다
 * (Content/Blueprints/VFX/InteractOutline/) — 볼륨이 없는 맵에서는 아무것도 보이지 않는다.
 *
 * 켜고 끄기는 서버(SetHighlighted)가 하고, 복제된 값으로 각 머신이 자기 메시에 적용한다.
 * 로비 장치는 파생 UDRLobbyOutlineComponent 가 각 머신에서 로비 상태를 보고 켠다.
 */
UCLASS(ClassGroup = (DaeRune), meta = (BlueprintSpawnableComponent))
class DAERUNE_API UDROutlineHighlightComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	// MI_PP_InteractOutline 이 찾는 스텐실 값. 적 웨이브 외곽선(ADREnemy, 1~5)과 겹치지 않게 둔다
	static constexpr int32 StencilValue = 10;

	UDROutlineHighlightComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// 외곽선 켜기/끄기 (서버)
	UFUNCTION(BlueprintCallable, Category = "Outline")
	void SetHighlighted(bool bNewHighlighted);

	UFUNCTION(BlueprintCallable, Category = "Outline")
	bool IsHighlighted() const { return bHighlighted; }

	// 주인과 함께 외곽선을 그릴 액터. 각 머신이 그 액터의 BeginPlay 에서 등록하며, 현재 상태를 바로 적용한다
	void AddLinkedActor(AActor* Actor);

	// 주인 액터의 메시도 그릴지. 끄면 연결한 액터만 그린다 — 스위치 퍼즐은 레버만(전구까지 빛나면 전구도 조작하는 줄 안다)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Outline")
	bool bOutlineOwnerMeshes = true;

	// 레벨에서 고르는, 함께 그릴 액터 — 장치 모양이 레벨 메시일 때(로비 옷장 · 콘솔 · 천장 모니터 · 문). BeginPlay 에 연결한다
	UPROPERTY(EditInstanceOnly, Category = "Outline")
	TArray<TSoftObjectPtr<AActor>> LevelOutlineActors;

	// 액터의 메시를 이 머신에서 외곽선에 넣거나 뺀다 (월드 공간 위젯 — 체력바 등 — 은 빼고).
	// 컴포넌트 없이 대상을 그때그때 고르는 곳도 쓴다 (튜토리얼 목표 대상 — ADRTutorialManager)
	static void ApplyTo(AActor* Actor, bool bOn);

protected:
	virtual void BeginPlay() override;

	// 권한 확인 없이 이 머신에서만 켜고 끈다 — 각 머신이 스스로 정하는 파생용 (UDRLobbyOutlineComponent)
	void SetHighlightedLocally(bool bNewHighlighted);

private:
	UPROPERTY(ReplicatedUsing = OnRep_bHighlighted)
	bool bHighlighted = false;

	UFUNCTION()
	void OnRep_bHighlighted();

	// 주인 + 연결한 액터 전부에 현재 상태를 적용한다
	void ApplyAll();

	TArray<TWeakObjectPtr<AActor>> LinkedActors;
};

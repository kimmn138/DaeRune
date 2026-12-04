// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Rendering/DROutlineHighlightComponent.h"
#include "Game/DRLobbyTypes.h"
#include "DRLobbyOutlineComponent.generated.h"

class ADRLobbyGameState;

/**
 * 로비 상호작용 장치의 외곽선 (옷장 · 업그레이드 장치 · 캐릭터 선택 콘솔 · 스테이지 선택 모니터 · 나가는 문)
 *
 * 자유 이동(FreeRoam) 동안만 켠다 — 대기실 카메라에는 나가는 문이 보이고, Power On 연출이 끝나면 FreeRoam 이 된다.
 * 장치들은 대부분 복제되지 않는 레벨 배치물이라 서버가 켜는 대신, 각 머신이 복제된 로비 상태를 보고 스스로 켠다
 * (그래서 이 컴포넌트는 복제하지 않는다). 장치 모양이 레벨 메시이면 레벨 인스턴스의 LevelOutlineActors 에 그 메시들을 넣는다.
 */
UCLASS(ClassGroup = (DaeRune), meta = (BlueprintSpawnableComponent))
class DAERUNE_API UDRLobbyOutlineComponent : public UDROutlineHighlightComponent
{
	GENERATED_BODY()

public:
	UDRLobbyOutlineComponent();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void HandleLobbyStateChanged(ELobbyState NewState);

	TWeakObjectPtr<ADRLobbyGameState> LobbyGameState;
};

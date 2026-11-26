// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Actor/DRLocalInteractStation.h"
#include "DRCharacterSelectStation.generated.h"

/**
 * 로비의 캐릭터 선택 장치 (로비 가운데 콘솔). 상호작용하면 캐릭터 선택 화면(UDRCharacterSelectScreenWidget)을 연다.
 *
 * 대기실에서 고른 캐릭터를 Power On 뒤(자유 이동)에도 바꿀 수 있게 한다. 화면은 로컬 UI 이고,
 * 확정만 서버 RPC(ADRPlayerController::ServerRequestSelectClass)로 간다 → 서버가 그 자리에서 폰을 새 클래스로 바꾼다.
 * 오버랩 · 상호작용 처리는 ADRLocalInteractStation 이 한다 (업그레이드 장치 · 옷장과 같다).
 *
 * 장치 모양은 레벨에 배치된 콘솔 메시들이고, 이 액터는 상호작용 범위만 가진다 (StationMesh 는 비워 둔다).
 */
UCLASS()
class DAERUNE_API ADRCharacterSelectStation : public ADRLocalInteractStation
{
	GENERATED_BODY()

public:
	ADRCharacterSelectStation();

protected:
	// 자유 이동 중이고 지금 몸을 바꿀 수 있을 때만 (청소기 탑승 · 열차 좌석 · 사망 중이면 안 된다)
	virtual bool CanUseStation() const override;
	virtual void OpenStationScreen(ADRPlayerController* PC) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> StationMesh;
};

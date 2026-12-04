// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interaction/DRInteractable.h"
#include "DRLobbyExitDoor.generated.h"

class UBoxComponent;
class ADRPlayerController;
class UDRLobbyOutlineComponent;

/**
 * 로비의 나가는 문 (자유 이동 스폰 자리 뒤 양문) — 가까이서 조준하면 "[F] 메인 메뉴로 돌아가기", 누르면 메인 메뉴로 나간다.
 *
 * 문 메시는 레벨 배치물이고(충돌 없음), 이 액터는 시점 광선이 맞을 판(TraceBox, Visibility 만 막는다)만 가진다.
 * 감지는 UDRInteractionComponent 의 시점 광선(250)이 하고, F 는 ADRPlayerController::HandleInteract 가 받아
 * 이 머신에서 바로 나간다(서버 요청 없음 — UMultiplayerSessionsSubsystem::LeaveServer 가 세션을 정리하고 메인 메뉴로 이동).
 * ★호스트가 나가면 세션이 닫혀 다른 플레이어도 함께 끊긴다★ — 호스트에게는 그 사실을 안내 문구로 알린다.
 */
UCLASS()
class DAERUNE_API ADRLobbyExitDoor : public AActor, public IDRInteractable
{
	GENERATED_BODY()

public:
	ADRLobbyExitDoor();

	// IDRInteractable — 참가자는 PromptText, 호스트는 HostPromptText
	virtual FText GetInteractionPromptText(const ADRCharacter* Interactor, bool& bOutUsable) const override;

	// 이 머신의 플레이어를 메인 메뉴로 내보낸다 (HandleInteract 가 부른다)
	void UseDoor(ADRPlayerController* PC);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UBoxComponent> TraceBox;

	// 자유 이동 동안 문을 외곽선으로 강조한다 (문 메시는 레벨 배치물 — 인스턴스의 LevelOutlineActors)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UDRLobbyOutlineComponent> OutlineHighlight;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "ExitDoor")
	FText PromptText;

	// 호스트용 — 나가면 방이 닫힌다
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "ExitDoor")
	FText HostPromptText;
};

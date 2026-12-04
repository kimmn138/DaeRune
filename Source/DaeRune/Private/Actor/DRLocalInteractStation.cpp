// Copyright DaeRune


#include "Actor/DRLocalInteractStation.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Character.h"
#include "Player/DRPlayerController.h"
#include "Player/DRInteractionComponent.h"
#include "Rendering/DRLobbyOutlineComponent.h"

ADRLocalInteractStation::ADRLocalInteractStation()
{
	PrimaryActorTick.bCanEverTick = false;

	// 장치 자체는 레벨 배치물이라 복제할 상태가 없다 (상호작용은 전부 로컬)
	bReplicates = false;

	// 붙이는 곳(루트 메시)은 파생 생성자의 CreateStationRootMesh 가 정한다
	InteractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractionBox"));
	InteractionBox->SetBoxExtent(FVector(150.0f, 150.0f, 100.0f));
	InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

	// 몸통 충돌 — 크기는 UpdateCollisionBox 가 정한다 (붙이는 곳은 CreateStationRootMesh)
	CollisionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("CollisionBox"));
	CollisionBox->SetBoxExtent(FVector::ZeroVector);
	CollisionBox->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	CollisionBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);	// 시선 광선(상호작용 감지)은 통과
	CollisionBox->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);		// 시작 연출 카메라 경로 트레이스도
	CollisionBox->SetGenerateOverlapEvents(false);
	CollisionBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	OutlineHighlight = CreateDefaultSubobject<UDRLobbyOutlineComponent>(TEXT("OutlineHighlight"));
}

void ADRLocalInteractStation::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	UpdateCollisionBox();
}

void ADRLocalInteractStation::UpdateCollisionBox()
{
	if (!CollisionBox) return;

	// 메시에 맞춘다 — 박스는 메시에 붙어 있어 메시 배율이 그대로 먹으므로 메시 공간 바운드를 쓴다
	const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(GetRootComponent());
	if (bFitCollisionToMesh && Mesh && Mesh->GetStaticMesh())
	{
		const FBox Bounds = Mesh->GetStaticMesh()->GetBoundingBox();
		CollisionBox->SetRelativeLocation(Bounds.GetCenter());
		CollisionBox->SetBoxExtent(Bounds.GetExtent() + CollisionPadding, false);
	}

	const bool bHasSize = !CollisionBox->GetUnscaledBoxExtent().IsNearlyZero(1.f);
	CollisionBox->SetCollisionEnabled(bHasSize ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
}

UStaticMeshComponent* ADRLocalInteractStation::CreateStationRootMesh(FName MeshName)
{
	UStaticMeshComponent* Mesh = CreateDefaultSubobject<UStaticMeshComponent>(MeshName);
	RootComponent = Mesh;
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	InteractionBox->SetupAttachment(RootComponent);
	CollisionBox->SetupAttachment(RootComponent);
	return Mesh;
}

FText ADRLocalInteractStation::GetInteractionPromptText(const ADRCharacter* Interactor, bool& bOutUsable) const
{
	bOutUsable = CanUseStation();
	return bOutUsable ? PromptText : UnavailablePromptText;
}

void ADRLocalInteractStation::BeginPlay()
{
	Super::BeginPlay();

	// 쿡된 레벨은 OnConstruction 을 다시 돌리지 않는다 — 메시 · 인스턴스 값으로 한 번 더 맞춘다
	UpdateCollisionBox();

	// 오버랩은 각 머신 로컬로 판정한다 (화면이 로컬 UI라 서버 권한이 필요 없다)
	InteractionBox->OnComponentBeginOverlap.AddDynamic(this, &ADRLocalInteractStation::OnBoxBeginOverlap);
	InteractionBox->OnComponentEndOverlap.AddDynamic(this, &ADRLocalInteractStation::OnBoxEndOverlap);
}

void ADRLocalInteractStation::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearLocalController();

	Super::EndPlay(EndPlayReason);
}

void ADRLocalInteractStation::OnBoxBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	const ACharacter* Character = Cast<ACharacter>(OtherActor);
	if (!Character) return;

	ADRPlayerController* DRPC = Cast<ADRPlayerController>(Character->GetController());
	if (!DRPC || !DRPC->IsLocalController()) return;

	// 이미 다른 로컬 컨트롤러가 잡혀 있으면 무시 (분할 화면 대비)
	if (OverlappingLocalController) return;

	OverlappingLocalController = DRPC;
	OverlappingLocalController->OnInteractPressed.AddDynamic(this, &ADRLocalInteractStation::OnLocalInteract);

	// 화면 안내 — 범위 안에 있는 동안 (쓸 수 없으면 이유만)
	OverlappingLocalController->GetInteractionComponent()->SetStationInRange(this, true);
	OnLocalPlayerEnteredRange(CanUseStation());
}

void ADRLocalInteractStation::OnBoxEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex)
{
	const ACharacter* Character = Cast<ACharacter>(OtherActor);
	if (!Character) return;

	if (OverlappingLocalController != Cast<ADRPlayerController>(Character->GetController())) return;

	ClearLocalController();
	OnLocalPlayerLeftRange();
}

void ADRLocalInteractStation::OnLocalInteract()
{
	if (!OverlappingLocalController) return;

	if (!CanUseStation())
	{
		OnInteractBlocked();
		return;
	}

	OpenStationScreen(OverlappingLocalController);
}

void ADRLocalInteractStation::ClearLocalController()
{
	if (OverlappingLocalController)
	{
		OverlappingLocalController->OnInteractPressed.RemoveDynamic(this, &ADRLocalInteractStation::OnLocalInteract);
		OverlappingLocalController->GetInteractionComponent()->SetStationInRange(this, false);
		OverlappingLocalController = nullptr;
	}
}

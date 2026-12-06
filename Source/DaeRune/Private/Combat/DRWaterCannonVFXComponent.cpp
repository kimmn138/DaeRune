// Copyright DaeRune

#include "Combat/DRWaterCannonVFXComponent.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystem/DRAbilitySystemLibrary.h"
#include "Character/DRCharacter.h"
#include "DRGameplayTags.h"
#include "DrawDebugHelpers.h"
#include "Engine/AssetManager.h"
#include "Engine/BlockingVolume.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Interaction/CombatInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"

namespace
{
	// 나이아가라 User 파라미터 — NS_DRFX_WaterCannon(물줄기) · NS_DRFX_WaterCannonImpact(착탄) 의 이름과 같아야 한다
	// 물줄기는 곧은 선이지만 나이아가라 쪽은 베지어로 받는다 (Beam 모듈 · SampleBezierSpline) — 조절점은 1/3 · 2/3 지점
	const FName CurveStartParam(TEXT("CurveStart"));                       // Vector(월드) 시작 = 총구 — 물방울 · 분무 이미터(월드 공간)
	const FName CurveHandle1Param(TEXT("CurveHandle1"));                   // Vector(월드) 첫 조절점 (절대 위치 — SampleBezierSpline 규약)
	const FName CurveHandle2Param(TEXT("CurveHandle2"));                   // Vector(월드) 둘째 조절점
	const FName CurveEndParam(TEXT("CurveEnd"));                           // Vector(월드) 끝
	const FName BeamEndLocalParam(TEXT("BeamEndLocal"));                   // Vector 물줄기 컴포넌트 공간 (몸통 리본 = 로컬 공간 Beam 모듈:
	const FName BeamStartTangentLocalParam(TEXT("BeamStartTangentLocal")); //   조절점 = 시작 + 시작 탄젠트, 끝 + 끝 탄젠트)
	const FName BeamEndTangentLocalParam(TEXT("BeamEndTangentLocal"));
	const FName BeamLengthParam(TEXT("BeamLength"));
	const FName WidthStartParam(TEXT("WidthStart"));                       // 지름(uu)
	const FName WidthEndParam(TEXT("WidthEnd"));
	const FName EndBreakupParam(TEXT("EndBreakup"));                       // 0 = 면에 닿음, 1 = 허공에서 부서짐
	const FName SprayNearUParam(TEXT("SprayNearU"));                       // 물방울 · 분무를 내기 시작하는 곡선 위치(0~1)
	const FName ImpactRateParam(TEXT("ImpactRate"));                       // 착탄 스폰 배율 (0 = 허공)
	const FName IncomingDirParam(TEXT("IncomingDir"));                     // 물줄기가 들어오는 방향(월드)
	const FName ImpactNormalParam(TEXT("ImpactNormal"));                   // 닿은 면 법선(월드)
	const FName SplashAxisParam(TEXT("SplashAxis"));                       // 물보라가 튀는 축(월드) = 법선과 반사 방향 사이
	const FName ImpactScaleParam(TEXT("ImpactScale"));                     // 가까운 벽일수록 작게 (1인칭 화면을 덮지 않게)

	// 끈 뒤 남은 물방울을 기다려 주는 최대 시간 — 이펙트 에셋이 끝나지 않아도 이 뒤엔 지운다
	constexpr float ReleaseSafetySeconds = 4.f;

	// 이동 차단 볼륨 면에서 이 거리(uu) 안쪽 뒤에 보이는 면이 있으면 그 면을 끝으로 쓴다 (넘으면 볼륨 면에서 멈춘다)
	constexpr float SurfaceBehindVolumeTolerance = 40.f;

	// 착탄 크기 배율: 이 거리(uu)부터 1, 가까우면 줄이되 MinImpactScale 아래로는 안 간다
	constexpr float ImpactFullScaleDistance = 400.f;
	constexpr float MinImpactScale = 0.3f;

	TAutoConsoleVariable<int32> CVarWaterCannonDebug(
		TEXT("dr.WaterCannon.Debug"), 0, TEXT("1 = 물대포 물줄기(하늘) · 조준점(노랑) · 착탄 법선(초록)을 그린다"));
}

UDRWaterCannonVFXComponent::UDRWaterCannonVFXComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	// 카메라 · 1인칭 팔(총구 소켓)이 이 프레임 자리에 놓인 뒤 — 나이아가라는 ForceTickLast 로 이 값을 같은 프레임에 쓴다
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;

	StreamSystem = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(TEXT("/Game/Blueprints/VFX/DRFX/Systems/NS_DRFX_WaterCannon.NS_DRFX_WaterCannon")));
	ImpactSystem = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(TEXT("/Game/Blueprints/VFX/DRFX/Systems/NS_DRFX_WaterCannonImpact.NS_DRFX_WaterCannonImpact")));
}

void UDRWaterCannonVFXComponent::BeginPlay()
{
	Super::BeginPlay();

	// 첫 발사 때 동기 로드로 멈칫하지 않게 미리 올려 둔다 (DRFX/Systems 는 DirectoriesToAlwaysCook 이라 패키지에도 있다)
	TArray<FSoftObjectPath> Paths;
	if (!StreamSystem.IsNull()) Paths.Add(StreamSystem.ToSoftObjectPath());
	if (!ImpactSystem.IsNull()) Paths.Add(ImpactSystem.ToSoftObjectPath());
	if (Paths.Num() > 0)
	{
		PreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths, FStreamableDelegate());
	}
}

void UDRWaterCannonVFXComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bActive = false;
	ReleaseEffects(true);
	PreloadHandle.Reset();
	Super::EndPlay(EndPlayReason);
}

void UDRWaterCannonVFXComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (bActive)
	{
		UpdateBeam(DeltaTime);
	}
}

void UDRWaterCannonVFXComponent::StartBeam(USceneComponent* MuzzleParent, FName MuzzleSocket, bool bInFirstPerson, float InRange)
{
	// 이전 물줄기의 남은 물방울은 끝까지 떨어지게 두고 새로 켠다
	ReleaseEffects(false);
	if (!MuzzleParent) return;

	MuzzleParentComponent = MuzzleParent;
	MuzzleSocketName = MuzzleSocket;
	bFirstPerson = bInFirstPerson;
	Range = FMath::Max(InRange, 100.f);
	bHasRemoteAim = false;
	EndBreakup = 0.f;

	// 관통 칩이면 판정처럼 보이는 물줄기도 캐릭터를 지나간다 (장착 칩은 복제돼 어느 머신에서나 읽힌다)
	const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(GetOwner());
	bPierceCharacters = ASC && UDRAbilitySystemLibrary::HasUpgradeFeature(ASC, FDRGameplayTags::Get().Upgrade_Feature_Skill_WaterPump_Pierce);

	StreamComponent = SpawnEffect(StreamSystem.LoadSynchronous(), MuzzleParent, MuzzleSocket, true);
	if (AActor* Owner = GetOwner())
	{
		// 착탄은 캐릭터에 붙이되 위치 · 회전은 따로 (주인 시점 규칙만 캐릭터를 따른다)
		ImpactComponent = SpawnEffect(ImpactSystem.LoadSynchronous(), Owner->GetRootComponent(), NAME_None, false);
		if (ImpactComponent)
		{
			// 물보라 · 번쩍임은 물줄기 끝(반투명) 위에 그린다 — 거리 정렬이면 물줄기가 가까워 늘 위에 온다
			ImpactComponent->SetTranslucentSortPriority(1);
		}
	}

	bActive = true;
	SetComponentTickEnabled(true);

	// 켜기 전에 값부터 — 첫 프레임에 물줄기가 원점으로 튀지 않게
	UpdateBeam(0.f);
	if (StreamComponent) StreamComponent->Activate(true);
	if (ImpactComponent) ImpactComponent->Activate(true);
}

void UDRWaterCannonVFXComponent::StopBeam()
{
	bActive = false;
	SetComponentTickEnabled(false);
	ReleaseEffects(false);
	MuzzleParentComponent.Reset();
	bHasRemoteAim = false;
}

UNiagaraComponent* UDRWaterCannonVFXComponent::SpawnEffect(UNiagaraSystem* System, USceneComponent* AttachTo, FName Socket, bool bFollowAttachment) const
{
	if (!System || !AttachTo) return nullptr;

	UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAttached(System, AttachTo, Socket, FVector::ZeroVector, FRotator::ZeroRotator,
		EAttachLocation::SnapToTarget, /*bAutoDestroy*/ true, /*bAutoActivate*/ false, ENCPoolMethod::None, /*bPreCullCheck*/ false);
	if (!Effect) return nullptr;

	if (!bFollowAttachment)
	{
		Effect->SetUsingAbsoluteLocation(true);
		Effect->SetUsingAbsoluteRotation(true);
	}
	// 1인칭 팔은 축소돼 있다 — 이펙트 크기 · 로컬 좌표는 월드 단위로
	Effect->SetUsingAbsoluteScale(true);
	Effect->SetWorldScale3D(FVector::OneVector);
	Effect->SetTickBehavior(ENiagaraTickBehavior::ForceTickLast);
	if (bFirstPerson)
	{
		Effect->SetOnlyOwnerSee(true);
	}
	else
	{
		Effect->SetOwnerNoSee(true);
	}
	return Effect;
}

void UDRWaterCannonVFXComponent::ReleaseEffects(bool bImmediate)
{
	for (UNiagaraComponent* Effect : { StreamComponent.Get(), ImpactComponent.Get() })
	{
		if (!IsValid(Effect)) continue;
		if (bImmediate)
		{
			Effect->DeactivateImmediate();
			Effect->DestroyComponent();
			continue;
		}

		// 물줄기 몸통은 이미터가 꺼질 때 지워지고(Inactive Response = Kill), 날던 물방울은 끝까지 — bAutoDestroy 가 끝나면 지운다
		Effect->Deactivate();
		if (UWorld* World = GetWorld())
		{
			FTimerHandle SafetyHandle;
			World->GetTimerManager().SetTimer(SafetyHandle, FTimerDelegate::CreateWeakLambda(Effect, [Effect]()
			{
				Effect->DestroyComponent();
			}), ReleaseSafetySeconds, false);
		}
	}
	StreamComponent = nullptr;
	ImpactComponent = nullptr;
}

bool UDRWaterCannonVFXComponent::TraceVisual(const FVector& Start, const FVector& End, FHitResult& OutHit) const
{
	UWorld* World = GetWorld();
	AActor* Owner = GetOwner();
	if (!World || (End - Start).IsNearlyZero()) return false;

	TArray<AActor*> Attached;
	if (Owner)
	{
		Owner->GetAttachedActors(Attached, true, true);
	}

	const bool bPierce = bPierceCharacters;
	// bVolumesOnly = 이동 차단 볼륨만 받는다 / 아니면 볼륨은 건너뛴다. (관통 칩) 캐릭터는 늘 지나간다
	auto TraceChannel = [&](ECollisionChannel Channel, bool bComplex, bool bVolumesOnly, FHitResult& Out)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(DRWaterCannonVFX), bComplex, Owner);
		Params.AddIgnoredActors(Attached);
		for (int32 Attempt = 0; Attempt < 8; ++Attempt)
		{
			if (!World->LineTraceSingleByChannel(Out, Start, End, Channel, Params)) return false;
			AActor* HitActor = Out.GetActor();
			const bool bVolume = HitActor && HitActor->IsA<ABlockingVolume>();
			// 시작점이 이미 형상 안(벽에 붙어 쏠 때 총구가 볼륨 안)이면 그 형상은 없는 것으로 — 길이 0 물줄기 방지
			const bool bSkip = Out.bStartPenetrating || (bVolume != bVolumesOnly)
				|| (bPierce && HitActor && HitActor->Implements<UCombatInterface>());
			if (!bSkip) return true;
			Params.AddIgnoredActor(HitActor);
		}
		return false;
	};

	// ① 보이는 맵 메시(단순 충돌 없음 → Camera 채널 복잡 충돌) + 캐릭터 히트박스 등(판정과 같은 Visibility) 중 가까운 것
	FHitResult MeshHit;
	FHitResult ShapeHit;
	const bool bMesh = TraceChannel(ECC_Camera, true, false, MeshHit);
	const bool bShape = TraceChannel(ECC_Visibility, false, false, ShapeHit);
	bool bHit = false;
	if (bMesh)
	{
		OutHit = MeshHit;
		bHit = true;
	}
	if (bShape && (!bHit || ShapeHit.Distance < OutHit.Distance))
	{
		OutHit = ShapeHit;
		bHit = true;
	}

	// ② 이동 차단 볼륨 — 볼륨 바로 뒤에 보이는 면이 있으면 그 면을 쓰고(볼륨이 벽보다 조금 앞에 있을 때 물보라가 허공에 뜨지 않게),
	//    없으면 볼륨 면에서 멈춘다. 충돌 없는 메시를 볼륨이 감싼 곳(로비 옷장)에서 물줄기가 뚫고 지나가 뒤에서 터지던 문제.
	//    판정(Visibility)도 볼륨에서 멈추므로 이쪽이 판정과도 맞다.
	FHitResult VolumeHit;
	if (TraceChannel(ECC_Visibility, false, true, VolumeHit) && (!bHit || OutHit.Distance > VolumeHit.Distance + SurfaceBehindVolumeTolerance))
	{
		OutHit = VolumeHit;
		bHit = true;
	}
	return bHit;
}

void UDRWaterCannonVFXComponent::ComputeAimPoint(const FVector& Muzzle, FVector& OutAimPoint, FVector& OutAimDir) const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const FVector FallbackDir = Pawn ? Pawn->GetBaseAimRotation().Vector() : FVector::ForwardVector;

	if (bFirstPerson)
	{
		// 내 화면 가운데(크로스헤어)가 가리키는 보이는 면 — 판정도 카메라 광선으로 조준점을 먼저 잡는다
		const APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
		if (PC)
		{
			FVector ViewLocation;
			FRotator ViewRotation;
			PC->GetPlayerViewPoint(ViewLocation, ViewRotation);
			const FVector ViewEnd = ViewLocation + ViewRotation.Vector() * Range;
			FHitResult Hit;
			OutAimPoint = TraceVisual(ViewLocation, ViewEnd, Hit) ? FVector(Hit.ImpactPoint) : ViewEnd;
		}
		else
		{
			OutAimPoint = Muzzle + FallbackDir * Range;
		}
	}
	else
	{
		OutAimPoint = bHasRemoteAim ? RemoteAimSmoothed : Muzzle + FallbackDir * Range;
	}

	OutAimDir = (OutAimPoint - Muzzle).GetSafeNormal();
	if (OutAimDir.IsNearlyZero())
	{
		OutAimDir = FallbackDir;
	}
}

void UDRWaterCannonVFXComponent::UpdateBeam(float DeltaTime)
{
	USceneComponent* Parent = MuzzleParentComponent.Get();
	UWorld* World = GetWorld();
	if (!Parent || !World || !IsValid(StreamComponent)) return;

	const FVector Muzzle = Parent->GetSocketLocation(MuzzleSocketName);

	// 3P — 서버가 계산해 복제한 판정 끝점(20Hz, 25uu 넘게 움직일 때만)을 매 프레임 부드럽게
	if (!bFirstPerson)
	{
		if (const ADRCharacter* Character = Cast<ADRCharacter>(GetOwner()))
		{
			const FVector Target = Character->WaterPumpBeamEndPoint;
			if (!Target.IsNearlyZero())
			{
				RemoteAimSmoothed = (bHasRemoteAim && DeltaTime > 0.f)
					? FMath::VInterpTo(RemoteAimSmoothed, Target, DeltaTime, RemoteAimInterpSpeed)
					: Target;
				bHasRemoteAim = true;
			}
		}
	}

	FVector AimPoint;
	FVector AimDir;
	ComputeAimPoint(Muzzle, AimPoint, AimDir);

	// ① 끝 — 총구에서 조준 방향으로 사거리까지, 처음 닿는 보이는 면 (늘 곧은 물줄기)
	FHitResult Hit;
	FVector End = Muzzle + AimDir * Range;
	const bool bImpact = TraceVisual(Muzzle, End, Hit);
	if (bImpact)
	{
		End = Hit.ImpactPoint;
	}
	const float Length = FVector::Distance(Muzzle, End);
	const FVector Ctrl1 = Muzzle + AimDir * (Length / 3.f);
	const FVector Ctrl2 = End - AimDir * (Length / 3.f);
	const FVector Normal = bImpact ? Hit.ImpactNormal.GetSafeNormal() : -AimDir;

	// ② 끝 부서짐 — 허공(사거리 끝)이면 1
	const float BreakupTarget = bImpact ? 0.f : 1.f;
	EndBreakup = (EndBreakupBlendTime > 0.f && DeltaTime > 0.f)
		? FMath::FInterpConstantTo(EndBreakup, BreakupTarget, DeltaTime, 1.f / EndBreakupBlendTime)
		: BreakupTarget;

	// ③ 물줄기
	const FTransform StreamTransform = StreamComponent->GetComponentTransform();
	const FVector2D Width = bFirstPerson ? FirstPersonWidth : ThirdPersonWidth;
	StreamComponent->SetVariableVec3(CurveStartParam, Muzzle);
	StreamComponent->SetVariableVec3(CurveHandle1Param, Ctrl1);
	StreamComponent->SetVariableVec3(CurveHandle2Param, Ctrl2);
	StreamComponent->SetVariableVec3(CurveEndParam, End);
	StreamComponent->SetVariableVec3(BeamEndLocalParam, StreamTransform.InverseTransformPosition(End));
	StreamComponent->SetVariableVec3(BeamStartTangentLocalParam, StreamTransform.InverseTransformVector(Ctrl1 - Muzzle));
	StreamComponent->SetVariableVec3(BeamEndTangentLocalParam, StreamTransform.InverseTransformVector(Ctrl2 - End));
	StreamComponent->SetVariableFloat(BeamLengthParam, Length);
	StreamComponent->SetVariableFloat(WidthStartParam, Width.X);
	StreamComponent->SetVariableFloat(WidthEndParam, FMath::Lerp(Width.X, Width.Y, FMath::Clamp(Length / FullWidthLength, 0.f, 1.f)));
	StreamComponent->SetVariableFloat(EndBreakupParam, EndBreakup);
	StreamComponent->SetVariableFloat(SprayNearUParam,
		bFirstPerson ? FMath::Clamp(FirstPersonSprayNearCut / FMath::Max(Length, 1.f), 0.f, 0.95f) : 0.f);

	// ④ 착탄 — 닿은 면의 점, 법선 = +X
	if (IsValid(ImpactComponent))
	{
		if (bImpact)
		{
			ImpactComponent->SetWorldLocationAndRotation(End + Normal, FRotationMatrix::MakeFromX(Normal).Rotator());
		}
		// 비스듬히 맞으면 물보라가 반사 쪽으로 쏠린다 (정면이면 법선 그대로)
		const FVector Reflected = AimDir - 2.f * FVector::DotProduct(AimDir, Normal) * Normal;
		const FVector SplashAxis = (Normal + Reflected * 0.8f).GetSafeNormal(KINDA_SMALL_NUMBER, Normal);
		ImpactComponent->SetVariableFloat(ImpactRateParam, bImpact ? 1.f : 0.f);
		ImpactComponent->SetVariableVec3(IncomingDirParam, AimDir);
		ImpactComponent->SetVariableVec3(ImpactNormalParam, Normal);
		ImpactComponent->SetVariableVec3(SplashAxisParam, SplashAxis);
		ImpactComponent->SetVariableFloat(ImpactScaleParam, FMath::Clamp(Length / ImpactFullScaleDistance, MinImpactScale, 1.f));
	}

#if ENABLE_DRAW_DEBUG
	if (CVarWaterCannonDebug.GetValueOnGameThread() != 0)
	{
		DrawDebugLine(World, Muzzle, End, FColor::Cyan, false, 0.f, 0, 0.6f);
		DrawDebugLine(World, Muzzle, AimPoint, FColor::Yellow, false, 0.f, 0, 0.3f);
		if (bImpact)
		{
			DrawDebugDirectionalArrow(World, End, End + Normal * 40.f, 8.f, FColor::Green, false, 0.f, 0, 0.6f);
		}
	}
#endif
}

// Copyright DaeRune

#include "Combat/DRGameplayCue_VacuumJetJump.h"
#include "Engine/World.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

namespace DRJetJumpVFX
{
	// NS_DRFX_JetJump / NS_DRFX_JetJumpAir User 파라미터 (Saved/DRFX/scripts/build_jetjump_vfx.txt 와 함께 바꾼다)
	const FName WaveRadius(TEXT("WaveRadius"));   // 바람 파동이 퍼지는 반경 (uu)
}

UDRGameplayCue_VacuumJetJump::UDRGameplayCue_VacuumJetJump()
{
	// Static Cue 는 인스턴스를 만들지 않는다 (UDRGameplayCue_Sound 와 같다)
	IsOverride = true;
}

bool UDRGameplayCue_VacuumJetJump::OnExecute_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters) const
{
	if (!IsValid(MyTarget)) return false;
	UWorld* World = MyTarget->GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return false;

	const bool bInAir = Parameters.NormalizedMagnitude > 0.5f;
	UNiagaraSystem* System = bInAir ? AirSystem : GroundSystem;
	if (!System) return false;

	const FVector Location = Parameters.Location.IsZero() ? MyTarget->GetActorLocation() : FVector(Parameters.Location);
	const float WaveRadius = Parameters.RawMagnitude > 0.f ? Parameters.RawMagnitude : DefaultWaveRadius;

	// 켜기 전에 반경을 넣는다 — 첫 프레임에 터지는 파동이 그 값을 쓴다. 이펙트는 위를 +Z 로 바닥(또는 공중)에 눕는다
	if (UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, System, Location, FRotator::ZeroRotator,
		FVector::OneVector, true, false, ENCPoolMethod::AutoRelease))
	{
		Comp->SetVariableFloat(DRJetJumpVFX::WaveRadius, WaveRadius);
		Comp->Activate(true);
	}
	return false;
}

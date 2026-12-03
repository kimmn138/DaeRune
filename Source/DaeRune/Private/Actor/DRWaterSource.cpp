// Copyright DaeRune


#include "Actor/DRWaterSource.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystem/DRAttributeSet.h"
#include "Character/DRCharacter.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/DRSoundDataAsset.h"
#include "DRAssetManager.h"
#include "NiagaraComponent.h"
#include "Components/AudioComponent.h"

ADRWaterSource::ADRWaterSource()
{
    // bIsAvailable 복제 · 사운드 멀티캐스트용 (BP 설정에 기대지 않는다)
    bReplicates = true;

    AvailableVFXComponent1 = CreateDefaultSubobject<UNiagaraComponent>(TEXT("AvailableVFX1"));
    AvailableVFXComponent1->SetupAttachment(RootComponent);
    AvailableVFXComponent1->bAutoActivate = false;

    AvailableVFXComponent2 = CreateDefaultSubobject<UNiagaraComponent>(TEXT("AvailableVFX2"));
    AvailableVFXComponent2->SetupAttachment(RootComponent);
    AvailableVFXComponent2->bAutoActivate = false;

    LoopAudioComponent = CreateDefaultSubobject<UAudioComponent>(TEXT("LoopAudio"));
    LoopAudioComponent->SetupAttachment(RootComponent);
    LoopAudioComponent->bAutoActivate = false;
}

void ADRWaterSource::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);

    DOREPLIFETIME(ADRWaterSource, bIsAvailable);
}

void ADRWaterSource::MulticastPlayWaterGainSound_Implementation()
{
    UDRSoundDataAsset::PlayAtLocation(this, &UDRSoundDataAsset::WaterGainSound, GetActorLocation());
}

void ADRWaterSource::OnOverlap(AActor* TargetActor)
{
    if (!HasAuthority()) return;
    if (!bIsAvailable) return;

    // 플레이어면 물 채우기 시도
    if (ADRCharacter* PlayerCharacter = Cast<ADRCharacter>(TargetActor))
    {
        FillPlayerWater(PlayerCharacter);
    }
}

void ADRWaterSource::OnEndOverlap(AActor* TargetActor)
{
    // 블루프린트에서 필요시 오버라이드
}

void ADRWaterSource::FillPlayerWater(AActor* TargetActor)
{
    if (!HasAuthority()) return;
    if (!bIsAvailable) return;

    ADRCharacter* PlayerCharacter = Cast<ADRCharacter>(TargetActor);
    if (!PlayerCharacter) return;

    UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(PlayerCharacter);
    if (!TargetASC) return;

    const UDRAttributeSet* TargetAS = Cast<UDRAttributeSet>(
        TargetASC->GetAttributeSet(UDRAttributeSet::StaticClass())
    );
    if (!TargetAS) return;

    // 이미 물이 가득 차있으면 무시
    if (FMath::IsNearlyEqual(TargetAS->GetWater(), TargetAS->GetMaxWater()))
    {
        return;
    }

    // 물 채우기 효과 적용
    if (WaterFillEffectClass)
    {
        FGameplayEffectContextHandle EffectContext = TargetASC->MakeEffectContext();
        EffectContext.AddSourceObject(this);

        FGameplayEffectSpecHandle SpecHandle = TargetASC->MakeOutgoingSpec(
            WaterFillEffectClass,
            1.f,
            EffectContext
        );

        if (SpecHandle.IsValid())
        {
            TargetASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());

            MulticastPlayWaterGainSound();

            // 사용됨 알림
            SetWaterSourceAvailable(false);
            StartRechargeTimer();

            // 블루프린트 이벤트 호출
            OnWaterSourceUsed(PlayerCharacter);

            // C++ 델리게이트 브로드캐스트 (튜토리얼 매니저 등 외부 리스너 통지)
            OnWaterSourceUsedDelegate.Broadcast(PlayerCharacter);
        }
    }
}

void ADRWaterSource::SetWaterSourceAvailable(bool bNewAvailable)
{
    if (!HasAuthority()) return;

    if (bIsAvailable != bNewAvailable)
    {
        bIsAvailable = bNewAvailable;
        UpdateAvailabilityVFX(bIsAvailable);
        OnRep_bIsAvailable();
    }
}

void ADRWaterSource::StartRechargeTimer()
{
    if (!HasAuthority()) return;

    GetWorld()->GetTimerManager().SetTimer(
        RechargeTimerHandle,
        this,
        &ADRWaterSource::OnSourceRecharged,
        RechargeDuration,
        false
    );
}

void ADRWaterSource::OnSourceRecharged()
{
    if (!HasAuthority()) return;

    SetWaterSourceAvailable(true);

    // 블루프린트 이벤트 호출
    OnWaterSourceRecharged();
}

void ADRWaterSource::BeginPlay()
{
    Super::BeginPlay();

    if (AvailableVFXSystem1 && AvailableVFXComponent1)
    {
        AvailableVFXComponent1->SetAsset(AvailableVFXSystem1);
    }

    if (AvailableVFXSystem2 && AvailableVFXComponent2)
    {
        AvailableVFXComponent2->SetAsset(AvailableVFXSystem2);
    }

    // 데디케이티드 서버는 들을 사람이 없다
    if (LoopAudioComponent && GetNetMode() != NM_DedicatedServer)
    {
        LoopAudioComponent->SetSound(UDRSoundDataAsset::Find(&UDRSoundDataAsset::WaterSourceLoopSound));
    }

    UpdateAvailabilityVFX(bIsAvailable);
}

void ADRWaterSource::UpdateAvailabilityVFX(bool bAvailable)
{
    if (AvailableVFXComponent1)
    {
        if (bAvailable)
        {
            AvailableVFXComponent1->Activate(true);
        }
        else
        {
            AvailableVFXComponent1->Deactivate();
        }
    }

    if (AvailableVFXComponent2)
    {
        if (bAvailable)
        {
            AvailableVFXComponent2->Activate(true);
        }
        else
        {
            AvailableVFXComponent2->Deactivate();
        }
    }

    if (LoopAudioComponent && LoopAudioComponent->GetSound())
    {
        const bool bPlaying = LoopAudioComponent->IsPlaying()
            && LoopAudioComponent->GetPlayState() != EAudioComponentPlayState::FadingOut;
        if (bAvailable && !bPlaying)
        {
            // 처음(BeginPlay)엔 페이드 없이 — 맵에 들어오자마자 서서히 커지면 어색하다
            LoopAudioComponent->FadeIn(HasActorBegunPlay() ? LoopSoundFadeTime : 0.f);
        }
        else if (!bAvailable && bPlaying)
        {
            LoopAudioComponent->FadeOut(LoopSoundFadeTime, 0.f);
        }
    }
}

void ADRWaterSource::OnRep_bIsAvailable()
{
    UpdateAvailabilityVFX(bIsAvailable);
    OnAvailabilityChanged(bIsAvailable);
}

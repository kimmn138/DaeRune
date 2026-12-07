// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "GameFramework/Actor.h"
#include "DRVFXEditorTools.generated.h"

class UNiagaraComponent;
class UNiagaraEmitter;
class UNiagaraScript;
class UNiagaraSystem;

/**
 * 나이아가라 에셋 점검 · 수정 도우미 — ★에디터 전용★ (게임 빌드에서는 본문이 비어 있다).
 * Python 은 이미터 설정(로컬 공간 등)을 읽고 쓸 수 없어서 C++ 로 둔다. 저장은 호출한 쪽이 한다.
 *   desc = unreal.DRVFXEditorTools.describe_niagara_system(sys)
 *   n = unreal.DRVFXEditorTools.set_niagara_emitters_local_space(sys, True)
 */
UCLASS()
class DAERUNEEDITOR_API UDRVFXEditorTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** 이미터마다 이름 · 켜짐 · 로컬 공간 · CPU/GPU · 렌더러 종류를 한 줄씩 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static FString DescribeNiagaraSystem(UNiagaraSystem* System);

	/**
	 * 모든 이미터의 Local Space 를 바꾸고 다시 컴파일한다 (바뀐 이미터 수를 돌려준다).
	 * 로컬 공간이면 입자가 컴포넌트를 따라 움직이고 컴포넌트 스케일도 입자 위치 · 크기에 먹는다.
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static int32 SetNiagaraEmittersLocalSpace(UNiagaraSystem* System, bool bLocalSpace);

	/** 이름이 EmitterName 인 이미터를 켜거나 끄고 다시 컴파일한다 (그런 이미터가 없으면 false) */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool SetNiagaraEmitterEnabled(UNiagaraSystem* System, const FString& EmitterName, bool bEnabled);

	/** 이미터 · 시스템 스크립트의 모듈 상수(스택에서 입력한 값)를 "스크립트 | 이름 | 값" 으로. NameFilter 가 비면 전부 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static FString DumpNiagaraModuleConstants(UNiagaraSystem* System, const FString& NameFilter);

	/**
	 * 이름에 NameContains 가 들어간 float / Vector2 / Vector3 / int(반올림 — 예: Spawn Count) 모듈 상수에 Factor 를 곱하고 다시 컴파일한다 (바꾼 값 수).
	 * 예) 스프라이트 크기 줄이기 — 나이아가라 스프라이트 크기는 컴포넌트 스케일을 따르지 않아서 에셋 값을 바꿔야 한다.
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static int32 ScaleNiagaraModuleConstants(UNiagaraSystem* System, const FString& NameContains, float Factor);

	/**
	 * 이미터(NE) 하나를 담은 새 시스템(NS) 에셋을 만든다 — 에디터의 "이미터로 시스템 만들기"와 같다 (이미터는 복사되어 들어간다).
	 * PackagePath 예) "/Game/Basic_VFX/Niagara/Dash". 같은 이름이 이미 있으면 null. 저장은 호출한 쪽이 한다.
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static UNiagaraSystem* CreateNiagaraSystemFromEmitter(UNiagaraEmitter* Emitter, const FString& PackagePath, const FString& AssetName);

	// ---- 이펙트 화풍 통일(2026-11-20) 도구: 점검 → Python 이 렌더러 · 커브 오브젝트를 직접 고침 → 다시 컴파일 ----

	/**
	 * DescribeNiagaraSystem 의 자세한 판 — 이미터 오브젝트 경로, 렌더러(경로 · 머티리얼 · 블렌드 · 서브 UV · 메시),
	 * 모듈(용도 · 켜짐), 데이터 인터페이스(경로 · 커브 키), 사용자 파라미터. 렌더러 · DI 경로는 Python find_object 로 잡아 고친다.
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static FString DescribeNiagaraSystemDetailed(UNiagaraSystem* System);

	/**
	 * 이름에 NameContains 가 들어간 모듈 상수를 ValueText 로 바꾸고 다시 컴파일한다 (바꾼 값 수).
	 * ValueText = 쉼표로 나눈 숫자: float "1.5" · int "3" · bool "1" · Vector2 "1,2" · Vector3/Position "1,2,3" · Vector4/Color "1,0.5,0,1".
	 * 이름은 "Constants.<이미터>.<모듈>.<입력>" 꼴이라 이미터 · 모듈까지 넣어 좁힌다.
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static int32 SetNiagaraModuleConstants(UNiagaraSystem* System, const FString& NameContains, const FString& ValueText);

	/** 이미터 EmitterName(빈 문자열 = 전부)에서 이름에 ModuleNameContains 가 들어간 모듈을 켜거나 끄고 다시 컴파일한다 (바꾼 모듈 수) */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static int32 SetNiagaraModulesEnabled(UNiagaraSystem* System, const FString& EmitterName, const FString& ModuleNameContains, bool bEnabled);

	/**
	 * DI 의 커브(이름 예: "Curve" · "RedCurve" · "AlphaCurve" · "XCurve")를 "시간:값;시간:값" 키로 바꾼다 (선형 보간).
	 * 그래프 노드에 변경을 알려 다음 컴파일이 캐시를 쓰지 않게 한다 — 끝나면 RecompileNiagaraSystem.
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool SetNiagaraCurveKeys(UObject* DataInterface, const FString& CurveName, const FString& KeysText);

	/** Python 이 렌더러 · DI 를 직접 고친 뒤 부른다 — 강제 재컴파일 + 대기 + dirty. bMarkGraphsChanged 면 이미터 그래프를 바뀐 것으로 표시 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static void RecompileNiagaraSystem(UNiagaraSystem* System, bool bMarkGraphsChanged);

	/** Source 시스템의 이미터를 복사해 Target 에 NewName 으로 넣는다 (Source 가 Target 이어도 된다 = 이미터 복제) */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool CopyNiagaraEmitter(UNiagaraSystem* Source, const FString& SourceEmitterName, UNiagaraSystem* Target, const FString& NewName);

	/** 이미터 에셋(NE · 엔진 템플릿)을 복사해 Target 에 NewName 으로 넣는다 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool AddNiagaraEmitterAsset(UNiagaraSystem* Target, UNiagaraEmitter* EmitterAsset, const FString& NewName);

	/** 이름이 EmitterName 인 이미터를 시스템에서 지운다 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool RemoveNiagaraEmitter(UNiagaraSystem* System, const FString& EmitterName);

	/** 이미터의 시뮬레이션을 CPU/GPU 로 바꾸고 다시 컴파일한다 (그런 이미터가 없으면 false) */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool SetNiagaraEmitterGPU(UNiagaraSystem* System, const FString& EmitterName, bool bGPU);

	/**
	 * 밀린 셰이더 · 에셋 컴파일을 모두 끝낸다 (남은 셰이더 작업 수, 0 이면 완료).
	 * 새 머티리얼 인스턴스는 셰이더가 백그라운드로 컴파일되는 동안 그려지지 않아 미리보기 캡처 전에 부른다.
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static int32 FinishShaderCompilation();

	// ---- 모듈 단위 조립 도구(2026-12-04 물대포 재작업): 템플릿 이미터 복사 → 모듈 추가 → 입력을 값 · 파라미터 · 동적 입력으로 채움 ----
	// Stage = "ParticleSpawn" · "ParticleUpdate" · "EmitterSpawn" · "EmitterUpdate" · "SystemSpawn" · "SystemUpdate" (System* 는 EmitterName 무시)
	// NodeName = 스택의 모듈 이름(DescribeNiagaraSystemDetailed / ListNiagaraStack 에 나오는 이름, 예 "AddVelocity001").
	//            동적 입력 노드도 같은 이름 규칙이라 SetNiagaraInputDynamic 이 돌려준 이름으로 그 입력을 다시 채울 수 있다.
	// InputName = 스택에 보이는 입력 이름(예 "Velocity Speed"). 정적 스위치(예 "Velocity Mode")도 같은 함수로 값을 넣는다.
	// 모든 함수는 끝에 다시 컴파일한다. 저장은 호출한 쪽이 한다.

	/** 빈 시스템(시스템 스크립트만) 에셋을 만든다. 같은 이름이 있으면 null */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static UNiagaraSystem* CreateEmptyNiagaraSystem(const FString& PackagePath, const FString& AssetName);

	/** Stage 스택에 모듈 스크립트를 넣는다 (TargetIndex = 스택 순서 위치, -1 = 끝). 새 모듈 이름을 돌려준다 (실패 시 빈 문자열) */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static FString AddNiagaraModule(UNiagaraSystem* System, const FString& EmitterName, const FString& Stage, UNiagaraScript* ModuleScript, int32 TargetIndex, const FString& SuggestedName);

	/** Stage 스택의 모듈 이름을 실행 순서대로 "인덱스: 이름 (켜짐)" 으로 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static FString ListNiagaraStack(UNiagaraSystem* System, const FString& EmitterName, const FString& Stage);

	/** 모듈 · 동적 입력 노드의 입력 목록 — 정적 스위치 값(열거형이면 선택지), 입력마다 타입과 지금 값(상수 · 연결 · 동적 입력 · DI) */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static FString DescribeNiagaraNodeInputs(UNiagaraSystem* System, const FString& EmitterName, const FString& NodeName);

	/**
	 * 입력에 상수를 넣는다 (기존 연결 · 동적 입력은 지운다). 정적 스위치면 스위치 값을 바꾼다.
	 * ValueText 는 SetNiagaraModuleConstants 와 같은 꼴, 열거형은 숫자 또는 이름(표시 이름도 됨), bool 은 "1"/"0"/"true".
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool SetNiagaraInputValue(UNiagaraSystem* System, const FString& EmitterName, const FString& NodeName, const FString& InputName, const FString& ValueText);

	/** 입력을 파라미터(예 "User.BeamEnd" · "Particles.Velocity" · "Engine.Owner.SystemXAxis")에 연결한다 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool LinkNiagaraInput(UNiagaraSystem* System, const FString& EmitterName, const FString& NodeName, const FString& InputName, const FString& ParameterName);

	/** 입력에 동적 입력 스크립트(예 Random Range Float)를 건다. 새 동적 입력 노드 이름을 돌려준다 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static FString SetNiagaraInputDynamic(UNiagaraSystem* System, const FString& EmitterName, const FString& NodeName, const FString& InputName, UNiagaraScript* DynamicInputScript, const FString& SuggestedName);

	/** 입력에 새 데이터 인터페이스(예 NiagaraDataInterfaceCurve)를 넣고 그 객체를 돌려준다 — 커브는 SetNiagaraCurveKeys 로 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static UObject* SetNiagaraInputDataInterface(UNiagaraSystem* System, const FString& EmitterName, const FString& NodeName, const FString& InputName, UClass* DataInterfaceClass);

	/** 입력의 덮어쓰기(연결 · 동적 입력 · 핀 값)를 지워 모듈 기본값으로 되돌린다 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool ResetNiagaraInput(UNiagaraSystem* System, const FString& EmitterName, const FString& NodeName, const FString& InputName);

	/**
	 * User 파라미터를 더한다. Name 은 "BeamEnd" 또는 "User.BeamEnd", TypeName = Float · Int · Bool · Vector2 · Vector · Position · Vector4 · LinearColor · Quat.
	 * 이미 있으면 기본값만 바꾼다.
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool AddNiagaraUserParameter(UNiagaraSystem* System, const FString& Name, const FString& TypeName, const FString& DefaultValueText);

	/** 이미터에 렌더러를 더하고 그 객체를 돌려준다 (속성은 Python import_property_text 로) */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static UObject* AddNiagaraRenderer(UNiagaraSystem* System, const FString& EmitterName, UClass* RendererClass);

	/** 이미터의 RendererIndex 번째 렌더러를 지운다 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool RemoveNiagaraRenderer(UNiagaraSystem* System, const FString& EmitterName, int32 RendererIndex);

	/** 이미터 하나의 Local Space */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool SetNiagaraEmitterLocalSpaceByName(UNiagaraSystem* System, const FString& EmitterName, bool bLocalSpace);

	/** 이미터 이름을 바꾼다 (상수 이름 "Constants.<이미터>..." 도 따라 바뀐다) */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool RenameNiagaraEmitter(UNiagaraSystem* System, const FString& OldName, const FString& NewName);

	/**
	 * 살아 있는 CPU 이미터의 입자 속성 값을 입자마다 한 줄씩 (예 Attributes = ["Position", "Velocity", "Scale", "SpriteRotation"]).
	 * 에디터 월드에 띄운 컴포넌트를 advance_simulation 으로 돌린 뒤 방향 · 속도 · 크기를 숫자로 확인할 때 (엔진의 *_DebugOnly 는 Python 에 없다).
	 * 로컬 공간 이미터는 로컬 값이다. MaxParticles 개까지
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static FString DumpNiagaraParticles(UNiagaraComponent* Component, const FString& EmitterName, const TArray<FString>& Attributes, int32 MaxParticles = 16);

	/**
	 * PIE 월드(WorldContextObject 의 월드)에 액터를 소환한다 — 충돌이 있어도 그 자리에(AlwaysSpawn). 폰이면 기본 컨트롤러도 붙인다.
	 * Python 에는 PIE 월드에 액터를 만드는 함수가 없다 (EditorLevelLibrary 는 에디터 월드, Summon 은 몸 앞 72uu 라 큰 보스는 충돌로 실패)
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static AActor* SpawnActorInWorld(UObject* WorldContextObject, TSubclassOf<AActor> ActorClass, FVector Location, FRotator Rotation);

	/** 두더지 검기(ADRS2MoleSlashWave)를 GA 처럼 지연 소환 + InitWave(속도 · 사거리 → 수명)로 띄운다 — 피해 없음 (시험용) */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static AActor* SpawnMoleSlashWaveForTest(UObject* WorldContextObject, TSubclassOf<AActor> WaveClass, FVector Location, FRotator Rotation, float Speed, float MaxRange);
};

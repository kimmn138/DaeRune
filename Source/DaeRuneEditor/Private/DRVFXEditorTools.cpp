// Copyright DaeRune

#include "DRVFXEditorTools.h"
#include "Actor/Stage2/DRS2MoleSlashWave.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

#include "NiagaraComponent.h"
#include "NiagaraDataSet.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraMeshRendererProperties.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraRibbonRendererProperties.h"
#include "NiagaraScript.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraDataInterface.h"
#include "Curves/RichCurve.h"
#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "UObject/UObjectHash.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "EdGraphSchema_Niagara.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeInput.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraScriptSource.h"
#include "NiagaraScriptVariable.h"
#include "NiagaraSystemFactoryNew.h"
#include "ShaderCompiler.h"
#include "UObject/Package.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#endif

#if WITH_EDITOR
namespace
{
	// 시스템 스크립트 + 이미터마다 모든 스크립트
	TArray<UNiagaraScript*> GatherScripts(UNiagaraSystem* System)
	{
		TArray<UNiagaraScript*> Scripts;
		Scripts.Add(System->GetSystemSpawnScript());
		Scripts.Add(System->GetSystemUpdateScript());
		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			if (const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData())
			{
				Data->GetScripts(Scripts, false);
			}
		}
		Scripts.RemoveAll([](const UNiagaraScript* S) { return S == nullptr; });
		return Scripts;
	}

	UNiagaraGraph* GetEmitterGraph(const FVersionedNiagaraEmitterData* Data)
	{
		const UNiagaraScriptSource* Source = Data ? Cast<UNiagaraScriptSource>(Data->GraphSource) : nullptr;
		return Source ? Source->NodeGraph : nullptr;
	}

	const TCHAR* UsageName(ENiagaraScriptUsage Usage)
	{
		switch (Usage)
		{
		case ENiagaraScriptUsage::EmitterSpawnScript: return TEXT("EmitterSpawn");
		case ENiagaraScriptUsage::EmitterUpdateScript: return TEXT("EmitterUpdate");
		case ENiagaraScriptUsage::ParticleSpawnScript:
		case ENiagaraScriptUsage::ParticleSpawnScriptInterpolated: return TEXT("ParticleSpawn");
		case ENiagaraScriptUsage::ParticleUpdateScript: return TEXT("ParticleUpdate");
		case ENiagaraScriptUsage::ParticleEventScript: return TEXT("Event");
		case ENiagaraScriptUsage::ParticleSimulationStageScript: return TEXT("SimStage");
		case ENiagaraScriptUsage::SystemSpawnScript: return TEXT("SystemSpawn");
		case ENiagaraScriptUsage::SystemUpdateScript: return TEXT("SystemUpdate");
		default: return TEXT("Other");
		}
	}

	FString CurveKeysToString(const FRichCurve& Curve)
	{
		FString Out;
		for (const FRichCurveKey& Key : Curve.GetConstRefOfKeys())
		{
			Out += FString::Printf(TEXT("%s%.3g:%.3g"), Out.IsEmpty() ? TEXT("") : TEXT(";"), Key.Time, Key.Value);
		}
		return Out;
	}

	FString MaterialSummary(UMaterialInterface* Material)
	{
		if (!Material) return TEXT("None");
		const UMaterial* Base = Material->GetMaterial();
		return FString::Printf(TEXT("%s[blend=%d unlit=%d]"), *Material->GetPathName(), (int32)Material->GetBlendMode(),
			Base ? (Base->GetShadingModels().HasShadingModel(MSM_Unlit) ? 1 : 0) : -1);
	}

	void FinishSystemEdit(UNiagaraSystem* System, bool bForce)
	{
		System->RequestCompile(bForce);
		System->WaitForCompilationComplete(true, false);
		System->MarkPackageDirty();
	}

	// ---- 모듈 단위 조립 도구 공용 ----

	FNiagaraEmitterHandle* FindEmitterHandle(UNiagaraSystem* System, const FString& EmitterName)
	{
		for (FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			if (Handle.GetName().ToString() == EmitterName)
			{
				return &Handle;
			}
		}
		return nullptr;
	}

	UNiagaraGraph* GetSystemGraph(UNiagaraSystem* System)
	{
		UNiagaraScript* Script = System ? System->GetSystemSpawnScript() : nullptr;
		UNiagaraScriptSource* Source = Script ? Cast<UNiagaraScriptSource>(Script->GetLatestSource()) : nullptr;
		return Source ? Source->NodeGraph : nullptr;
	}

	// 빈 이미터 이름 = 시스템 그래프
	UNiagaraGraph* GetGraphFor(UNiagaraSystem* System, const FString& EmitterName)
	{
		if (EmitterName.IsEmpty())
		{
			return GetSystemGraph(System);
		}
		FNiagaraEmitterHandle* Handle = FindEmitterHandle(System, EmitterName);
		return Handle ? GetEmitterGraph(Handle->GetEmitterData()) : nullptr;
	}

	bool ParseStage(const FString& Stage, ENiagaraScriptUsage& OutUsage)
	{
		if (Stage == TEXT("ParticleSpawn")) { OutUsage = ENiagaraScriptUsage::ParticleSpawnScript; return true; }
		if (Stage == TEXT("ParticleUpdate")) { OutUsage = ENiagaraScriptUsage::ParticleUpdateScript; return true; }
		if (Stage == TEXT("EmitterSpawn")) { OutUsage = ENiagaraScriptUsage::EmitterSpawnScript; return true; }
		if (Stage == TEXT("EmitterUpdate")) { OutUsage = ENiagaraScriptUsage::EmitterUpdateScript; return true; }
		if (Stage == TEXT("SystemSpawn")) { OutUsage = ENiagaraScriptUsage::SystemSpawnScript; return true; }
		if (Stage == TEXT("SystemUpdate")) { OutUsage = ENiagaraScriptUsage::SystemUpdateScript; return true; }
		return false;
	}

	bool IsSystemUsage(ENiagaraScriptUsage Usage)
	{
		return Usage == ENiagaraScriptUsage::SystemSpawnScript || Usage == ENiagaraScriptUsage::SystemUpdateScript;
	}

	bool IsParamMapPin(const UEdGraphPin* Pin)
	{
		return Pin && Pin->PinType.PinSubCategoryObject == FNiagaraTypeDefinition::GetParameterMapStruct();
	}

	UEdGraphPin* GetMapPin(UEdGraphNode* Node, EEdGraphPinDirection Direction)
	{
		if (!Node) return nullptr;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && Pin->Direction == Direction && IsParamMapPin(Pin) && !Pin->bOrphanedPin)
			{
				return Pin;
			}
		}
		return nullptr;
	}

	UNiagaraNodeFunctionCall* FindFunctionNode(UNiagaraGraph* Graph, const FString& NodeName)
	{
		if (!Graph) return nullptr;
		TArray<UNiagaraNodeFunctionCall*> Calls;
		Graph->GetNodesOfClass(Calls);
		for (UNiagaraNodeFunctionCall* Call : Calls)
		{
			if (Call && Call->GetFunctionName() == NodeName)
			{
				return Call;
			}
		}
		return nullptr;
	}

	// 스택 노드 바로 앞(파라미터 맵 입력 쪽)의 덮어쓰기 Map Set 노드 — 헤더가 Private 라 클래스 이름으로 가린다
	UEdGraphNode* FindOverrideNode(UEdGraphNode* StackNode)
	{
		UEdGraphPin* MapIn = GetMapPin(StackNode, EGPD_Input);
		if (!MapIn || MapIn->LinkedTo.Num() == 0 || !MapIn->LinkedTo[0]) return nullptr;
		UEdGraphNode* Previous = MapIn->LinkedTo[0]->GetOwningNode();
		return (Previous && Previous->GetClass()->GetName() == TEXT("NiagaraNodeParameterMapSet")) ? Previous : nullptr;
	}

	// 정적 스위치 입력은 함수 호출 노드 자신의 입력 핀(이름 = 입력 이름)이다
	UEdGraphPin* FindSwitchPin(UNiagaraNodeFunctionCall* Call, const FString& InputName)
	{
		for (UEdGraphPin* Pin : Call->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Input && !IsParamMapPin(Pin) && !Pin->bOrphanedPin && Pin->PinName.ToString() == InputName)
			{
				return Pin;
			}
		}
		return nullptr;
	}

	FString AliasedInputName(UNiagaraNodeFunctionCall* Call, const FString& InputName)
	{
		return Call->GetFunctionName() + TEXT(".") + InputName;
	}

	UEdGraphPin* FindOverridePin(UNiagaraNodeFunctionCall* Call, const FString& InputName)
	{
		UEdGraphNode* OverrideNode = FindOverrideNode(Call);
		if (!OverrideNode) return nullptr;
		const FString Aliased = AliasedInputName(Call, InputName);
		for (UEdGraphPin* Pin : OverrideNode->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Input && !Pin->bOrphanedPin && Pin->PinName.ToString() == Aliased)
			{
				return Pin;
			}
		}
		return nullptr;
	}

	UNiagaraScriptVariable* FindInputScriptVariable(UNiagaraNodeFunctionCall* Call, const FString& InputName)
	{
		UNiagaraGraph* Called = Call ? Call->GetCalledGraph() : nullptr;
		return Called ? Called->GetScriptVariable(FName(*(TEXT("Module.") + InputName))) : nullptr;
	}

	// 엔진 RemoveNodesForStackFunctionInputOverridePin(비공개 export) 의 간단판 — 덮어쓰기 핀에 매달린 값 노드를 지운다
	void RemoveOverrideValueNodes(UEdGraphPin& OverridePin)
	{
		if (OverridePin.LinkedTo.Num() == 0 || !OverridePin.LinkedTo[0])
		{
			return;
		}
		UEdGraphNode* ValueNode = OverridePin.LinkedTo[0]->GetOwningNode();
		UEdGraph* Graph = ValueNode ? ValueNode->GetGraph() : nullptr;
		if (!Graph)
		{
			OverridePin.BreakAllPinLinks();
			return;
		}
		Graph->Modify();

		if (UNiagaraNodeFunctionCall* DynamicInput = Cast<UNiagaraNodeFunctionCall>(ValueNode))
		{
			// 동적 입력 자신의 입력 덮어쓰기(같은 Map Set 노드에 "<노드>.<입력>" 핀)부터 지운다
			if (UEdGraphNode* InnerOverride = FindOverrideNode(DynamicInput))
			{
				const FString Prefix = DynamicInput->GetFunctionName() + TEXT(".");
				TArray<UEdGraphPin*> InnerPins;
				for (UEdGraphPin* Pin : InnerOverride->Pins)
				{
					if (Pin && Pin->Direction == EGPD_Input && !IsParamMapPin(Pin) && Pin->PinName.ToString().StartsWith(Prefix))
					{
						InnerPins.Add(Pin);
					}
				}
				InnerOverride->Modify();
				for (UEdGraphPin* Pin : InnerPins)
				{
					RemoveOverrideValueNodes(*Pin);
					InnerOverride->RemovePin(Pin);
				}

				// 맵 입력 + 추가 핀만 남았으면 이 Map Set 노드를 빼고 앞뒤를 다시 잇는다
				int32 RemainingInputs = 0;
				for (UEdGraphPin* Pin : InnerOverride->Pins)
				{
					if (Pin && Pin->Direction == EGPD_Input) ++RemainingInputs;
				}
				UEdGraphPin* InPin = GetMapPin(InnerOverride, EGPD_Input);
				UEdGraphPin* OutPin = GetMapPin(InnerOverride, EGPD_Output);
				if (RemainingInputs <= 2 && InPin && OutPin && InPin->LinkedTo.Num() == 1 && InPin->LinkedTo[0])
				{
					UEdGraphPin* Upstream = InPin->LinkedTo[0];
					TArray<UEdGraphPin*> Downstream;
					for (UEdGraphPin* Linked : OutPin->LinkedTo)
					{
						if (Linked && Linked->GetOwningNode() != DynamicInput) Downstream.Add(Linked);
					}
					InPin->BreakAllPinLinks();
					OutPin->BreakAllPinLinks();
					Graph->RemoveNode(InnerOverride);
					for (UEdGraphPin* Linked : Downstream)
					{
						Upstream->MakeLinkTo(Linked);
					}
				}
			}
			DynamicInput->BreakAllNodeLinks();
			Graph->RemoveNode(DynamicInput);
		}
		else
		{
			// 파라미터 연결(Map Get) · 데이터 인터페이스(Input 노드)
			ValueNode->BreakAllNodeLinks();
			Graph->RemoveNode(ValueNode);
		}
		OverridePin.BreakAllPinLinks();
	}

	TArray<float> ParseNumbers(const FString& Text)
	{
		TArray<FString> Parts;
		Text.ParseIntoArray(Parts, TEXT(","), true);
		TArray<float> Numbers;
		for (const FString& Part : Parts)
		{
			const FString Trimmed = Part.TrimStartAndEnd();
			if (!Trimmed.IsEmpty()) Numbers.Add(FCString::Atof(*Trimmed));
		}
		return Numbers;
	}

	// 문자열 값을 변수 데이터로 — Var 는 타입이 정해진 채로 들어온다
	bool FillVariable(const FString& Text, FNiagaraVariable& Var)
	{
		const FNiagaraTypeDefinition& InType = Var.GetType();
		const FNiagaraTypeDefinition Type = InType.IsStatic() ? InType.RemoveStaticDef() : InType;
		const FString Trimmed = Text.TrimStartAndEnd();
		const TArray<float> Numbers = ParseNumbers(Trimmed);
		auto Get = [&Numbers](int32 Index) { return Numbers.IsValidIndex(Index) ? Numbers[Index] : (Numbers.Num() > 0 ? Numbers.Last() : 0.f); };

		if (Type.IsEnum())
		{
			int32 Value = 0;
			if (Trimmed.IsNumeric())
			{
				Value = FCString::Atoi(*Trimmed);
			}
			else
			{
				const UEnum* Enum = Type.GetEnum();
				if (!Enum) return false;
				int64 Found = INDEX_NONE;
				for (int32 Index = 0; Index < Enum->NumEnums(); ++Index)
				{
					if (Enum->GetNameStringByIndex(Index) == Trimmed || Enum->GetDisplayNameTextByIndex(Index).ToString() == Trimmed
						|| Enum->GetAuthoredNameStringByIndex(Index) == Trimmed)
					{
						Found = Enum->GetValueByIndex(Index);
						break;
					}
				}
				if (Found == INDEX_NONE) return false;
				Value = (int32)Found;
			}
			Var.SetValue<int32>(Value);
			return true;
		}
		if (Type == FNiagaraTypeDefinition::GetBoolDef())
		{
			const bool bValue = Trimmed.Equals(TEXT("true"), ESearchCase::IgnoreCase) || (Numbers.Num() > 0 && Numbers[0] != 0.f);
			Var.SetValue<FNiagaraBool>(FNiagaraBool(bValue));
			return true;
		}
		if (Numbers.Num() == 0) return false;
		if (Type == FNiagaraTypeDefinition::GetIntDef()) { Var.SetValue<int32>(FMath::RoundToInt(Get(0))); return true; }
		if (Type == FNiagaraTypeDefinition::GetFloatDef()) { Var.SetValue<float>(Get(0)); return true; }
		if (Type == FNiagaraTypeDefinition::GetVec2Def()) { Var.SetValue<FVector2f>(FVector2f(Get(0), Get(1))); return true; }
		if (Type == FNiagaraTypeDefinition::GetVec3Def() || Type == FNiagaraTypeDefinition::GetPositionDef())
		{
			Var.SetValue<FVector3f>(FVector3f(Get(0), Get(1), Get(2)));
			return true;
		}
		if (Type == FNiagaraTypeDefinition::GetVec4Def()) { Var.SetValue<FVector4f>(FVector4f(Get(0), Get(1), Get(2), Get(3))); return true; }
		if (Type == FNiagaraTypeDefinition::GetQuatDef()) { Var.SetValue<FQuat4f>(FQuat4f(Get(0), Get(1), Get(2), Get(3))); return true; }
		if (Type == FNiagaraTypeDefinition::GetColorDef())
		{
			Var.SetValue<FLinearColor>(FLinearColor(Get(0), Get(1), Get(2), Numbers.Num() >= 4 ? Get(3) : 1.f));
			return true;
		}
		return false;
	}

	FString FormatTypedValue(const FNiagaraTypeDefinition& InType, const uint8* Data)
	{
		if (!Data) return TEXT("?");
		const FNiagaraTypeDefinition Type = InType.IsStatic() ? InType.RemoveStaticDef() : InType;
		if (Type.IsEnum())
		{
			const int32 Value = *(const int32*)Data;
			const UEnum* Enum = Type.GetEnum();
			return FString::Printf(TEXT("%d(%s)"), Value, Enum ? *Enum->GetDisplayNameTextByValue(Value).ToString() : TEXT("?"));
		}
		if (Type == FNiagaraTypeDefinition::GetFloatDef()) return FString::SanitizeFloat(*(const float*)Data);
		if (Type == FNiagaraTypeDefinition::GetVec2Def()) return ((const FVector2f*)Data)->ToString();
		if (Type == FNiagaraTypeDefinition::GetVec3Def() || Type == FNiagaraTypeDefinition::GetPositionDef()) return ((const FVector3f*)Data)->ToString();
		if (Type == FNiagaraTypeDefinition::GetIntDef()) return FString::FromInt(*(const int32*)Data);
		if (Type == FNiagaraTypeDefinition::GetBoolDef()) return (*(const int32*)Data) ? TEXT("true") : TEXT("false");
		if (Type == FNiagaraTypeDefinition::GetColorDef()) return ((const FLinearColor*)Data)->ToString();
		if (Type == FNiagaraTypeDefinition::GetVec4Def() || Type == FNiagaraTypeDefinition::GetQuatDef()) return ((const FVector4f*)Data)->ToString();
		return TEXT("?");
	}

	bool ParseTypeName(const FString& TypeName, FNiagaraTypeDefinition& OutType)
	{
		if (TypeName == TEXT("Float")) { OutType = FNiagaraTypeDefinition::GetFloatDef(); return true; }
		if (TypeName == TEXT("Int")) { OutType = FNiagaraTypeDefinition::GetIntDef(); return true; }
		if (TypeName == TEXT("Bool")) { OutType = FNiagaraTypeDefinition::GetBoolDef(); return true; }
		if (TypeName == TEXT("Vector2")) { OutType = FNiagaraTypeDefinition::GetVec2Def(); return true; }
		if (TypeName == TEXT("Vector") || TypeName == TEXT("Vector3")) { OutType = FNiagaraTypeDefinition::GetVec3Def(); return true; }
		if (TypeName == TEXT("Position")) { OutType = FNiagaraTypeDefinition::GetPositionDef(); return true; }
		if (TypeName == TEXT("Vector4")) { OutType = FNiagaraTypeDefinition::GetVec4Def(); return true; }
		if (TypeName == TEXT("LinearColor") || TypeName == TEXT("Color")) { OutType = FNiagaraTypeDefinition::GetColorDef(); return true; }
		if (TypeName == TEXT("Quat")) { OutType = FNiagaraTypeDefinition::GetQuatDef(); return true; }
		return false;
	}

	// 스택 순서(실행 순서)의 모듈 — 출력 노드에서 파라미터 맵 입력을 거슬러 올라간다
	TArray<UNiagaraNodeFunctionCall*> OrderedModules(UNiagaraNodeOutput* OutputNode)
	{
		TArray<UNiagaraNodeFunctionCall*> Modules;
		TSet<UEdGraphNode*> Seen;
		UEdGraphNode* Node = OutputNode;
		while (Node && !Seen.Contains(Node))
		{
			Seen.Add(Node);
			if (UNiagaraNodeFunctionCall* Call = Cast<UNiagaraNodeFunctionCall>(Node))
			{
				Modules.Insert(Call, 0);
			}
			UEdGraphPin* MapIn = GetMapPin(Node, EGPD_Input);
			Node = (MapIn && MapIn->LinkedTo.Num() > 0 && MapIn->LinkedTo[0]) ? MapIn->LinkedTo[0]->GetOwningNode() : nullptr;
		}
		return Modules;
	}

	// 입력의 상수(Rapid Iteration 파라미터) 이름 — 이미터 노드면 "Constants.<이미터>.<노드>.<입력>", 시스템 노드면 "Constants.<노드>.<입력>"
	FString RapidIterationName(UNiagaraSystem* System, const FString& EmitterName, UNiagaraNodeFunctionCall* Call, const FString& InputName)
	{
		if (EmitterName.IsEmpty())
		{
			return FString::Printf(TEXT("Constants.%s"), *AliasedInputName(Call, InputName));
		}
		FNiagaraEmitterHandle* Handle = FindEmitterHandle(System, EmitterName);
		const FString Unique = (Handle && Handle->GetInstance().Emitter) ? Handle->GetInstance().Emitter->GetUniqueEmitterName() : EmitterName;
		return FString::Printf(TEXT("Constants.%s.%s"), *Unique, *AliasedInputName(Call, InputName));
	}

	// 이름이 RIName 인 상수를 가진 스크립트들 (없으면 노드 용도로 고른 스크립트들)
	TArray<UNiagaraScript*> ScriptsForRapidIteration(UNiagaraSystem* System, const FString& EmitterName, UNiagaraNodeFunctionCall* Call, const FString& RIName)
	{
		TArray<UNiagaraScript*> Holding;
		for (UNiagaraScript* Script : GatherScripts(System))
		{
			for (const FNiagaraVariableWithOffset& Var : Script->RapidIterationParameters.ReadParameterVariables())
			{
				if (Var.GetName().ToString() == RIName)
				{
					Holding.Add(Script);
					break;
				}
			}
		}
		if (Holding.Num() > 0) return Holding;

		const ENiagaraScriptUsage Usage = FNiagaraStackGraphUtilities::GetOutputNodeUsage(*Call);
		const bool bEmitterStage = Usage == ENiagaraScriptUsage::EmitterSpawnScript || Usage == ENiagaraScriptUsage::EmitterUpdateScript;
		if (IsSystemUsage(Usage) || bEmitterStage)
		{
			Holding.Add(Usage == ENiagaraScriptUsage::SystemSpawnScript || Usage == ENiagaraScriptUsage::EmitterSpawnScript
				? System->GetSystemSpawnScript() : System->GetSystemUpdateScript());
		}
		if (FNiagaraEmitterHandle* Handle = FindEmitterHandle(System, EmitterName))
		{
			TArray<UNiagaraScript*> EmitterScripts;
			Handle->GetEmitterData()->GetScripts(EmitterScripts, false);
			for (UNiagaraScript* Script : EmitterScripts)
			{
				if (!Script) continue;
				const ENiagaraScriptUsage ScriptUsage = Script->GetUsage();
				const bool bSpawn = Usage == ENiagaraScriptUsage::ParticleSpawnScript || Usage == ENiagaraScriptUsage::ParticleSpawnScriptInterpolated;
				if (ScriptUsage == Usage
					|| (bSpawn && (ScriptUsage == ENiagaraScriptUsage::ParticleSpawnScript || ScriptUsage == ENiagaraScriptUsage::ParticleSpawnScriptInterpolated)))
				{
					Holding.AddUnique(Script);
				}
			}
		}
		return Holding;
	}

	struct FResolvedNode
	{
		UNiagaraGraph* Graph = nullptr;
		UNiagaraNodeFunctionCall* Call = nullptr;
	};

	FResolvedNode ResolveNode(UNiagaraSystem* System, const FString& EmitterName, const FString& NodeName)
	{
		FResolvedNode Result;
		if (!System) return Result;
		Result.Graph = GetGraphFor(System, EmitterName);
		Result.Call = FindFunctionNode(Result.Graph, NodeName);
		if (!Result.Call)
		{
			UE_LOG(LogTemp, Warning, TEXT("[DRVFX] 노드를 못 찾음: %s / %s / %s"), *GetNameSafe(System), *EmitterName, *NodeName);
		}
		return Result;
	}

	// 입력 덮어쓰기 핀을 (없으면 만들어) 비워서 돌려준다
	UEdGraphPin* PrepareEmptyOverridePin(UNiagaraNodeFunctionCall* Call, const FString& InputName, UNiagaraScriptVariable*& OutScriptVariable)
	{
		OutScriptVariable = FindInputScriptVariable(Call, InputName);
		if (!OutScriptVariable)
		{
			UE_LOG(LogTemp, Warning, TEXT("[DRVFX] 입력을 못 찾음: %s.%s"), *Call->GetFunctionName(), *InputName);
			return nullptr;
		}
		if (UEdGraphPin* Existing = FindOverridePin(Call, InputName))
		{
			RemoveOverrideValueNodes(*Existing);
		}
		const FNiagaraParameterHandle Aliased = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
			FNiagaraParameterHandle(FName(*(TEXT("Module.") + InputName))), Call);
		UEdGraphPin& Pin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(
			*Call, Aliased, OutScriptVariable->Variable.GetType(), OutScriptVariable->Metadata.GetVariableGuid(), FGuid());
		return &Pin;
	}
}
#endif

FString UDRVFXEditorTools::DescribeNiagaraSystem(UNiagaraSystem* System)
{
	FString Out;
#if WITH_EDITOR
	if (!System) return TEXT("null");
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
		if (!Data) continue;
		FString Renderers;
		for (const UNiagaraRendererProperties* Renderer : Data->GetRenderers())
		{
			if (Renderer) Renderers += Renderer->GetClass()->GetName() + TEXT(" ");
		}
		Out += FString::Printf(TEXT("%s enabled=%d local=%d sim=%s renderers=%s\n"),
			*Handle.GetName().ToString(), Handle.GetIsEnabled() ? 1 : 0, Data->bLocalSpace ? 1 : 0,
			Data->SimTarget == ENiagaraSimTarget::GPUComputeSim ? TEXT("GPU") : TEXT("CPU"), *Renderers);
	}
#endif
	return Out;
}

int32 UDRVFXEditorTools::SetNiagaraEmittersLocalSpace(UNiagaraSystem* System, bool bLocalSpace)
{
	int32 Changed = 0;
#if WITH_EDITOR
	if (!System) return 0;
	System->Modify();
	for (FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
		if (!Data || Data->bLocalSpace == bLocalSpace) continue;
		if (UNiagaraEmitter* Emitter = Handle.GetInstance().Emitter)
		{
			Emitter->Modify();
		}
		Data->bLocalSpace = bLocalSpace;
		++Changed;
	}
	if (Changed > 0)
	{
		System->RequestCompile(true);
		System->WaitForCompilationComplete(true, false);
		System->MarkPackageDirty();
	}
#endif
	return Changed;
}

bool UDRVFXEditorTools::SetNiagaraEmitterEnabled(UNiagaraSystem* System, const FString& EmitterName, bool bEnabled)
{
#if WITH_EDITOR
	if (!System) return false;
	for (FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (Handle.GetName().ToString() != EmitterName) continue;
		System->Modify();
		if (Handle.SetIsEnabled(bEnabled, *System, true))
		{
			System->WaitForCompilationComplete(true, false);
			System->MarkPackageDirty();
		}
		return true;
	}
#endif
	return false;
}

FString UDRVFXEditorTools::DumpNiagaraModuleConstants(UNiagaraSystem* System, const FString& NameFilter)
{
	FString Out;
#if WITH_EDITOR
	if (!System) return TEXT("null");
	for (UNiagaraScript* Script : GatherScripts(System))
	{
		const FNiagaraParameterStore& Store = Script->RapidIterationParameters;
		for (const FNiagaraVariableWithOffset& Var : Store.ReadParameterVariables())
		{
			const FString Name = Var.GetName().ToString();
			if (!NameFilter.IsEmpty() && !Name.Contains(NameFilter)) continue;
			const uint8* Data = Store.GetParameterData(Var.Offset);
			FString Value = TEXT("?");
			if (Var.GetType() == FNiagaraTypeDefinition::GetFloatDef()) Value = FString::SanitizeFloat(*(const float*)Data);
			else if (Var.GetType() == FNiagaraTypeDefinition::GetVec2Def()) Value = ((const FVector2f*)Data)->ToString();
			else if (Var.GetType() == FNiagaraTypeDefinition::GetVec3Def()) Value = ((const FVector3f*)Data)->ToString();
			else if (Var.GetType() == FNiagaraTypeDefinition::GetIntDef()) Value = FString::FromInt(*(const int32*)Data);
			else if (Var.GetType() == FNiagaraTypeDefinition::GetBoolDef()) Value = (*(const int32*)Data) ? TEXT("true") : TEXT("false");
			else if (Var.GetType() == FNiagaraTypeDefinition::GetColorDef()) Value = ((const FLinearColor*)Data)->ToString();
			else if (Var.GetType() == FNiagaraTypeDefinition::GetVec4Def()) Value = ((const FVector4f*)Data)->ToString();
			else if (Var.GetType() == FNiagaraTypeDefinition::GetPositionDef()) Value = ((const FVector3f*)Data)->ToString();
			else if (Var.GetType().IsEnum()) Value = FString::Printf(TEXT("enum %d"), *(const int32*)Data);
			Out += FString::Printf(TEXT("%s | %s | %s\n"), *Script->GetName(), *Name, *Value);
		}
	}
#endif
	return Out;
}

int32 UDRVFXEditorTools::ScaleNiagaraModuleConstants(UNiagaraSystem* System, const FString& NameContains, float Factor)
{
	int32 Changed = 0;
#if WITH_EDITOR
	if (!System || NameContains.IsEmpty()) return 0;
	System->Modify();
	for (UNiagaraScript* Script : GatherScripts(System))
	{
		FNiagaraParameterStore& Store = Script->RapidIterationParameters;
		bool bScriptChanged = false;
		for (const FNiagaraVariableWithOffset& Var : Store.ReadParameterVariables())
		{
			if (!Var.GetName().ToString().Contains(NameContains)) continue;
			const uint8* Data = Store.GetParameterData(Var.Offset);
			if (Var.GetType() == FNiagaraTypeDefinition::GetFloatDef())
			{
				const float V = *(const float*)Data * Factor;
				Store.SetParameterData((const uint8*)&V, Var.Offset, sizeof(V));
			}
			else if (Var.GetType() == FNiagaraTypeDefinition::GetVec2Def())
			{
				const FVector2f V = *(const FVector2f*)Data * Factor;
				Store.SetParameterData((const uint8*)&V, Var.Offset, sizeof(V));
			}
			else if (Var.GetType() == FNiagaraTypeDefinition::GetVec3Def())
			{
				const FVector3f V = *(const FVector3f*)Data * Factor;
				Store.SetParameterData((const uint8*)&V, Var.Offset, sizeof(V));
			}
			else if (Var.GetType() == FNiagaraTypeDefinition::GetIntDef())
			{
				const int32 V = FMath::RoundToInt(*(const int32*)Data * Factor);
				Store.SetParameterData((const uint8*)&V, Var.Offset, sizeof(V));
			}
			else
			{
				continue;
			}
			if (!bScriptChanged) { Script->Modify(); bScriptChanged = true; }
			++Changed;
		}
	}
	if (Changed > 0)
	{
		System->RequestCompile(true);
		System->WaitForCompilationComplete(true, false);
		System->MarkPackageDirty();
	}
#endif
	return Changed;
}

UNiagaraSystem* UDRVFXEditorTools::CreateNiagaraSystemFromEmitter(UNiagaraEmitter* Emitter, const FString& PackagePath, const FString& AssetName)
{
#if WITH_EDITOR
	if (!Emitter || PackagePath.IsEmpty() || AssetName.IsEmpty()) return nullptr;

	const FString PackageName = PackagePath / AssetName;
	if (FindPackage(nullptr, *PackageName) || FPackageName::DoesPackageExist(PackageName)) return nullptr;

	UPackage* Package = CreatePackage(*PackageName);
	UNiagaraSystem* System = NewObject<UNiagaraSystem>(Package, FName(*AssetName), RF_Public | RF_Standalone | RF_Transactional);

	// UNiagaraSystemFactoryNew::FactoryCreateNew 의 "이미터로 만들기" 경로와 같은 순서
	UNiagaraSystemFactoryNew::InitializeSystem(System, true);
	FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Emitter, Emitter->GetExposedVersion().VersionGuid);
	System->RequestCompile(false);
	System->WaitForCompilationComplete(true, false);

	FAssetRegistryModule::AssetCreated(System);
	Package->MarkPackageDirty();
	return System;
#else
	return nullptr;
#endif
}

FString UDRVFXEditorTools::DescribeNiagaraSystemDetailed(UNiagaraSystem* System)
{
	FString Out;
#if WITH_EDITOR
	if (!System) return TEXT("null");
	Out += FString::Printf(TEXT("SYSTEM %s warmup=%.2f fixedBounds=%d\n"), *System->GetPathName(), System->GetWarmupTime(), System->bFixedBounds ? 1 : 0);

	TArray<FNiagaraVariable> UserVariables;
	System->GetExposedParameters().GetParameters(UserVariables);
	for (const FNiagaraVariable& Variable : UserVariables)
	{
		Out += FString::Printf(TEXT("  USER %s : %s\n"), *Variable.GetName().ToString(), *Variable.GetType().GetName());
	}

	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
		if (!Data) continue;
		Out += FString::Printf(TEXT("EMITTER %s enabled=%d local=%d sim=%s obj=%s\n"),
			*Handle.GetName().ToString(), Handle.GetIsEnabled() ? 1 : 0, Data->bLocalSpace ? 1 : 0,
			Data->SimTarget == ENiagaraSimTarget::GPUComputeSim ? TEXT("GPU") : TEXT("CPU"),
			*GetPathNameSafe(Handle.GetInstance().Emitter));

		int32 RendererIndex = 0;
		for (UNiagaraRendererProperties* Renderer : Data->GetRenderers())
		{
			if (!Renderer) { ++RendererIndex; continue; }
			FString Line = FString::Printf(TEXT("  R%d %s enabled=%d path=%s"), RendererIndex++,
				*Renderer->GetClass()->GetName(), Renderer->GetIsEnabled() ? 1 : 0, *Renderer->GetPathName());
			if (const UNiagaraSpriteRendererProperties* Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
			{
				Line += FString::Printf(TEXT(" subUV=%gx%g align=%d facing=%d pivot=(%g,%g)"), Sprite->SubImageSize.X, Sprite->SubImageSize.Y,
					(int32)Sprite->Alignment, (int32)Sprite->FacingMode, Sprite->PivotInUVSpace.X, Sprite->PivotInUVSpace.Y);
			}
			else if (const UNiagaraMeshRendererProperties* Mesh = Cast<UNiagaraMeshRendererProperties>(Renderer))
			{
				for (const FNiagaraMeshRendererMeshProperties& MeshProps : Mesh->Meshes)
				{
					Line += TEXT(" mesh=") + GetPathNameSafe(MeshProps.Mesh);
				}
				Line += FString::Printf(TEXT(" override=%d facing=%d"), Mesh->bOverrideMaterials ? 1 : 0, (int32)Mesh->FacingMode);
			}
			else if (const UNiagaraRibbonRendererProperties* Ribbon = Cast<UNiagaraRibbonRendererProperties>(Renderer))
			{
				Line += FString::Printf(TEXT(" facing=%d"), (int32)Ribbon->FacingMode);
			}
			TArray<UMaterialInterface*> Materials;
			Renderer->GetUsedMaterials(nullptr, Materials);
			for (UMaterialInterface* Material : Materials)
			{
				Line += TEXT(" mat=") + MaterialSummary(Material);
			}
			Out += Line + TEXT("\n");
		}

		UNiagaraGraph* Graph = GetEmitterGraph(Data);
		if (!Graph) continue;

		TArray<UNiagaraNodeFunctionCall*> Calls;
		Graph->GetNodesOfClass(Calls);
		for (UNiagaraNodeFunctionCall* Call : Calls)
		{
			const bool bModule = Call->FunctionScript && Call->FunctionScript->IsModuleScript();
			FString Feeds;
			if (!bModule)
			{
				// 동적 입력(커브 등)이 어느 모듈 입력에 꽂혔는지 — 오버라이드 핀 이름이 "모듈.입력" 이다
				for (const UEdGraphPin* Pin : Call->Pins)
				{
					if (!Pin || Pin->Direction != EGPD_Output) continue;
					for (const UEdGraphPin* Linked : Pin->LinkedTo)
					{
						if (Linked) Feeds += TEXT(" -> ") + Linked->PinName.ToString();
					}
				}
			}
			Out += FString::Printf(TEXT("  %s [%s] %s enabled=%d%s\n"), bModule ? TEXT("M") : TEXT("  fn"),
				UsageName(FNiagaraStackGraphUtilities::GetOutputNodeUsage(*Call)), *Call->GetFunctionName(), Call->IsNodeEnabled() ? 1 : 0, *Feeds);
		}

		TArray<UObject*> Subobjects;
		GetObjectsWithOuter(Graph, Subobjects, true);
		for (UObject* Object : Subobjects)
		{
			UNiagaraDataInterface* DataInterface = Cast<UNiagaraDataInterface>(Object);
			if (!DataInterface) continue;
			FString Owner;
			if (const UNiagaraNodeInput* InputNode = Cast<UNiagaraNodeInput>(DataInterface->GetOuter()))
			{
				Owner = InputNode->Input.GetName().ToString();
			}
			FString Line = FString::Printf(TEXT("  DI %s (%s) for=%s"), *DataInterface->GetPathName(), *DataInterface->GetClass()->GetName(), *Owner);
			for (TFieldIterator<FStructProperty> It(DataInterface->GetClass()); It; ++It)
			{
				if (It->Struct != FRichCurve::StaticStruct() || It->GetName().Contains(TEXT("Cooked"))) continue;
				Line += FString::Printf(TEXT(" %s[%s]"), *It->GetName(), *CurveKeysToString(*It->ContainerPtrToValuePtr<FRichCurve>(DataInterface)));
			}
			for (TFieldIterator<FObjectPropertyBase> It(DataInterface->GetClass()); It; ++It)
			{
				if (UObject* Referenced = It->GetObjectPropertyValue_InContainer(DataInterface))
				{
					Line += FString::Printf(TEXT(" %s=%s"), *It->GetName(), *Referenced->GetPathName());
				}
			}
			Out += Line + TEXT("\n");
		}
	}
#endif
	return Out;
}

int32 UDRVFXEditorTools::SetNiagaraModuleConstants(UNiagaraSystem* System, const FString& NameContains, const FString& ValueText)
{
	int32 Changed = 0;
#if WITH_EDITOR
	if (!System || NameContains.IsEmpty()) return 0;

	TArray<FString> Parts;
	ValueText.ParseIntoArray(Parts, TEXT(","), true);
	TArray<float> Numbers;
	for (const FString& Part : Parts)
	{
		Numbers.Add(FCString::Atof(*Part.TrimStartAndEnd()));
	}
	if (Numbers.Num() == 0) return 0;
	auto Get = [&Numbers](int32 Index) { return Numbers.IsValidIndex(Index) ? Numbers[Index] : Numbers.Last(); };

	System->Modify();
	for (UNiagaraScript* Script : GatherScripts(System))
	{
		FNiagaraParameterStore& Store = Script->RapidIterationParameters;
		bool bScriptChanged = false;
		for (const FNiagaraVariableWithOffset& Var : Store.ReadParameterVariables())
		{
			if (!Var.GetName().ToString().Contains(NameContains)) continue;
			const FNiagaraTypeDefinition& Type = Var.GetType();
			if (!bScriptChanged) { Script->Modify(); bScriptChanged = true; }

			if (Type == FNiagaraTypeDefinition::GetFloatDef())
			{
				const float V = Get(0);
				Store.SetParameterData((const uint8*)&V, Var.Offset, sizeof(V));
			}
			else if (Type == FNiagaraTypeDefinition::GetBoolDef())
			{
				const FNiagaraBool V(Get(0) != 0.0f);
				Store.SetParameterData((const uint8*)&V, Var.Offset, sizeof(V));
			}
			else if (Type == FNiagaraTypeDefinition::GetIntDef() || Type.IsEnum())
			{
				const int32 V = FMath::RoundToInt(Get(0));
				Store.SetParameterData((const uint8*)&V, Var.Offset, sizeof(V));
			}
			else if (Type == FNiagaraTypeDefinition::GetVec2Def())
			{
				const FVector2f V(Get(0), Get(1));
				Store.SetParameterData((const uint8*)&V, Var.Offset, sizeof(V));
			}
			else if (Type == FNiagaraTypeDefinition::GetVec3Def() || Type == FNiagaraTypeDefinition::GetPositionDef())
			{
				const FVector3f V(Get(0), Get(1), Get(2));
				Store.SetParameterData((const uint8*)&V, Var.Offset, sizeof(V));
			}
			else if (Type == FNiagaraTypeDefinition::GetVec4Def() || Type == FNiagaraTypeDefinition::GetQuatDef())
			{
				const FVector4f V(Get(0), Get(1), Get(2), Get(3));
				Store.SetParameterData((const uint8*)&V, Var.Offset, sizeof(V));
			}
			else if (Type == FNiagaraTypeDefinition::GetColorDef())
			{
				const FLinearColor V(Get(0), Get(1), Get(2), Numbers.Num() >= 4 ? Get(3) : 1.0f);
				Store.SetParameterData((const uint8*)&V, Var.Offset, sizeof(V));
			}
			else
			{
				continue;
			}
			UE_LOG(LogTemp, Display, TEXT("[DRVFX] %s | %s = %s"), *Script->GetName(), *Var.GetName().ToString(), *ValueText);
			++Changed;
		}
	}
	if (Changed > 0)
	{
		FinishSystemEdit(System, true);
	}
#endif
	return Changed;
}

int32 UDRVFXEditorTools::SetNiagaraModulesEnabled(UNiagaraSystem* System, const FString& EmitterName, const FString& ModuleNameContains, bool bEnabled)
{
	int32 Changed = 0;
#if WITH_EDITOR
	if (!System || ModuleNameContains.IsEmpty()) return 0;
	System->Modify();
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (!EmitterName.IsEmpty() && Handle.GetName().ToString() != EmitterName) continue;
		UNiagaraGraph* Graph = GetEmitterGraph(Handle.GetEmitterData());
		if (!Graph) continue;

		TArray<UNiagaraNodeFunctionCall*> Calls;
		Graph->GetNodesOfClass(Calls);
		for (UNiagaraNodeFunctionCall* Call : Calls)
		{
			if (!Call->FunctionScript || !Call->FunctionScript->IsModuleScript()) continue;
			if (!Call->GetFunctionName().Contains(ModuleNameContains) || Call->IsNodeEnabled() == bEnabled) continue;
			FNiagaraStackGraphUtilities::SetModuleIsEnabled(*Call, bEnabled);
			++Changed;
		}
	}
	if (Changed > 0)
	{
		FinishSystemEdit(System, true);
	}
#endif
	return Changed;
}

bool UDRVFXEditorTools::SetNiagaraCurveKeys(UObject* DataInterface, const FString& CurveName, const FString& KeysText)
{
#if WITH_EDITOR
	FStructProperty* Property = DataInterface ? FindFProperty<FStructProperty>(DataInterface->GetClass(), FName(*CurveName)) : nullptr;
	if (!Property || Property->Struct != FRichCurve::StaticStruct()) return false;

	TArray<FString> Pairs;
	KeysText.ParseIntoArray(Pairs, TEXT(";"), true);
	if (Pairs.Num() == 0) return false;

	DataInterface->Modify();
	FRichCurve* Curve = Property->ContainerPtrToValuePtr<FRichCurve>(DataInterface);
	Curve->Reset();
	for (const FString& Pair : Pairs)
	{
		// "시간:값" (선형) 또는 "시간:값:c" (부드럽게)
		TArray<FString> Fields;
		Pair.ParseIntoArray(Fields, TEXT(":"), true);
		if (Fields.Num() < 2) continue;
		const FKeyHandle Key = Curve->AddKey(FCString::Atof(*Fields[0]), FCString::Atof(*Fields[1]));
		Curve->SetKeyInterpMode(Key, Fields.Num() >= 3 && Fields[2].TrimStartAndEnd() == TEXT("c") ? RCIM_Cubic : RCIM_Linear);
	}
	Curve->AutoSetTangents();

	FPropertyChangedEvent ChangedEvent(Property, EPropertyChangeType::ValueSet);
	DataInterface->PostEditChangeProperty(ChangedEvent);
	if (UNiagaraNode* Node = Cast<UNiagaraNode>(DataInterface->GetOuter()))
	{
		Node->MarkNodeRequiresSynchronization(TEXT("DRVFX curve keys"), true);
	}
	DataInterface->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

void UDRVFXEditorTools::RecompileNiagaraSystem(UNiagaraSystem* System, bool bMarkGraphsChanged)
{
#if WITH_EDITOR
	if (!System) return;
	System->Modify();
	if (bMarkGraphsChanged)
	{
		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			if (UEdGraph* Graph = GetEmitterGraph(Handle.GetEmitterData()))
			{
				Graph->NotifyGraphChanged();
			}
		}
	}
	FinishSystemEdit(System, true);
#endif
}

bool UDRVFXEditorTools::CopyNiagaraEmitter(UNiagaraSystem* Source, const FString& SourceEmitterName, UNiagaraSystem* Target, const FString& NewName)
{
#if WITH_EDITOR
	if (!Source || !Target) return false;
	FVersionedNiagaraEmitter Instance;
	for (const FNiagaraEmitterHandle& Handle : Source->GetEmitterHandles())
	{
		if (Handle.GetName().ToString() == SourceEmitterName)
		{
			Instance = Handle.GetInstance();
			break;
		}
	}
	if (!Instance.Emitter) return false;

	Target->Modify();
	const FGuid NewId = FNiagaraEditorUtilities::AddEmitterToSystem(*Target, *Instance.Emitter, Instance.Version);
	for (FNiagaraEmitterHandle& Handle : Target->GetEmitterHandles())
	{
		if (Handle.GetId() == NewId && !NewName.IsEmpty())
		{
			Handle.SetName(FName(*NewName), *Target);
			break;
		}
	}
	FinishSystemEdit(Target, false);
	return true;
#else
	return false;
#endif
}

bool UDRVFXEditorTools::AddNiagaraEmitterAsset(UNiagaraSystem* Target, UNiagaraEmitter* EmitterAsset, const FString& NewName)
{
#if WITH_EDITOR
	if (!Target || !EmitterAsset) return false;
	Target->Modify();
	const FGuid NewId = FNiagaraEditorUtilities::AddEmitterToSystem(*Target, *EmitterAsset, EmitterAsset->GetExposedVersion().VersionGuid);
	for (FNiagaraEmitterHandle& Handle : Target->GetEmitterHandles())
	{
		if (Handle.GetId() == NewId && !NewName.IsEmpty())
		{
			Handle.SetName(FName(*NewName), *Target);
			break;
		}
	}
	FinishSystemEdit(Target, false);
	return true;
#else
	return false;
#endif
}

bool UDRVFXEditorTools::RemoveNiagaraEmitter(UNiagaraSystem* System, const FString& EmitterName)
{
#if WITH_EDITOR
	if (!System) return false;
	TSet<FGuid> ToRemove;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (Handle.GetName().ToString() == EmitterName)
		{
			ToRemove.Add(Handle.GetId());
		}
	}
	if (ToRemove.Num() == 0) return false;
	System->Modify();
	System->RemoveEmitterHandlesById(ToRemove);
	FinishSystemEdit(System, false);
	return true;
#else
	return false;
#endif
}

bool UDRVFXEditorTools::SetNiagaraEmitterGPU(UNiagaraSystem* System, const FString& EmitterName, bool bGPU)
{
#if WITH_EDITOR
	if (!System) return false;
	for (FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (Handle.GetName().ToString() != EmitterName) continue;
		FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
		if (!Data) return false;
		System->Modify();
		if (UNiagaraEmitter* Emitter = Handle.GetInstance().Emitter)
		{
			Emitter->Modify();
		}
		Data->SimTarget = bGPU ? ENiagaraSimTarget::GPUComputeSim : ENiagaraSimTarget::CPUSim;
		// GPU 는 고정 경계가 필요하다 — 없으면 동적으로 잡게 둔다
		FinishSystemEdit(System, true);
		return true;
	}
#endif
	return false;
}

int32 UDRVFXEditorTools::FinishShaderCompilation()
{
#if WITH_EDITOR
	if (GShaderCompilingManager)
	{
		GShaderCompilingManager->FinishAllCompilation();
		return GShaderCompilingManager->GetNumRemainingJobs();
	}
#endif
	return 0;
}

// ======================= 모듈 단위 조립 도구 (2026-12-04) =======================

UNiagaraSystem* UDRVFXEditorTools::CreateEmptyNiagaraSystem(const FString& PackagePath, const FString& AssetName)
{
#if WITH_EDITOR
	if (PackagePath.IsEmpty() || AssetName.IsEmpty()) return nullptr;
	const FString PackageName = PackagePath / AssetName;
	if (FindPackage(nullptr, *PackageName) || FPackageName::DoesPackageExist(PackageName)) return nullptr;

	UPackage* Package = CreatePackage(*PackageName);
	UNiagaraSystem* System = NewObject<UNiagaraSystem>(Package, FName(*AssetName), RF_Public | RF_Standalone | RF_Transactional);
	UNiagaraSystemFactoryNew::InitializeSystem(System, true);
	System->RequestCompile(false);
	System->WaitForCompilationComplete(true, false);

	FAssetRegistryModule::AssetCreated(System);
	Package->MarkPackageDirty();
	return System;
#else
	return nullptr;
#endif
}

FString UDRVFXEditorTools::AddNiagaraModule(UNiagaraSystem* System, const FString& EmitterName, const FString& Stage, UNiagaraScript* ModuleScript, int32 TargetIndex, const FString& SuggestedName)
{
#if WITH_EDITOR
	ENiagaraScriptUsage Usage;
	if (!System || !ModuleScript || !ParseStage(Stage, Usage)) return FString();

	UNiagaraGraph* Graph = IsSystemUsage(Usage) ? GetSystemGraph(System) : GetGraphFor(System, EmitterName);
	UNiagaraNodeOutput* Output = Graph ? Graph->FindEquivalentOutputNode(Usage, FGuid()) : nullptr;
	if (!Output)
	{
		UE_LOG(LogTemp, Warning, TEXT("[DRVFX] 스택 출력 노드를 못 찾음: %s / %s"), *EmitterName, *Stage);
		return FString();
	}

	System->Modify();
	Graph->Modify();
	UNiagaraNodeFunctionCall* Node = FNiagaraStackGraphUtilities::AddScriptModuleToStack(ModuleScript, *Output, TargetIndex, SuggestedName);
	FinishSystemEdit(System, true);
	return Node ? Node->GetFunctionName() : FString();
#else
	return FString();
#endif
}

FString UDRVFXEditorTools::ListNiagaraStack(UNiagaraSystem* System, const FString& EmitterName, const FString& Stage)
{
	FString Out;
#if WITH_EDITOR
	ENiagaraScriptUsage Usage;
	if (!System || !ParseStage(Stage, Usage)) return TEXT("bad args");
	UNiagaraGraph* Graph = IsSystemUsage(Usage) ? GetSystemGraph(System) : GetGraphFor(System, EmitterName);
	UNiagaraNodeOutput* Output = Graph ? Graph->FindEquivalentOutputNode(Usage, FGuid()) : nullptr;
	if (!Output) return TEXT("no output node");
	int32 Index = 0;
	for (UNiagaraNodeFunctionCall* Call : OrderedModules(Output))
	{
		Out += FString::Printf(TEXT("%d: %s (%s)%s\n"), Index++, *Call->GetFunctionName(), *GetPathNameSafe(Call->FunctionScript),
			Call->IsNodeEnabled() ? TEXT("") : TEXT(" [off]"));
	}
#endif
	return Out;
}

FString UDRVFXEditorTools::DescribeNiagaraNodeInputs(UNiagaraSystem* System, const FString& EmitterName, const FString& NodeName)
{
	FString Out;
#if WITH_EDITOR
	const FResolvedNode Node = ResolveNode(System, EmitterName, NodeName);
	if (!Node.Call) return TEXT("node not found");
	UNiagaraNodeFunctionCall* Call = Node.Call;
	Out += FString::Printf(TEXT("NODE %s script=%s usage=%s\n"), *Call->GetFunctionName(), *GetPathNameSafe(Call->FunctionScript),
		UsageName(FNiagaraStackGraphUtilities::GetOutputNodeUsage(*Call)));

	// 정적 스위치
	for (UEdGraphPin* Pin : Call->Pins)
	{
		if (!Pin || Pin->Direction != EGPD_Input || IsParamMapPin(Pin) || Pin->bOrphanedPin) continue;
		const FNiagaraTypeDefinition Type = UEdGraphSchema_Niagara::PinToTypeDefinition(Pin);
		FString Line = FString::Printf(TEXT("  SWITCH %s : %s = '%s'"), *Pin->PinName.ToString(), *Type.GetName(), *Pin->DefaultValue);
		if (const UEnum* Enum = Type.GetEnum())
		{
			Line += TEXT(" options:");
			for (int32 Index = 0; Index < Enum->NumEnums() - 1; ++Index)
			{
				Line += FString::Printf(TEXT(" %lld=%s/%s"), Enum->GetValueByIndex(Index), *Enum->GetNameStringByIndex(Index), *Enum->GetDisplayNameTextByIndex(Index).ToString());
			}
		}
		Out += Line + TEXT("\n");
	}

	// 일반 입력
	UNiagaraGraph* Called = Call->GetCalledGraph();
	if (!Called) return Out + TEXT("  (no called graph)\n");
	TArray<FNiagaraVariable> Inputs;
	for (const auto& Pair : Called->GetAllMetaData())
	{
		if (Pair.Key.GetName().ToString().StartsWith(TEXT("Module.")))
		{
			Inputs.Add(Pair.Key);
		}
	}
	Inputs.Sort([](const FNiagaraVariable& A, const FNiagaraVariable& B) { return A.GetName().LexicalLess(B.GetName()); });

	for (const FNiagaraVariable& Input : Inputs)
	{
		const FString InputName = Input.GetName().ToString().Mid(7);
		FString Mode;
		if (UEdGraphPin* OverridePin = FindOverridePin(Call, InputName))
		{
			if (OverridePin->LinkedTo.Num() > 0 && OverridePin->LinkedTo[0])
			{
				UEdGraphPin* Linked = OverridePin->LinkedTo[0];
				UEdGraphNode* ValueNode = Linked->GetOwningNode();
				if (UNiagaraNodeFunctionCall* Dynamic = Cast<UNiagaraNodeFunctionCall>(ValueNode))
				{
					Mode = FString::Printf(TEXT("dynamic %s (%s)"), *Dynamic->GetFunctionName(), *GetNameSafe(Dynamic->FunctionScript));
				}
				else if (UNiagaraNodeInput* InputNode = Cast<UNiagaraNodeInput>(ValueNode))
				{
					// GetDataInterface 는 export 되지 않아 하위 객체에서 찾는다
					TArray<UObject*> Inner;
					GetObjectsWithOuter(InputNode, Inner, false);
					const UObject* const* DataInterface = Inner.FindByPredicate([](const UObject* Object) { return Object && Object->IsA<UNiagaraDataInterface>(); });
					Mode = FString::Printf(TEXT("data %s"), DataInterface ? *(*DataInterface)->GetPathName() : TEXT("?"));
				}
				else
				{
					Mode = FString::Printf(TEXT("linked %s"), *Linked->PinName.ToString());
				}
			}
			else
			{
				Mode = FString::Printf(TEXT("pin '%s'"), *OverridePin->DefaultValue);
			}
		}
		else
		{
			const FString RIName = RapidIterationName(System, EmitterName, Call, InputName);
			for (UNiagaraScript* Script : GatherScripts(System))
			{
				const FNiagaraParameterStore& Store = Script->RapidIterationParameters;
				for (const FNiagaraVariableWithOffset& Var : Store.ReadParameterVariables())
				{
					if (Var.GetName().ToString() == RIName)
					{
						Mode = TEXT("value ") + FormatTypedValue(Var.GetType(), Store.GetParameterData(Var.Offset));
						break;
					}
				}
				if (!Mode.IsEmpty()) break;
			}
			if (Mode.IsEmpty())
			{
				const UNiagaraScriptVariable* ScriptVariable = Called->GetScriptVariable(Input.GetName());
				Mode = FString::Printf(TEXT("module default (mode %d)"), ScriptVariable ? (int32)ScriptVariable->DefaultMode : -1);
			}
		}
		Out += FString::Printf(TEXT("  INPUT %s : %s | %s\n"), *InputName, *Input.GetType().GetName(), *Mode);
	}
#endif
	return Out;
}

bool UDRVFXEditorTools::SetNiagaraInputValue(UNiagaraSystem* System, const FString& EmitterName, const FString& NodeName, const FString& InputName, const FString& ValueText)
{
#if WITH_EDITOR
	const FResolvedNode Node = ResolveNode(System, EmitterName, NodeName);
	if (!Node.Call) return false;
	UNiagaraNodeFunctionCall* Call = Node.Call;
	const UEdGraphSchema_Niagara* Schema = GetDefault<UEdGraphSchema_Niagara>();
	System->Modify();
	Node.Graph->Modify();

	// 정적 스위치 — 노드 자신의 핀 값
	if (UEdGraphPin* SwitchPin = FindSwitchPin(Call, InputName))
	{
		FNiagaraVariable Value(UEdGraphSchema_Niagara::PinToTypeDefinition(SwitchPin), NAME_None);
		FString PinDefault;
		if (!FillVariable(ValueText, Value) || !Schema->TryGetPinDefaultValueFromNiagaraVariable(Value, PinDefault))
		{
			UE_LOG(LogTemp, Warning, TEXT("[DRVFX] 스위치 값 해석 실패: %s.%s = %s"), *NodeName, *InputName, *ValueText);
			return false;
		}
		SwitchPin->Modify();
		SwitchPin->DefaultValue = PinDefault;
		Call->MarkNodeRequiresSynchronization(TEXT("DRVFX static switch"), true);
		FinishSystemEdit(System, true);
		return true;
	}

	UNiagaraScriptVariable* ScriptVariable = FindInputScriptVariable(Call, InputName);
	if (!ScriptVariable)
	{
		UE_LOG(LogTemp, Warning, TEXT("[DRVFX] 입력을 못 찾음: %s.%s"), *NodeName, *InputName);
		return false;
	}
	const FNiagaraTypeDefinition Type = ScriptVariable->Variable.GetType();
	FNiagaraVariable Value(Type, NAME_None);
	if (!FillVariable(ValueText, Value))
	{
		UE_LOG(LogTemp, Warning, TEXT("[DRVFX] 값 해석 실패: %s.%s = %s (%s)"), *NodeName, *InputName, *ValueText, *Type.GetName());
		return false;
	}

	UEdGraphPin* OverridePin = FindOverridePin(Call, InputName);
	if (OverridePin)
	{
		RemoveOverrideValueNodes(*OverridePin);
	}

	// 모듈 기본값이 "값"이면 상수(Rapid Iteration)로, 아니면(기본값이 연결 · 동적 입력) 덮어쓰기 핀 값으로 — 엔진 스택과 같은 규칙
	// (FNiagaraStackGraphUtilities::IsRapidIterationType: bool · 열거형 · 객체는 상수가 될 수 없다 — 컴파일이 지운다)
	const bool bRapidIteration = ScriptVariable->DefaultMode == ENiagaraDefaultMode::Value && !Type.IsStatic() && !Type.IsDataInterface()
		&& !Type.IsUObject() && !Type.IsEnum() && Type != FNiagaraTypeDefinition::GetBoolDef();
	if (bRapidIteration)
	{
		if (OverridePin)
		{
			UEdGraphNode* OverrideNode = OverridePin->GetOwningNode();
			OverrideNode->Modify();
			OverrideNode->RemovePin(OverridePin);
			FinishSystemEdit(System, true);   // 상수가 생기도록 한 번 컴파일
		}
		const FString RIName = RapidIterationName(System, EmitterName, Call, InputName);
		const FNiagaraVariable RIVariable(Type, FName(*RIName));
		const TArray<UNiagaraScript*> Scripts = ScriptsForRapidIteration(System, EmitterName, Call, RIName);
		for (UNiagaraScript* Script : Scripts)
		{
			Script->Modify();
			Script->RapidIterationParameters.SetParameterData(Value.GetData(), RIVariable, true);
			Script->RapidIterationParameters.ParameterGuidMapping.Add(RIVariable, ScriptVariable->Metadata.GetVariableGuid());
		}
		UE_LOG(LogTemp, Display, TEXT("[DRVFX] %s = %s (%d scripts)"), *RIName, *ValueText, Scripts.Num());
	}
	else
	{
		UNiagaraScriptVariable* Unused = nullptr;
		UEdGraphPin* Pin = PrepareEmptyOverridePin(Call, InputName, Unused);
		FString PinDefault;
		if (!Pin || !Schema->TryGetPinDefaultValueFromNiagaraVariable(Value, PinDefault)) return false;
		Pin->Modify();
		Pin->DefaultValue = PinDefault;
		if (UNiagaraNode* OwningNode = Cast<UNiagaraNode>(Pin->GetOwningNode()))
		{
			OwningNode->MarkNodeRequiresSynchronization(TEXT("DRVFX override pin value"), true);
		}
	}
	FinishSystemEdit(System, true);
	return true;
#else
	return false;
#endif
}

bool UDRVFXEditorTools::LinkNiagaraInput(UNiagaraSystem* System, const FString& EmitterName, const FString& NodeName, const FString& InputName, const FString& ParameterName)
{
#if WITH_EDITOR
	const FResolvedNode Node = ResolveNode(System, EmitterName, NodeName);
	if (!Node.Call || ParameterName.IsEmpty()) return false;
	System->Modify();
	Node.Graph->Modify();

	UNiagaraScriptVariable* ScriptVariable = nullptr;
	UEdGraphPin* Pin = PrepareEmptyOverridePin(Node.Call, InputName, ScriptVariable);
	if (!Pin) return false;

	// Vector ↔ Position 느슨한 타입 대응용으로 아는 파라미터(User) 목록을 넘긴다
	TSet<FNiagaraVariable> Known;
	TArray<FNiagaraVariable> UserParameters;
	System->GetExposedParameters().GetUserParameters(UserParameters);
	for (FNiagaraVariable& Variable : UserParameters)
	{
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Variable);
		Known.Add(Variable);
	}
	FNiagaraStackGraphUtilities::SetLinkedValueHandleForFunctionInput(*Pin, FNiagaraParameterHandle(FName(*ParameterName)), Known,
		ENiagaraDefaultMode::FailIfPreviouslyNotSet);
	FinishSystemEdit(System, true);
	return true;
#else
	return false;
#endif
}

FString UDRVFXEditorTools::SetNiagaraInputDynamic(UNiagaraSystem* System, const FString& EmitterName, const FString& NodeName, const FString& InputName, UNiagaraScript* DynamicInputScript, const FString& SuggestedName)
{
#if WITH_EDITOR
	const FResolvedNode Node = ResolveNode(System, EmitterName, NodeName);
	if (!Node.Call || !DynamicInputScript) return FString();
	System->Modify();
	Node.Graph->Modify();

	UNiagaraScriptVariable* ScriptVariable = nullptr;
	UEdGraphPin* Pin = PrepareEmptyOverridePin(Node.Call, InputName, ScriptVariable);
	if (!Pin) return FString();

	UNiagaraNodeFunctionCall* DynamicNode = nullptr;
	FNiagaraStackGraphUtilities::SetDynamicInputForFunctionInput(*Pin, DynamicInputScript, DynamicNode, FGuid(), SuggestedName);
	FinishSystemEdit(System, true);
	return DynamicNode ? DynamicNode->GetFunctionName() : FString();
#else
	return FString();
#endif
}

UObject* UDRVFXEditorTools::SetNiagaraInputDataInterface(UNiagaraSystem* System, const FString& EmitterName, const FString& NodeName, const FString& InputName, UClass* DataInterfaceClass)
{
#if WITH_EDITOR
	const FResolvedNode Node = ResolveNode(System, EmitterName, NodeName);
	if (!Node.Call || !DataInterfaceClass || !DataInterfaceClass->IsChildOf(UNiagaraDataInterface::StaticClass())) return nullptr;
	System->Modify();
	Node.Graph->Modify();

	UNiagaraScriptVariable* ScriptVariable = nullptr;
	UEdGraphPin* Pin = PrepareEmptyOverridePin(Node.Call, InputName, ScriptVariable);
	if (!Pin) return nullptr;

	UNiagaraDataInterface* DataInterface = nullptr;
	FNiagaraStackGraphUtilities::SetDataInterfaceValueForFunctionInput(*Pin, DataInterfaceClass, AliasedInputName(Node.Call, InputName), DataInterface);
	FinishSystemEdit(System, true);
	return DataInterface;
#else
	return nullptr;
#endif
}

bool UDRVFXEditorTools::ResetNiagaraInput(UNiagaraSystem* System, const FString& EmitterName, const FString& NodeName, const FString& InputName)
{
#if WITH_EDITOR
	const FResolvedNode Node = ResolveNode(System, EmitterName, NodeName);
	if (!Node.Call) return false;
	UEdGraphPin* OverridePin = FindOverridePin(Node.Call, InputName);
	if (!OverridePin) return true;
	System->Modify();
	Node.Graph->Modify();
	RemoveOverrideValueNodes(*OverridePin);
	UEdGraphNode* OverrideNode = OverridePin->GetOwningNode();
	OverrideNode->Modify();
	OverrideNode->RemovePin(OverridePin);
	FinishSystemEdit(System, true);
	return true;
#else
	return false;
#endif
}

bool UDRVFXEditorTools::AddNiagaraUserParameter(UNiagaraSystem* System, const FString& Name, const FString& TypeName, const FString& DefaultValueText)
{
#if WITH_EDITOR
	FNiagaraTypeDefinition Type;
	if (!System || Name.IsEmpty() || !ParseTypeName(TypeName, Type)) return false;
	const FString FullName = Name.StartsWith(TEXT("User.")) ? Name : TEXT("User.") + Name;
	const FNiagaraVariable Variable(Type, FName(*FullName));

	System->Modify();
	FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
	if (!Store.FindParameterOffset(Variable))
	{
		Store.AddParameter(Variable, true, true);
	}
	if (!DefaultValueText.IsEmpty())
	{
		FNiagaraVariable Value(Type, Variable.GetName());
		if (FillVariable(DefaultValueText, Value))
		{
			Store.SetParameterData(Value.GetData(), Variable, false);
		}
	}
	// 에디터 쪽 메타데이터(사용자 파라미터 패널)
	FNiagaraEditorUtilities::UserParameters::GetScriptVariableForUserParameter(Variable, *System);
	FinishSystemEdit(System, false);
	return true;
#else
	return false;
#endif
}

UObject* UDRVFXEditorTools::AddNiagaraRenderer(UNiagaraSystem* System, const FString& EmitterName, UClass* RendererClass)
{
#if WITH_EDITOR
	if (!System || !RendererClass || !RendererClass->IsChildOf(UNiagaraRendererProperties::StaticClass())) return nullptr;
	FNiagaraEmitterHandle* Handle = FindEmitterHandle(System, EmitterName);
	UNiagaraEmitter* Emitter = Handle ? Handle->GetInstance().Emitter : nullptr;
	if (!Emitter) return nullptr;
	System->Modify();
	Emitter->Modify();
	UNiagaraRendererProperties* Renderer = NewObject<UNiagaraRendererProperties>(Emitter, RendererClass, NAME_None, RF_Transactional);
	Emitter->AddRenderer(Renderer, Handle->GetInstance().Version);
	FinishSystemEdit(System, true);
	return Renderer;
#else
	return nullptr;
#endif
}

bool UDRVFXEditorTools::RemoveNiagaraRenderer(UNiagaraSystem* System, const FString& EmitterName, int32 RendererIndex)
{
#if WITH_EDITOR
	FNiagaraEmitterHandle* Handle = System ? FindEmitterHandle(System, EmitterName) : nullptr;
	UNiagaraEmitter* Emitter = Handle ? Handle->GetInstance().Emitter : nullptr;
	const FVersionedNiagaraEmitterData* Data = Handle ? Handle->GetEmitterData() : nullptr;
	if (!Emitter || !Data || !Data->GetRenderers().IsValidIndex(RendererIndex)) return false;
	System->Modify();
	Emitter->Modify();
	Emitter->RemoveRenderer(Data->GetRenderers()[RendererIndex], Handle->GetInstance().Version);
	FinishSystemEdit(System, true);
	return true;
#else
	return false;
#endif
}

bool UDRVFXEditorTools::SetNiagaraEmitterLocalSpaceByName(UNiagaraSystem* System, const FString& EmitterName, bool bLocalSpace)
{
#if WITH_EDITOR
	FNiagaraEmitterHandle* Handle = System ? FindEmitterHandle(System, EmitterName) : nullptr;
	FVersionedNiagaraEmitterData* Data = Handle ? Handle->GetEmitterData() : nullptr;
	if (!Data) return false;
	System->Modify();
	if (UNiagaraEmitter* Emitter = Handle->GetInstance().Emitter)
	{
		Emitter->Modify();
	}
	Data->bLocalSpace = bLocalSpace;
	FinishSystemEdit(System, true);
	return true;
#else
	return false;
#endif
}

bool UDRVFXEditorTools::RenameNiagaraEmitter(UNiagaraSystem* System, const FString& OldName, const FString& NewName)
{
#if WITH_EDITOR
	FNiagaraEmitterHandle* Handle = System ? FindEmitterHandle(System, OldName) : nullptr;
	if (!Handle || NewName.IsEmpty()) return false;
	System->Modify();
	Handle->SetName(FName(*NewName), *System);
	FinishSystemEdit(System, true);
	return true;
#else
	return false;
#endif
}

FString UDRVFXEditorTools::DumpNiagaraParticles(UNiagaraComponent* Component, const FString& EmitterName, const TArray<FString>& Attributes, int32 MaxParticles)
{
#if WITH_EDITOR
	if (!Component) return TEXT("no component");
	const FNiagaraSystemInstanceControllerPtr Controller = Component->GetSystemInstanceController();
	const FNiagaraSystemInstance* Instance = Controller.IsValid() ? Controller->GetSystemInstance_Unsafe() : nullptr;
	if (!Instance) return TEXT("no system instance");

	for (const FNiagaraEmitterInstanceRef& Emitter : Instance->GetEmitters())
	{
		if (Emitter->GetEmitterHandle().GetName().ToString() != EmitterName) continue;

		const FNiagaraDataSet& DataSet = Emitter->GetParticleData();
		const FNiagaraDataBuffer* Buffer = DataSet.GetCurrentData();
		const int32 Num = Buffer ? static_cast<int32>(Buffer->GetNumInstances()) : 0;
		FString Out = FString::Printf(TEXT("%s n=%d"), *EmitterName, Num);
		if (Num == 0) return Out;

		// 속성 이름 → float 성분 시작 · 개수 (Position · Velocity 같은 벡터는 성분 여러 개)
		const FNiagaraDataSetCompiledData& Compiled = DataSet.GetCompiledData();
		TArray<TPair<int32, int32>> Columns;
		for (const FString& Attribute : Attributes)
		{
			const int32 Index = Compiled.Variables.IndexOfByPredicate([&Attribute](const FNiagaraVariableBase& Var)
			{
				return Var.GetName().ToString() == Attribute || Var.GetName().ToString() == TEXT("Particles.") + Attribute;
			});
			const bool bFloat = Index != INDEX_NONE && Compiled.VariableLayouts[Index].GetNumFloatComponents() > 0;
			Columns.Add(bFloat
				? TPair<int32, int32>(Compiled.VariableLayouts[Index].GetFloatComponentStart(), Compiled.VariableLayouts[Index].GetNumFloatComponents())
				: TPair<int32, int32>(INDEX_NONE, 0));
		}

		for (int32 Particle = 0; Particle < FMath::Min(Num, MaxParticles); ++Particle)
		{
			Out += FString::Printf(TEXT("\n  [%d]"), Particle);
			for (int32 Column = 0; Column < Columns.Num(); ++Column)
			{
				Out += TEXT(" ") + Attributes[Column] + TEXT("=");
				if (Columns[Column].Key == INDEX_NONE)
				{
					Out += TEXT("?");
					continue;
				}
				for (int32 Channel = 0; Channel < Columns[Column].Value; ++Channel)
				{
					Out += FString::Printf(TEXT("%s%.2f"), Channel ? TEXT(",") : TEXT(""),
						*Buffer->GetInstancePtrFloat(Columns[Column].Key + Channel, Particle));
				}
			}
		}
		return Out;
	}
	return TEXT("no emitter ") + EmitterName;
#else
	return FString();
#endif
}

AActor* UDRVFXEditorTools::SpawnActorInWorld(UObject* WorldContextObject, TSubclassOf<AActor> ActorClass, FVector Location, FRotator Rotation)
{
	UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	if (!World || !ActorClass) return nullptr;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Actor = World->SpawnActor<AActor>(ActorClass, Location, Rotation, Params);
	if (APawn* Pawn = Cast<APawn>(Actor))
	{
		if (!Pawn->GetController())
		{
			Pawn->SpawnDefaultController();
		}
	}
	return Actor;
}

AActor* UDRVFXEditorTools::SpawnMoleSlashWaveForTest(UObject* WorldContextObject, TSubclassOf<AActor> WaveClass, FVector Location, FRotator Rotation, float Speed, float MaxRange)
{
	UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	if (!World || !WaveClass || !WaveClass->IsChildOf(ADRS2MoleSlashWave::StaticClass())) return nullptr;

	const FTransform SpawnTransform(Rotation.Quaternion(), Location);
	ADRS2MoleSlashWave* Wave = World->SpawnActorDeferred<ADRS2MoleSlashWave>(WaveClass.Get(), SpawnTransform, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Wave) return nullptr;
	Wave->InitWave(Speed, MaxRange);
	Wave->FinishSpawning(SpawnTransform);
	return Wave;
}

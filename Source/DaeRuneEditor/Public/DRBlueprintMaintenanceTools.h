// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DRBlueprintMaintenanceTools.generated.h"

class UBlueprint;

/**
 * BP 그래프 정리 도우미 (Python 원격 실행용).
 * C++ 에서 함수 · 이벤트 · 프로퍼티를 지우기 전에 BP 쪽 노드를 먼저 걷어낼 때 쓴다 — 순서가 바뀌면
 * BP 가 "없는 함수를 부른다"는 컴파일 오류 상태로 열린다.
 *
 * Python 에서는 UEdGraph::Nodes 같은 그래프 내부에 손이 닿지 않아 C++ 로 둔다.
 *   tools = unreal.DRBlueprintMaintenanceTools
 *   print(tools.describe_graphs(bp, ''))                 # 노드 · 핀 연결 확인
 *   tools.remove_nodes_by_name(bp, ['K2Node_CallFunction_2'])
 */
UCLASS()
class DAERUNEEDITOR_API UDRBlueprintMaintenanceTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** 모든 그래프의 노드 이름 · 제목 · 핀 연결을 한 줄씩. Filter 가 비어 있지 않으면 이름/제목에 그 글자가 든 노드만 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static FString DescribeGraphs(UBlueprint* Blueprint, const FString& Filter);

	/** 이 BP 의 모든 그래프에서 FunctionName 을 부르는 노드 이름 (그래프/노드) */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static TArray<FString> FindFunctionCallNodes(UBlueprint* Blueprint, FName FunctionName);

	/** 노드 오브젝트 이름(K2Node_CallFunction_2 등)으로 지운다. 지운 개수를 돌려준다 (컴파일 · 저장은 따로) */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static int32 RemoveNodesByName(UBlueprint* Blueprint, const TArray<FString>& NodeNames);

	/**
	 * 노드(오브젝트 이름)의 입력 핀 기본값을 바꾼다 — 연결되지 않은 핀만 (예: Play Animation 의 PlaybackSpeed).
	 * 값은 핀 기본값 문자열 그대로("1.25", "true", 열거자 이름). 바꿨으면 true (컴파일 · 저장은 따로)
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool SetPinDefaultValue(UBlueprint* Blueprint, const FString& NodeName, FName PinName, const FString& Value);

	/** BP 멤버 변수를 지운다 (그 변수를 읽고 쓰는 노드는 먼저 지울 것). 없으면 false */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool RemoveMemberVariable(UBlueprint* Blueprint, FName VariableName);

	/**
	 * "Set <VariableName>" 노드를 ExecFromNode 의 실행 출력 핀(ExecFromPin, 보통 then) 뒤에 끼우고
	 * 값 입력을 ValueFromNode 의 출력 핀(ValueFromPin)에 잇는다. 그 실행 핀에 원래 이어져 있던 것은 새 노드 뒤로 옮긴다.
	 * 만든 노드 이름을 돌려준다(실패면 빈 문자열). 두 노드는 같은 그래프여야 한다 (컴파일 · 저장은 따로)
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static FString AddVariableSetNode(UBlueprint* Blueprint, FName VariableName,
		const FString& ExecFromNode, FName ExecFromPin, const FString& ValueFromNode, FName ValueFromPin);

	/**
	 * FromNode 의 출력 핀(FromPin)을 ToNode 의 입력 핀(ToPin)에 잇는다 (스키마 검사 — 타입이 안 맞으면 false).
	 * 입력 핀에 이미 무언가 이어져 있으면 그 연결은 끊긴다. 두 노드는 같은 그래프여야 한다 (컴파일 · 저장은 따로)
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Editor")
	static bool LinkPins(UBlueprint* Blueprint, const FString& FromNode, FName FromPin, const FString& ToNode, FName ToPin);
};

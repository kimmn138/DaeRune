// Copyright DaeRune

#include "DRSoundEditorTools.h"

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SViewport.h"
#include "Sound/SoundCue.h"
#include "Sound/SoundNodeModulator.h"
#include "Sound/SoundNodeRandom.h"
#include "Sound/SoundNodeWavePlayer.h"
#include "Sound/SoundWave.h"

namespace
{
	// 그래프 노드 자리 — 루트(0, 0) 왼쪽으로 한 단씩
	constexpr int32 NodeColumnWidth = 280;
	constexpr int32 NodeRowHeight = 110;

	void PlaceNode(USoundNode* Node, int32 Column, int32 Row)
	{
		if (Node && Node->GraphNode)
		{
			Node->GraphNode->NodePosX = -NodeColumnWidth * (Column + 1);
			Node->GraphNode->NodePosY = NodeRowHeight * Row;
		}
	}

	void DescribeNode(const USoundNode* Node, int32 Depth, FString& Out)
	{
		Out += FString::ChrN(Depth * 2, TEXT(' '));
		if (!Node)
		{
			Out += TEXT("(empty)\n");
			return;
		}

		Out += Node->GetClass()->GetName();
		if (const USoundNodeWavePlayer* Player = Cast<USoundNodeWavePlayer>(Node))
		{
			const USoundWave* Wave = Player->GetSoundWave();
			Out += FString::Printf(TEXT(" %s%s"), Wave ? *Wave->GetName() : TEXT("(no wave)"), Player->bLooping ? TEXT(" [loop]") : TEXT(""));
		}
		else if (const USoundNodeModulator* Modulator = Cast<USoundNodeModulator>(Node))
		{
			Out += FString::Printf(TEXT(" pitch %.2f-%.2f volume %.2f-%.2f"),
				Modulator->PitchMin, Modulator->PitchMax, Modulator->VolumeMin, Modulator->VolumeMax);
		}
		Out += TEXT("\n");

		for (const USoundNode* Child : Node->ChildNodes)
		{
			DescribeNode(Child, Depth + 1, Out);
		}
	}
}

bool UDRSoundEditorTools::SetSoundCueWaves(USoundCue* Cue, const TArray<USoundWave*>& Waves, bool bLooping,
	float PitchVariance, float VolumeVariance)
{
	TArray<USoundWave*> ValidWaves;
	for (USoundWave* Wave : Waves)
	{
		if (Wave)
		{
			ValidWaves.Add(Wave);
		}
	}
	if (!Cue || ValidWaves.Num() == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("[DRSoundEditorTools] 큐가 없거나 웨이브가 비었다"));
		return false;
	}

	Cue->Modify();
	if (!Cue->GetGraph())
	{
		Cue->CreateGraph();
	}
	Cue->ResetGraph();

	const bool bModulate = PitchVariance > 0.f || VolumeVariance > 0.f;
	const bool bRandom = ValidWaves.Num() > 1;
	const int32 PlayerColumn = (bModulate ? 1 : 0) + (bRandom ? 1 : 0);

	// 맨 안쪽(웨이브) → 바깥쪽 순으로 만들고 이어 붙인다. 노드 입력 핀은 InsertChildNode 가 ChildNodes 와 함께 늘린다
	TArray<USoundNode*> Players;
	for (int32 Index = 0; Index < ValidWaves.Num(); ++Index)
	{
		USoundNodeWavePlayer* Player = Cue->ConstructSoundNode<USoundNodeWavePlayer>(USoundNodeWavePlayer::StaticClass(), false);
		Player->SetSoundWave(ValidWaves[Index]);
		Player->bLooping = bLooping;
		PlaceNode(Player, PlayerColumn, Index - (ValidWaves.Num() - 1) / 2);
		Players.Add(Player);
	}

	USoundNode* Head = Players[0];
	if (bRandom)
	{
		USoundNodeRandom* Random = Cue->ConstructSoundNode<USoundNodeRandom>(USoundNodeRandom::StaticClass(), false);
		Random->bRandomizeWithoutReplacement = true;
		for (int32 Index = 0; Index < Players.Num(); ++Index)
		{
			Random->InsertChildNode(Index);   // 무게(1)도 같이 늘어난다
			Random->ChildNodes[Index] = Players[Index];
		}
		PlaceNode(Random, bModulate ? 1 : 0, 0);
		Head = Random;
	}

	if (bModulate)
	{
		USoundNodeModulator* Modulator = Cue->ConstructSoundNode<USoundNodeModulator>(USoundNodeModulator::StaticClass(), false);
		Modulator->PitchMin = FMath::Max(0.1f, 1.f - PitchVariance);
		Modulator->PitchMax = 1.f + PitchVariance;
		Modulator->VolumeMin = FMath::Clamp(1.f - VolumeVariance, 0.f, 1.f);
		Modulator->VolumeMax = 1.f;
		Modulator->InsertChildNode(0);
		Modulator->ChildNodes[0] = Head;
		PlaceNode(Modulator, 0, 0);
		Head = Modulator;
	}

	Cue->FirstNode = Head;
	Cue->LinkGraphNodesFromSoundNodes();   // 그래프 핀 연결 + 길이 · 최대 거리 같은 집계값 갱신
	Cue->PostEditChange();
	Cue->MarkPackageDirty();
	return true;
}

FString UDRSoundEditorTools::DescribeSoundCue(USoundCue* Cue)
{
	if (!Cue) return TEXT("(no cue)");

	FString Out = FString::Printf(TEXT("%s  volume %.2f pitch %.2f duration %.2f\n"),
		*Cue->GetName(), Cue->VolumeMultiplier, Cue->PitchMultiplier, Cue->GetDuration());
	DescribeNode(Cue->FirstNode, 1, Out);
	return Out;
}

bool UDRSoundEditorTools::SendMouseMoveInPIE(FVector2D NormalizedPos)
{
	if (!FSlateApplication::IsInitialized() || !GEngine) return false;

	UGameViewportClient* ViewportClient = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.WorldType == EWorldType::PIE && Context.GameViewport)
		{
			ViewportClient = Context.GameViewport;
			break;
		}
	}
	const TSharedPtr<SViewport> ViewportWidget = ViewportClient ? ViewportClient->GetGameViewportWidget() : nullptr;
	if (!ViewportWidget.IsValid()) return false;

	const FGeometry& Geometry = ViewportWidget->GetTickSpaceGeometry();
	const FVector2D ScreenPos = Geometry.LocalToAbsolute(NormalizedPos * FVector2D(Geometry.GetLocalSize()));

	// 직전 위치 — 변위가 0 이 아니어야 위젯들이 "움직였다"고 본다
	static FVector2D LastPos = FVector2D::ZeroVector;
	FSlateApplication& App = FSlateApplication::Get();
	const FPointerEvent MoveEvent(
		App.GetUserIndexForMouse(), FSlateApplication::CursorPointerIndex,
		ScreenPos, LastPos, App.GetPressedMouseButtons(), EKeys::Invalid, 0.f,
		App.GetPlatformApplication()->GetModifierKeys());
	LastPos = ScreenPos;

	App.ProcessMouseMoveEvent(MoveEvent, /*bIsSynthetic*/ false);
	return true;
}

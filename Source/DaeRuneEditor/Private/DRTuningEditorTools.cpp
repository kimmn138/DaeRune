// Copyright DaeRune

#include "DRTuningEditorTools.h"
#include "Tuning/DRTuningSubsystem.h"
#include "Tuning/DRTuningSheet.h"
#include "Tuning/DRTuningProperty.h"
#include "DaeRune/DRLogChannels.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/ARFilter.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "ScopedTransaction.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/DateTime.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UObject/UObjectHash.h"

#define LOCTEXT_NAMESPACE "DRTuningEditorTools"

namespace
{
	FString ShortTargetName(const FString& Target)
	{
		if (!Target.StartsWith(TEXT("/"))) return Target;
		FString Name = FPackageName::ObjectPathToObjectName(Target);
		if (Name.IsEmpty())
		{
			Name = FPackageName::GetShortName(Target);
		}
		Name.RemoveFromEnd(TEXT("_C"));
		return Name;
	}

	bool FindAssetPathByShortName(const FString& Name, FString& OutPath, FString& OutError)
	{
		FARFilter Filter;
		Filter.PackagePaths.Add(TEXT("/Game"));
		Filter.bRecursivePaths = true;

		TArray<FAssetData> Found;
		IAssetRegistry::GetChecked().EnumerateAssets(Filter, [&Found, &Name](const FAssetData& Asset)
		{
			if (Asset.AssetName.ToString().Equals(Name, ESearchCase::IgnoreCase))
			{
				Found.Add(Asset);
			}
			return true;
		});

		if (Found.Num() != 1)
		{
			OutError = Found.Num() == 0
				? FString::Printf(TEXT("'%s' 이라는 에셋이 없습니다"), *Name)
				: FString::Printf(TEXT("'%s' 이름의 에셋이 %d 개라 고를 수 없습니다 — [경로] 칸에 전체 경로를 적으세요"), *Name, Found.Num());
			return false;
		}
		OutPath = Found[0].GetObjectPathString();
		return true;
	}

	struct FBakeOptions
	{
		bool bSave = false;
		bool bClear = false;
		bool bForce = false;
		bool bPreview = false;
	};

	/** 읽어 들인 시트 1개 (튜닝.csv 또는 팀원이 보낸 바뀐값_*.csv) */
	struct FBakeSource
	{
		FString Path;
		FString Name;						// 파일 이름 (보고용)
		TArray<FDRTuningRow> Rows;
		TMap<int32, FString> BakedRows;		// 줄 인덱스 → 반영된 값 (clear 용)
	};

	struct FBakeEntry
	{
		int32 Source = 0;
		int32 Row = 0;
	};

	/** 에셋 속성 1칸과 그 값을 적은 줄들 (여러 파일이 같은 항목을 적을 수 있다) */
	struct FBakeItem
	{
		UObject* Root = nullptr;
		FString Property;
		TArray<FBakeEntry> Entries;
	};

	/** 상대 경로는 프로젝트 폴더 기준 (Tuning/받은파일) */
	FString ResolveInputPath(const FString& InPath)
	{
		FString Path = InPath.TrimStartAndEnd().TrimQuotes();
		if (FPaths::IsRelative(Path))
		{
			Path = FPaths::ProjectDir() / Path;
		}
		return FPaths::ConvertRelativePathToFull(Path);
	}

	/** 파일 · 폴더(안의 .csv 전부) → 읽을 파일. 비우면 <프로젝트>/Tuning/튜닝.csv */
	void ExpandInputPaths(const TArray<FString>& InPaths, TArray<FString>& OutFiles, TArray<FString>& OutErrors)
	{
		TArray<FString> Inputs = InPaths;
		if (Inputs.Num() == 0)
		{
			Inputs.Add(UDRTuningSubsystem::GetSheetPath());
		}

		for (const FString& Input : Inputs)
		{
			const FString Path = ResolveInputPath(Input);
			if (IFileManager::Get().DirectoryExists(*Path))
			{
				TArray<FString> Names;
				IFileManager::Get().FindFiles(Names, *(Path / TEXT("*.csv")), /*Files*/ true, /*Directories*/ false);
				Names.Sort();
				if (Names.Num() == 0)
				{
					OutErrors.Add(FString::Printf(TEXT("✘ 폴더에 .csv 가 없습니다: %s"), *Path));
				}
				for (const FString& Name : Names)
				{
					OutFiles.AddUnique(Path / Name);
				}
			}
			else if (IFileManager::Get().FileExists(*Path))
			{
				OutFiles.AddUnique(Path);
			}
			else
			{
				OutErrors.Add(FString::Printf(TEXT("✘ 파일이 없습니다: %s"), *Path));
			}
		}
	}

	FString BakeSheets(const TArray<FString>& InPaths, const FBakeOptions& Options)
	{
		// PIE 중에는 튜닝 값이 CDO 에 덮여 있을 수 있어, 그 상태로 저장하면 "원래 값" 이 무엇인지 알 수 없게 된다
		if (GEditor && GEditor->PlayWorld)
		{
			return TEXT("PIE 중에는 반영하지 않습니다 — PIE 를 끝내고 다시 실행하세요");
		}

		TArray<FString> Lines;
		TArray<FString> Files;
		ExpandInputPaths(InPaths, Files, Lines);

		TArray<FBakeSource> Sources;
		for (const FString& File : Files)
		{
			FBakeSource Source;
			Source.Path = File;
			Source.Name = FPaths::GetCleanFilename(File);

			FString Text, Error;
			if (!DRTuningSheet::LoadFileText(File, Text))
			{
				Lines.Add(FString::Printf(TEXT("✘ 파일을 열지 못했습니다: %s"), *File));
				continue;
			}
			if (!DRTuningSheet::ParseSheet(Text, Source.Rows, Error))
			{
				Lines.Add(FString::Printf(TEXT("✘ 시트를 읽지 못했습니다: %s (%s)"), *Error, *File));
				continue;
			}
			Sources.Add(MoveTemp(Source));
		}

		const bool bMultipleSources = Sources.Num() > 1;
		auto ItemLabel = [&Sources](const FBakeEntry& Entry)
		{
			const FDRTuningRow& Row = Sources[Entry.Source].Rows[Entry.Row];
			return FString::Printf(TEXT("%s · %s"), *(Row.Target.IsEmpty() ? ShortTargetName(Row.Path) : Row.Target), *Row.Property);
		};
		auto Where = [&Sources, &ItemLabel, bMultipleSources](const FBakeEntry& Entry)
		{
			const FBakeSource& Source = Sources[Entry.Source];
			const int32 LineNumber = Source.Rows[Entry.Row].LineNumber;
			return bMultipleSources
				? FString::Printf(TEXT("%s %d번째 줄  %s"), *Source.Name, LineNumber, *ItemLabel(Entry))
				: FString::Printf(TEXT("%d번째 줄  %s"), LineNumber, *ItemLabel(Entry));
		};

		int32 BakedCount = 0;
		int32 SameCount = 0;
		int32 StaleCount = 0;
		int32 ConflictCount = 0;
		int32 FailedCount = 0;

		// ── 1) 줄마다 대상을 찾아 항목별로 모은다 ──
		TArray<FBakeItem> Items;
		TMap<FString, int32> ItemIndexByKey;
		for (int32 SourceIndex = 0; SourceIndex < Sources.Num(); ++SourceIndex)
		{
			const TArray<FDRTuningRow>& Rows = Sources[SourceIndex].Rows;
			for (int32 RowIndex = 0; RowIndex < Rows.Num(); ++RowIndex)
			{
				const FDRTuningRow& Row = Rows[RowIndex];
				if (Row.Override.IsEmpty()) continue;

				const FBakeEntry Entry{ SourceIndex, RowIndex };
				FString Target = Row.Path.IsEmpty() ? Row.Target : Row.Path;
				FString LoadPath, Error;
				UObject* Root = nullptr;
				if (Target.StartsWith(TEXT("/")) || FindAssetPathByShortName(Target, Target, Error))
				{
					Root = DRTuning::LoadTargetObject(Target, LoadPath, Error);
				}
				if (!Root)
				{
					++FailedCount;
					Lines.Add(FString::Printf(TEXT("✘ %s  →  %s"), *Where(Entry), *Error));
					continue;
				}

				const FString Property = Row.Property.TrimStartAndEnd();
				const FString Key = (LoadPath + TEXT("|") + Property).ToLower();
				int32 ItemIndex = INDEX_NONE;
				if (const int32* Found = ItemIndexByKey.Find(Key))
				{
					ItemIndex = *Found;
				}
				else
				{
					ItemIndex = Items.AddDefaulted();
					ItemIndexByKey.Add(Key, ItemIndex);
					Items[ItemIndex].Root = Root;
					Items[ItemIndex].Property = Property;
				}

				// 같은 파일 안에서는 아래 줄이 이긴다 (게임에서 적용할 때와 같은 규칙)
				TArray<FBakeEntry>& Entries = Items[ItemIndex].Entries;
				Entries.RemoveAll([SourceIndex](const FBakeEntry& Existing) { return Existing.Source == SourceIndex; });
				Entries.Add(Entry);
			}
		}

		// ── 2) 항목마다 반영 ──
		TSet<UPackage*> ChangedPackages;
		{
			const FScopedTransaction Transaction(LOCTEXT("BakeTuning", "튜닝 값을 에셋에 반영"), /*bShouldActuallyTransact*/ !Options.bPreview);

			for (const FBakeItem& Item : Items)
			{
				FString Error;
				DRTuning::FResolvedValue Value;
				if (!DRTuning::ResolvePath(Item.Root, Item.Property, Value, Error))
				{
					for (const FBakeEntry& Entry : Item.Entries)
					{
						++FailedCount;
						Lines.Add(FString::Printf(TEXT("✘ %s  →  %s"), *Where(Entry), *Error));
					}
					continue;
				}

				const DRTuning::FTypedValue OldValue = DRTuning::ReadValue(Value);
				const FString OldText = DRTuning::ValueToText(Value);

				// 글자 → 값 — 한 번 써 보고 원래 값으로 돌려 놓는다
				auto ParseValue = [&Value, &OldValue](const FString& Text, DRTuning::FTypedValue& OutValue, FString& OutText, FString& OutError)
				{
					const bool bParsed = DRTuning::SetValueFromText(Value, Text, OutError);
					if (bParsed)
					{
						OutValue = DRTuning::ReadValue(Value);
						OutText = DRTuning::ValueToText(Value);
					}
					DRTuning::WriteValue(Value, OldValue);
					return bParsed;
				};

				struct FCandidate
				{
					FBakeEntry Entry;
					DRTuning::FTypedValue NewValue;
					FString NewText;
					bool bBaseKnown = false;
					bool bBaseMatches = false;
				};
				TArray<FCandidate> Candidates;
				for (const FBakeEntry& Entry : Item.Entries)
				{
					const FDRTuningRow& Row = Sources[Entry.Source].Rows[Entry.Row];
					FCandidate Candidate;
					Candidate.Entry = Entry;
					if (!ParseValue(Row.Override, Candidate.NewValue, Candidate.NewText, Error))
					{
						++FailedCount;
						Lines.Add(FString::Printf(TEXT("✘ %s = %s  →  %s"), *Where(Entry), *Row.Override, *Error));
						continue;
					}

					// [현재값] = 보낸 쪽 빌드의 기준값. 지금 에셋 값과 다르면 그 사이 누군가 이 값을 바꿨다
					DRTuning::FTypedValue BaseValue;
					FString BaseText, IgnoredError;
					Candidate.bBaseKnown = !Row.Current.IsEmpty() && ParseValue(Row.Current, BaseValue, BaseText, IgnoredError);
					Candidate.bBaseMatches = Candidate.bBaseKnown && BaseValue == OldValue;
					Candidates.Add(MoveTemp(Candidate));
				}
				if (Candidates.Num() == 0) continue;

				// 파일마다 값이 다르면 고르지 않는다 — 개발자가 하나만 남기고 다시
				bool bConflict = false;
				for (const FCandidate& Candidate : Candidates)
				{
					bConflict |= Candidate.NewValue != Candidates[0].NewValue;
				}
				if (bConflict)
				{
					FString Values;
					for (const FCandidate& Candidate : Candidates)
					{
						Values += FString::Printf(TEXT("%s%s %d번째 줄 = %s"), Values.IsEmpty() ? TEXT("") : TEXT(" · "),
							*Sources[Candidate.Entry.Source].Name, Sources[Candidate.Entry.Source].Rows[Candidate.Entry.Row].LineNumber, *Candidate.NewText);
					}
					++ConflictCount;
					Lines.Add(FString::Printf(TEXT("✘ %s  파일마다 값이 달라 건너뜀 (지금 %s · %s) — 한 파일에만 남기고 다시"), *ItemLabel(Candidates[0].Entry), *OldText, *Values));
					continue;
				}

				const FCandidate& Chosen = Candidates.Last();
				const DRTuning::FTypedValue NewValue = Chosen.NewValue;
				const FString& NewText = Chosen.NewText;
				const FString WhereText = Candidates.Num() > 1
					? FString::Printf(TEXT("%s  (파일 %d 개가 같은 값)"), *ItemLabel(Chosen.Entry), Candidates.Num())
					: Where(Chosen.Entry);

				auto MarkBaked = [&Sources, &Candidates, &NewText]()
				{
					for (const FCandidate& Candidate : Candidates)
					{
						Sources[Candidate.Entry.Source].BakedRows.Add(Candidate.Entry.Row, NewText);
					}
				};

				if (NewValue == OldValue)
				{
					++SameCount;
					MarkBaked();
					Lines.Add(FString::Printf(TEXT("= %s  이미 %s"), *WhereText, *NewText));
					continue;
				}

				// 보낸 쪽 기준값이 하나도 지금 에셋 값과 맞지 않는다 — 덮어쓰면 그 사이 바뀐 값을 잃는다
				bool bAnyBaseKnown = false;
				bool bAnyBaseMatches = false;
				for (const FCandidate& Candidate : Candidates)
				{
					bAnyBaseKnown |= Candidate.bBaseKnown;
					bAnyBaseMatches |= Candidate.bBaseMatches;
				}
				const bool bStaleBase = bAnyBaseKnown && !bAnyBaseMatches;
				if (bStaleBase && !Options.bForce)
				{
					++StaleCount;
					Lines.Add(FString::Printf(TEXT("⚠ %s  보낸 쪽 기준값 %s · 지금 에셋 %s — 그 사이 바뀌어 건너뜀 (%s 로 덮어쓰려면 force)"),
						*WhereText, *Sources[Chosen.Entry.Source].Rows[Chosen.Entry.Row].Current, *OldText, *NewText));
					continue;
				}
				const TCHAR* ForcedNote = bStaleBase ? TEXT("  (기준값이 달랐지만 force)") : TEXT("");

				if (Options.bPreview)
				{
					++BakedCount;
					Lines.Add(FString::Printf(TEXT("→ %s  %s → %s%s"), *WhereText, *OldText, *NewText, ForcedNote));
					continue;
				}

				// 실행 취소가 되도록 원래 값인 채로 기록(Modify)한 뒤 쓴다
				UObject* Root = Item.Root;
				Root->Modify();
				if (Value.OwnerObject && Value.OwnerObject != Root)
				{
					Value.OwnerObject->Modify();
				}
				DRTuning::WriteValue(Value, NewValue);
				if (Value.OwnerObject)
				{
					Value.OwnerObject->PostEditChange();
				}
				ChangedPackages.Add(Root->GetOutermost());

				// 하위 BP 는 부모 기본값을 물려받는다(차이만 저장) — 지금 열린 CDO 만 맞추면 따로 저장할 것이 없다
				int32 DerivedCount = 0;
				if (Root->HasAnyFlags(RF_ClassDefaultObject))
				{
					TArray<UClass*> DerivedClasses;
					GetDerivedClasses(Root->GetClass(), DerivedClasses, /*bRecursive*/ true);
					for (UClass* Derived : DerivedClasses)
					{
						if (Derived->HasAnyClassFlags(CLASS_NewerVersionExists)) continue;
						UObject* DerivedDefault = Derived->GetDefaultObject(/*bCreateIfNeeded*/ false);
						DRTuning::FResolvedValue DerivedValue;
						FString IgnoredError;
						if (DerivedDefault && DRTuning::ResolvePath(DerivedDefault, Item.Property, DerivedValue, IgnoredError)
							&& DRTuning::ReadValue(DerivedValue) == OldValue)
						{
							DerivedDefault->Modify();
							DRTuning::WriteValue(DerivedValue, NewValue);
							++DerivedCount;
						}
					}
				}

				++BakedCount;
				MarkBaked();
				Lines.Add(FString::Printf(TEXT("✔ %s  %s → %s%s%s"), *WhereText, *OldText, *NewText,
					DerivedCount > 0 ? *FString::Printf(TEXT("  (물려받는 하위 BP %d)"), DerivedCount) : TEXT(""), ForcedNote));
			}
		}

		if (Options.bSave && ChangedPackages.Num() > 0)
		{
			const bool bSaved = UEditorLoadingAndSavingUtils::SavePackages(ChangedPackages.Array(), /*bOnlyDirty*/ true);
			Lines.Add(bSaved ? FString::Printf(TEXT("에셋 %d 개를 저장했습니다"), ChangedPackages.Num()) : TEXT("⚠ 일부 에셋을 저장하지 못했습니다 — 콘텐츠 브라우저에서 확인하세요"));
		}

		if (Options.bClear && !Options.bPreview)
		{
			const FString Stamp = FDateTime::Now().ToString(TEXT("%Y-%m-%d"));
			for (FBakeSource& Source : Sources)
			{
				if (Source.BakedRows.Num() == 0) continue;
				for (const TPair<int32, FString>& Pair : Source.BakedRows)
				{
					FDRTuningRow& Row = Source.Rows[Pair.Key];
					const FString Record = FString::Printf(TEXT("[%s 반영 %s]"), *Stamp, *Pair.Value);
					Row.Note = Row.Note.IsEmpty() ? Record : Row.Note + TEXT(" ") + Record;
					Row.Current = Pair.Value;
					Row.Override.Reset();
				}
				if (!DRTuningSheet::SaveText(Source.Path, DRTuningSheet::BuildSheetText(Source.Rows)))
				{
					Lines.Add(FString::Printf(TEXT("⚠ %s 를 다시 쓰지 못했습니다 — 엑셀에서 열려 있으면 닫고 다시 하세요"), *Source.Name));
				}
			}
		}

		FString FileList;
		for (const FBakeSource& Source : Sources)
		{
			FileList += (FileList.IsEmpty() ? TEXT("") : TEXT(", ")) + Source.Path;
		}
		FString Report = FString::Printf(TEXT("[%s] 튜닝 반영%s — %s\n반영 %d · 이미 같음 %d · 건너뜀(그 사이 바뀜) %d · 충돌 %d · 실패 %d · 바뀐 에셋 %d 개"),
			*FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S")), Options.bPreview ? TEXT(" 미리보기 (에셋은 그대로)") : TEXT(""),
			FileList.IsEmpty() ? TEXT("읽은 파일 없음") : *FileList,
			BakedCount, SameCount, StaleCount, ConflictCount, FailedCount, ChangedPackages.Num());
		if (!Options.bSave && ChangedPackages.Num() > 0)
		{
			Report += TEXT("\n아직 저장하지 않았습니다 — 확인 후 저장하세요 (모두 저장, 되돌리기는 Ctrl+Z)");
		}
		if (BakedCount + SameCount + StaleCount + ConflictCount + FailedCount == 0 && Sources.Num() > 0)
		{
			Report += TEXT("\n[변경값] 이 채워진 줄이 없습니다");
		}
		for (const FString& Line : Lines)
		{
			Report += TEXT("\n") + Line;
		}

		// 줄이 많으면 출력 로그에서 보기 어렵다 — 파일로도 남긴다
		const FString ReportPath = FPaths::GetPath(UDRTuningSubsystem::GetSheetPath()) / TEXT("_반영결과.txt");
		DRTuningSheet::SaveText(ReportPath, Report.Replace(TEXT("\n"), TEXT("\r\n")));
		return Report;
	}

	FAutoConsoleCommand GTuningBakeCommand(
		TEXT("DRTuningBake"),
		TEXT("시트의 [변경값] 을 에셋에 반영한다. 인자: [파일 · 폴더 …] [preview] [save] [clear] [force] — 폴더는 안의 .csv 전부, 상대 경로는 프로젝트 기준. ")
		TEXT("preview=에셋은 그대로 결과만, save=바로 저장, clear=반영한 변경값 비우기, force=보낸 쪽 기준값이 지금 에셋과 달라도 덮어쓰기"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			// 콘솔은 따옴표를 보지 않고 공백으로 나눈다 — 다시 이어 붙여 따옴표 안의 공백(경로)을 살린다
			const FString Joined = FString::Join(Args, TEXT(" "));
			const TCHAR* Stream = *Joined;

			FBakeOptions Options;
			TArray<FString> Paths;
			FString Token;
			while (FParse::Token(Stream, Token, /*UseEscape*/ false))
			{
				if (Token.Equals(TEXT("save"), ESearchCase::IgnoreCase))			Options.bSave = true;
				else if (Token.Equals(TEXT("clear"), ESearchCase::IgnoreCase))		Options.bClear = true;
				else if (Token.Equals(TEXT("force"), ESearchCase::IgnoreCase))		Options.bForce = true;
				else if (Token.Equals(TEXT("preview"), ESearchCase::IgnoreCase))	Options.bPreview = true;
				else																Paths.Add(Token);
			}

			const FString Report = BakeSheets(Paths, Options);
			TArray<FString> Lines;
			Report.ParseIntoArrayLines(Lines);
			for (const FString& Line : Lines)
			{
				UE_LOG(LogDR, Display, TEXT("[TuningBake] %s"), *Line);
			}
		}));
}

FString UDRTuningEditorTools::ExportTuningCatalog()
{
	FString Path, Error;
	int32 RowCount = 0;
	if (UDRTuningSubsystem::WriteCatalogTemplate(Path, Error, RowCount))
	{
		return FString::Printf(TEXT("목록 %d 줄: %s"), RowCount, *Path);
	}
	return FString::Printf(TEXT("목록을 만들지 못했습니다: %s"), *Error);
}

FString UDRTuningEditorTools::BakeTuningSheet(const FString& SheetPaths, bool bSavePackages, bool bClearBakedValues, bool bForce, bool bPreview)
{
	TArray<FString> Paths;
	SheetPaths.ParseIntoArray(Paths, TEXT(";"), /*CullEmpty*/ true);

	FBakeOptions Options;
	Options.bSave = bSavePackages;
	Options.bClear = bClearBakedValues;
	Options.bForce = bForce;
	Options.bPreview = bPreview;
	return BakeSheets(Paths, Options);
}

#undef LOCTEXT_NAMESPACE

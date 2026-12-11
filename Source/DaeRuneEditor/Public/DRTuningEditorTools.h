// Copyright DaeRune

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DRTuningEditorTools.generated.h"

/**
 * 튜닝 파일(Tuning/튜닝.csv — UDRTuningSubsystem) 에디터 도구 (콘솔 · Python 원격 실행용).
 *
 *   콘솔  DRTuningBake                              <프로젝트>/Tuning/튜닝.csv 의 변경값을 에셋에 반영 (저장은 직접)
 *         DRTuningBake Tuning/받은파일 preview       팀원이 보낸 바뀐값_*.csv 를 폴더째 — 에셋은 그대로 결과만
 *         DRTuningBake Tuning/받은파일               반영 (실행 취소 가능, 저장은 직접)
 *         DRTuningBake "D:/받은/바뀐값_A.csv" save clear force
 *   Python  unreal.DRTuningEditorTools.bake_tuning_sheet('Tuning/받은파일', False, False, False, True)   (경로 여럿은 ; 로)
 *
 * 기획자 · 팀원이 패키지 빌드에서 정한 값을 개발자가 에셋에 옮겨 적는 대신 이 도구로 한 번에 반영한다.
 *  - 여러 파일이 같은 항목에 다른 값을 적었으면 그 항목은 건너뛰고 파일별 값을 알린다 (같은 파일 안에서는 아래 줄이 이긴다).
 *  - 줄의 [현재값](보낸 쪽 빌드의 기준값)이 지금 에셋 값과 다르면 그 사이 바뀐 값이라 건너뛴다 — force 면 덮어쓴다.
 *  - 결과는 출력 로그와 <프로젝트>/Tuning/_반영결과.txt.
 * 실행 취소(Ctrl+Z)가 된다. 목록 파일(쿡용 TuningCatalog.csv)은 쿡할 때 자동으로 만들어진다 — ExportTuningCatalog 는 미리 볼 때만.
 */
UCLASS()
class DAERUNEEDITOR_API UDRTuningEditorTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** 쿡용 목록 파일(Content/Tuning/TuningCatalog.csv)을 지금 만든다. 결과 문구를 돌려준다 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Tuning")
	static FString ExportTuningCatalog();

	/**
	 * 시트의 [변경값] 을 실제 에셋(BP 기본값 · 데이터 에셋 · 표)에 쓴다. PIE 중에는 하지 않는다.
	 * @param SheetPaths          파일 · 폴더(안의 .csv 전부), 여럿은 ; 로. 상대 경로는 프로젝트 기준. 비우면 <프로젝트>/Tuning/튜닝.csv
	 * @param bSavePackages       true 면 바뀐 에셋을 바로 저장
	 * @param bClearBakedValues   true 면 반영한 줄의 [변경값] 을 비우고 [메모] 에 반영 기록을 남긴다
	 * @param bForce              true 면 보낸 쪽 기준값([현재값])이 지금 에셋 값과 달라도 덮어쓴다
	 * @param bPreview            true 면 에셋을 바꾸지 않고 결과만 보여 준다
	 * @return 줄마다 결과
	 */
	UFUNCTION(BlueprintCallable, Category = "DaeRune|Tuning")
	static FString BakeTuningSheet(const FString& SheetPaths, bool bSavePackages, bool bClearBakedValues, bool bForce = false, bool bPreview = false);
};

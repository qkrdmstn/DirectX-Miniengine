상태: 진행 중 — CA-4c 완료(d14a5b18), CA-4d1 완료(ad41181c), 다음 CA-4d2(2026-12-01 14:0x)

# CA(어떤 방향 절단 게시) 인계 — 2026-12-01 14:20

## 현재 위치

- 저장소 `C:\Users\Pes\Desktop\DirectX-Miniengine`, 브랜치 `cut-any-direction`, HEAD `d14a5b18`(CA-4c3d). push 안 함.
- 루트의 미추적 `발표자료/`는 커밋하지 않는다.
- 결정 문서: [CutAnyDirection.md](../GPU/CutAnyDirection.md)(전체 D1~D7), [CutAnyDirectionOwnership.md](../GPU/CutAnyDirectionOwnership.md)(CA-4c), [CutAnyDirectionNested.md](../GPU/CutAnyDirectionNested.md)(CA-4d/4e, 다음 작업의 기준).

## 최근 커밋

| 커밋 | 단계 | 요약 |
| --- | --- | --- |
| d14a5b18 | CA-4c3d | owner 경로 Missing 주입 snapshot을 `PrepareOwnership` 앞으로; `Run-CutAnywhere.ps1` CesiumMan 주입2 기대값은 owner·extract 마지막 값이 모두 1일 때 게시(`Get-LastOptionValue`) |
| f63e49b5 | CA-4c4 | CA-4c 통합 결과 기록 |
| 2f793d00 | CA-4c3c | Missing 주입을 소유권 경로에도 적용 |

CA-4c3d 검증(%TEMP%\CA4c3d-Verify-20261201-133717): 회귀 8/8 PASS. CutAnywhere owner on(`CA-a2`) PASS 14·REJECTED 4·FAIL 2·CRASH 0, CesiumMan 03 척추+양팔 게시, CesiumMan 10 주입 재시도 게시. owner off(`CA-b2`)는 CA-4c3c와 같음. FAIL 2(Xbot 09/10 주입)는 기존 `MI4h1 transformed selection mismatch`로 검증 불가 사례이며 이번 변경과 무관. Codex 리뷰 must 0, should 1(옵션 마지막 값) 반영.

## 완료: CA-4d1 (ad41181c)

- `Scene/BoundaryBreakPlan.h/.cpp`의 `BuildBoundaryBreakPlan`(순수 함수, 엔진 미연결) + `Scene/tests/BoundaryBreakTests.cpp`(빌드 명령은 파일 머리). Codex가 구현했고, 리뷰·수정은 Codex 한도 소진(해제 14:28) 때문에 Sonnet이 맡았다. must 0, should 4건 반영.
- 검증: CPU 테스트 Debug/Release 71 checks PASS, Release ModelViewer 링크 성공. 엔진 연결이 없어 회귀 8종은 돌리지 않았다(CA-4d2에서 돌린다).
- CA-4d2 주의: 단일·형제 결과가 엔진 `PrepareBreak`와 같은지는 지금 손계산 기대값으로만 확인했다. CA-4d2에서 엔진과 직접 대조한다. `RemoveEnableOverlap`·`DuplicateEnable`은 구조상 도달하지 않는 방어 검사다.

## 다음 단계

CA-4d2 완료(`PrepareBreak`·`BreaksConflict`·`BreakConstraints` 연결, nested 배치일 때만). 다음은 CA-4e1~4e4 → CA-4f(독립 성분) → CA-5~7. 단계마다 Codex 구현 → 별도 Codex 리뷰 → Release 검증 → 로컬 커밋, 사용자 대기 없이 자동 진행.
- CA-4d2 검증 메모: multi-stale의 loop 번호(2→6)와 CesiumMan-07 owner off의 uncapped 12→14는 비결정 차이로 판단했다(coordinator 결정). 나머지 회귀·CA·multi-fail은 기준과 동일.

## 검증 방법

- 회귀 8종: `Regressions.ps1 -Exe <Release exe>`(검증 폴더에 사본). 
- CutAnywhere: `Tools/CutPerf/Run-CutAnywhere.ps1 -OutDir <dir> -ExtraArgs "-ma-loop-diag 1 -cap-loop-local-cross 1 -ma-comp-extract 1 -ma-comp-owner 1"`(owner on) / ExtraArgs 없이(owner off). `powershell -File`로 빈 문자열 인수를 넘기면 실패하므로 off는 인수를 생략한다.
- variety: `Run-CutVariety.ps1 -Set All` (owner on 기준 PASS 33/REJ 10/CRASH 0).
- 장시간 명령은 백그라운드로 돌린다. 빌드는 한 번에 하나, 산출물은 %TEMP%.

## 열린 문제

- Xbot 주입 사례 09/10은 MI4h1 mismatch로 검증 불가(기존).
- CesiumMan 04 어깨·06 손은 owner on에서도 `P=0 pending` 거절. 연속 절단 07/08의 일부 요청도 같은 사유.
- 결정 문서 CutAnyDirection.md는 150줄을 넘는다(CA-7에서 정리).

상태: 진행 중 — MA-1 `2dfdb581`, MA-2 `dad2e07d`, MA-3 완료(2026-11-30), MA-4a `590f217c`, MA-4b `3d39c736`, MA-5a `7b264af9`, MA-4c `b9cea0fc`, MA-4d HUD 완료(2026-11-30, MA-4 완료), MA-5b 상태 계측(MASTAT) 완료(2026-11-30), MA-5c 연속 요청(-ma-plane-list) 완료(2026-11-30), MA-5c2 두 번째 절단 종료 수정(Request 예외 경계·MI4b SKIP) 완료(2026-11-30), MA-5d 행렬 스크립트(Tools/CutPerf/Run-CutAnywhere.ps1, 21칸) 완료(2026-11-30), MA-5e·MA-6 구현 전. 알려진 한계: `-cut-perf-log` 진단 버퍼 할당 실패는 예외 경계 밖

# 임의 위치 다중 본 절단 (MA)

## 목표

절단면을 캐릭터의 어느 위치에 두어도 다음을 만족하게 한다.

- 절단면이 지나는 본들이 함께 끊긴다.
- 결과가 잘못되면 장면을 바꾸지 않고 요청을 거절한다.
- 프로그램이 비정상 종료하지 않는다.

모든 검증을 통과하면 `-skeletal-multi-cut`의 기본값을 1로 바꾼다.

다중 절단의 기반 구조는 [MeshIslandMultiBoneCut.md](MeshIslandMultiBoneCut.md)를 따르고, 기존 패치의 분리 이력은 [PatchStaleFrozenJoints.md](PatchStaleFrozenJoints.md)를 따른다. 이 문서는 후보 선택, 실패 처리, 검증만 바꾼다.

## 현재 실패와 원인 (조사 메모 요약)

| 증상 | 원인 |
| --- | --- |
| Xbot 허벅지 다중 절단이 `0xC0000409`로 종료 | `SelectCrossingJoints`가 무한 평면으로 판정해 손가락 본(P20·P24)까지 고른다. 손가락에는 폐곡선이 없어 `RelabelCapLoops`가 예외를 던지고, 다중 `FinishCutResult`가 그 예외를 다시 던진다. |
| CesiumMan 연속 다중 절단이 `MI4d2 missing multi-P loop`로 실패 | 선택은 물리 포함 prepared pose로 하지만 분리 상태 필터가 없다. 그래서 이미 분리된 조각 쪽 본(P4/child7)이 후보에 들어간다(가설: 그 표면은 이전 제거 마스크로 빠져 폐곡선이 없다). |
| 척추 절단 시 양팔 구멍(uncapped 17) | 단일 P3 영역만 추출해 팔에 열린 경계가 생긴다. `CuttingSystem::UpdateOne`은 uncapped>0이어도 게시한다. |
| 다중을 끄면 한 본만 끊김 | 단일 선택은 P 하나의 영역과 constraint 하나만 처리한다. |

## 결정과 이유

**D1. 후보 본은 단일 절단과 같은 유한 사각형 안에서만 고른다.**
- `SelectCrossingJoints`의 교차 판정에 `SelectSegmentJoint`와 같은 사각형 경계를 적용한다. 사각형 정보는 이미 이 호출까지 전달된다.
- 이유: 사용자가 보는 절단면 밖의 본이 끊기면 안 된다.

**D2. 이미 분리된 본은 후보에서 뺀다.**
- 판정 자세는 지금처럼 물리 포함 prepared nodes(NodeId 인덱스)를 쓴다.
- (parent, child) 후보는 다음 중 하나면 뺀다.
  - P의 incoming constraint가 이미 끊겼다(`SkeletalPhysicsSystem::FindIncomingJoint`의 `AlreadyBroken`).
  - child가 owner·모델의 분리 이력 root subtree 안에 있다. 부모 체인 탐색은 `ApplyDetachRecord`의 방식을 재사용한다.
- rig가 아직 등록되지 않은 첫 요청은 끊긴 constraint와 분리 이력이 없으므로 필터를 통과시킨다.
- 적용 순서: child별 사각형·분리 검사 → parent별 대표 선택 → 조상 중복 제거. 반환 뒤에 지우면 유효한 자손 후보가 이미 사라져 있기 때문이다.

**D3. 실패는 예외 없이 결과로 돌려주고, 모두 무변경 거절로 정리한다.**
- `RelabelCapLoops` 결과에 실패 종류(Missing, SharedLoop, IslandConflict)와 실제 loop 집합, loop가 없는 P 목록을 담는다.
- 다음 지점의 예외도 같은 거절 정리로 모은다.
  - `OnCutResult`의 owner·geometry 접근과 결과 복사
  - `FinishCutResult` 두 몸체 분기의 `SetGeometry`·`BuildPieceSkin`·`QueueBreak`
  - `PrepareMultiBodies`·`PrepareMultiPublication`
- 거절 정리는 다음을 모두 요청 전 상태로 되돌린다.
  - 추출 작업: `SkeletalPatchJob::Cancel`의 fence 대기를 따른다.
  - 압축 버퍼: `DiscardBodyCompaction`의 지연 회수를 따른다.
  - 준비 몸체와 그 밖의 요청 상태: `m_Removal`, 스냅샷, pending detach roots, pending·in-flight 플래그, multi breaks
- 정리는 cutter 결과를 소비한 뒤, `QueueBreak(s)` 전에만 한다. Applied 이후 실패는 이번 범위 밖이다(D6).
- Request 안의 예외도 무변경 거절로 끝나며(MAEXC, reason="exception: ..."), 진단 요청이 아니면 종료 코드 0이다. 행렬은 MAEXC를 FAIL로 센다. `-skeletal-union-checks 1`은 첫 요청 평면을 형제 본 평면으로 바꾸므로 실패 주입 칸에만 쓴다.

**D4. Missing만 한 번 재시도하고, 나머지 실패는 거절로 끝낸다.**
- loop가 없는 P를 제외 집합에 넣고 처음(추출)부터 다시 한다.
- 이유: 몸체 묶음(`BuildCutBodyGroups`)과 Frozen·AF 정책은 P 집합에 맞춰 만들어진다. 자른 뒤 P 하나만 A에 합치면 그룹·정책과 맞지 않아 변형 결함이 생길 수 있다. 그래서 전체를 다시 계산한다.
- 남은 P가 1개면 그 P의 ID·child·side를 단일 경로에 강제로 넘긴다.
  - `Request`의 union 크기 1 이하 분기와 `SelectSegmentJoint`의 사각형 밖 leaf fallback이 제외를 무효화하지 않게 한다.
- 남은 P가 0개이거나 재시도도 실패하면 거절로 끝낸다.
- 거절 사유는 상태로 저장해 HUD에 표시한다. 로그 출력(`LogCutResult`)과는 따로 연결한다.

**D5. Torso 구멍(uncapped>0)은 MA-5에서 측정한 뒤 결정하고, 그 전에는 기본값을 바꾸지 않는다.**
- D1·D2 이후 팔 본도 후보가 되어 구멍이 닫힐 수 있다. 다만 아직 가설이다.
- MA-5 행렬에서 구멍이 남으면 그 결과를 게시하지 않고 거절할지 MA-6 전에 사용자와 정한다.

**D6. 범위 밖.** 접근 B(절개 경계 우선), 접근 C(현재 몸체 통합 절단), 절단 Undo, Applied 이후 rollback, 관절 부근 패치 재설계는 다루지 않는다.

## 인터페이스 골격

```cpp
// SegmentJointSelection: 평면은 기존 CutPlaneData로 받고 분리 판정만 추가한다
using DetachedEdgeFn = std::function<bool(uint32_t parent, uint32_t child)>;
std::vector<CrossingJoint> SelectCrossingJoints(const CutPlaneData& plane,
    const PreparedNodes& nodes, const DetachedEdgeFn& isDetached, ...);

// SkeletalPatchCopy: 예외 대신 결과를 돌려준다
enum class LoopFailure { None, Missing, SharedLoop, IslandConflict };
struct RelabelResult
{
    LoopFailure Failure;
    std::vector<uint32_t> Loops;              // P별 실제 loop
    std::vector<uint32_t> MissingLoopParents;
};

// 재시도 상태와 HUD용 거절 사유
struct MultiRetryState
{
    std::vector<uint32_t> ExcludedParents;
    uint32_t Attempt;      // 0 또는 1
};
```

진단 로그:
- `MASEL`: 필터 전·후 후보와 제외 사유별 개수
- `MAREJ`: 실패 종류, 재시도 여부, 최초·재시도·합계 시간
- `MAPLANE` 및 MA 평면 인자 거절: 기존 디버그 출력과 SP6 파일 로그(`%TEMP%\SP6-SkeletalPatchChecks.log`)에 함께 기록
- `MASTAT`: 시도별 요청 번호(request)·물리 cut 번호(cut, 제출 전 0), 모델, attempt(0/1), 게시/거절 및 사유, uncapped·uncapped_known, SKINSTALE(활성 패치의 분리 본 live weight 정점 수 합계)·skin_checked, 최초·재시도·합계 ms. 검사 불가/게시 전에는 skin_checked=0이며 SKINSTALE=0만으로 통과를 뜻하지 않는다.
- `-ma-plane-list "<cx,cy,cz/nx,ny,nz/halfWidth/halfHeight>;..."`: 모델 공간 평면을 순서대로 절단한다. 단일 `-ma-plane-*` 4개 인자와 함께 줄 수 없다(거절, 종료 코드 1). 요청 i+1은 요청 i의 최종 결과(게시 또는 최종 거절) 뒤 `-skeletal-break-demo-delay`초를 기다려 원본 캐릭터에 낸다. 거절은 순서를 멈추지 않는다. `MAPLANE seq=i/n ...`을 요청마다, 마지막 결과 뒤 `MASEQ done n= published= rejected=`를 남기고, `-physics-query-exit`가 먼저 끝내면 `MASEQ incomplete done=i/n`을 남긴다. 목록 모드에서 거절은 정상 결과로 세고 종료 코드 0이다(길이 1 목록도 같고, 단일 인자는 거절 시 1). 판정은 MASTAT/MASEQ 줄로 한다. `-capture`와는 함께 줄 수 없다(거절, 종료 코드 1).

`-cut-perf-quiet 1`에서는 로그용 계산도 하지 않는다.

## 단계 목록

각 단계는 개념 하나, 300줄 이내다. Codex 구현 → 별도 Codex 리뷰 → Claude 로컬 커밋 순서로 자동 진행한다. 단계마다 Release 빌드 약 1분, 리뷰 3~5분, 재현 실행 5~10분이 든다.

| 단계 | 개념 |
| --- | --- |
| MA-1 | D1 사각형 + D2 분리 필터, 적용 순서, `MASEL` |
| MA-2 | D3 loop 결과 계약(`RelabelResult`, cap 모호성→`IslandConflict`) + 첫 `RejectCutResult`: 다중 loop·준비 실패와 기존 stale/batch 거절 정리, 단일 P 동작·강제 skin 실패 PASS 유지 (완료) |
| MA-3 | 완료 — D3 잔여 예외 경계: `OnCutResult` null·복사, 두 몸체 `FinishCutResult`, `QueueBreak(s)` + missing-loop 주입 인자 |
| MA-4 | MA-4a 선택 제약 `590f217c`; MA-4b 요청 연결 `3d39c736`; MA-4c Missing 재시도 예약 `b9cea0fc`; MA-4d HUD 최종 거절 사유·문서 완료(구현, 미커밋) |
| MA-5 | 임의 절단면 테스트 인자(모델 공간 중심·법선·반폭·반높이, 카메라 고정) + 검증 행렬 + uncapped 계측 |
| MA-6 | (D5 결정 뒤) 기본값 1 전환, 문서·README·CodeMap 동기화 |

- 절단 지연 최적화(L1~L5)가 같은 파일을 고치므로, MA-1은 L5 커밋 뒤에 시작한다.

## 완료 조건

모든 검증은 `-cut-perf-quiet 0`으로 한다.

주의: missing·stale·fail·reject 주입은 P가 2개 이상일 때 발동한다. 단, missing 주입은 `Crossings.size() > 1 || forcedSingle` 조건이므로 재시도로 남은 강제 단일 P에서도 발동한다. 다중 경로 검증에는 `-skeletal-union-checks 1`을 함께 쓴다. `-skeletal-multi-missing 1`은 매 시도 실패, `2`는 첫 시도만 실패한다.

1. Xbot 양 허벅지 다중 절단이 정상 종료하고, `MASEL`에 손가락 P20·P24가 사각형 밖 사유로 제외된다.
2. CesiumMan 연속 다중 절단의 두 번째 요청에서 P4/child7이 분리 사유로 제외되고 게시가 성공한다.
3. missing-loop 주입(`-skeletal-multi-missing 1`: 매 시도 누락으로 최종 거절, `2`: 최초만 누락하여 남은 P의 재시도 성공 경로 확인; MA-3에서는 재시도 없이 거절):
   - 최종 거절이면 제거 마스크, 논리 constraint 상태, 스냅샷, 분리 이력이 요청 전과 같다(`ReadOriginalState`, `ReadDetachCheckBytes`).
   - 재시도가 성공하면 최종 게시분만 바뀐다.
   - SharedLoop·IslandConflict와 준비 실패 주입은 재시도 없이 무변경으로 거절된다.
4. MA-5 검증 행렬에서 비정상 종료 0, SKINSTALE 0. 각 칸에 최초·재시도·합계 시간을 기록한다.
   - 행렬: Xbot·CesiumMan × {양 허벅지, 허리, 척추+양팔, 어깨, 무릎 부근, 손 부근, 3회 연속, 역순}
5. Torso 구멍이 해소됐거나 명시적으로 거절된다(D5). 이것을 확인하기 전에는 MA-6을 시작하지 않는다.
6. 다중 off 회귀: 같은 인자·프레임에서 선택 결과와 MI 로그가 control과 같다. 시간·ID 같은 변동 필드는 비교에서 뺀다. RS/AR-4와 ST-4 검사도 PASS.
7. Release·Debug 빌드 통과, `-debug 1`에서 D3D12 ERROR 0.
8. 사용자가 임의 위치 절단을 직접 보고 확인한다.

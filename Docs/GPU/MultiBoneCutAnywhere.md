상태: 진행 중(MA-6a·6b 완료, 사용자 육안 확인 대기) — MA-1 `2dfdb581`, MA-2 `dad2e07d`, MA-3 완료(2026-11-30), MA-4a `590f217c`, MA-4b `3d39c736`, MA-5a `7b264af9`, MA-4c `b9cea0fc`, MA-4d HUD 완료(2026-11-30, MA-4 완료), MA-5b 상태 계측(MASTAT) 완료(2026-11-30), MA-5c 연속 요청(-ma-plane-list) 완료(2026-11-30), MA-5c2 두 번째 절단 종료 수정(Request 예외 경계·MI4b SKIP) 완료(2026-11-30), MA-5d 행렬 스크립트(Tools/CutPerf/Run-CutAnywhere.ps1, 21칸) 완료(2026-11-30), MA-5e 행렬 실행·판정 완료(2026-11-30, CRASH 0·SKINSTALE 0, MA-5 완료), D5 결정 (a) 거절(2026-11-30), MA-5f D5 uncapped 거절 `1a445b5d`·행렬 재실행 완료(2026-11-30, CRASH 0·SKINSTALE 0). 알려진 한계: `-cut-perf-log` 진단 버퍼 할당 실패는 예외 경계 밖. MA-6a 기본 on `dd7ca951`, MA-6b 검증 완료(2026-11-30). 완료 조건 8(사용자 육안 확인)은 사용자 몫

# 임의 위치 다중 본 절단 (MA)

## 목표

절단면을 캐릭터의 어느 위치에 두어도 다음을 만족하게 한다.

- 절단면이 지나는 본들이 함께 끊긴다.
- 결과가 잘못되면 장면을 바꾸지 않고 요청을 거절한다.
- 프로그램이 비정상 종료하지 않는다.

MA-6a(`dd7ca951`)에서 `-skeletal-multi-cut`의 기본값을 1로 바꿨으며, MA-6b에서 검증했다. 진단 옵션에 따른 기본값 예외는 아래 MA-6 검증 절을 따른다.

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
- **결정(2026-11-30): (a) 거절.** uncapped>0인 절단 결과는 게시하지 않고 D3의 무변경 거절로 정리한다. 구현은 MA-6 앞의 별도 단계로 하고, 그 뒤 행렬을 다시 돌려 영향 칸(CesiumMan 03·04·07·08·10)이 거절로 바뀌는지 확인한다.
- MA-5f 구현(`1a445b5d`): `SkeletalPatchCopy::OnCutResult`에서 기존 loop 실패 처리 뒤, 분류·압축 제출 전에 `LastUncapped>0`을 `RejectCutResult`로 거절한다. 단일·다중·강제 단일·attempt 1에 공통 적용하며 Missing이 동시에 있으면 기존 Missing 재시도/거절이 우선한다. 사유는 `uncapped N`, 기본 on이며 비교용 `-ma-reject-uncapped 0`으로 MA-5e 게시 동작을 유지한다. 거절 자체는 재시도를 예약하지 않는다. 스크립트는 CesiumMan 10에 attempt 1 uncapped 거절을 기대하고 이를 `REJECTED`로 집계한다(Xbot 기대값 유지). PowerShell 문법·합성 MASTAT 36조합 통과; 빌드·GPU 행렬 재실행 완료. 재실행 결과는 아래 결과 절의 MA-5f 재실행을 참조한다.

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
| MA-6 | MA-6a·6b 완료, 사용자 육안 확인 대기 — MA-6a 기본값 1 전환 `dd7ca951`, MA-6b 회귀·기본값 행렬·D3D12 검증 완료(2026-11-30), 문서·README·CodeMap 동기화; 완료 조건 8 사용자 확인 대기 |

- 절단 지연 최적화(L1~L5)가 같은 파일을 고치므로, MA-1은 L5 커밋 뒤에 시작한다.

## 완료 조건

모든 검증은 `-cut-perf-quiet 0`으로 한다.

주의: missing·stale·fail·reject 주입은 P가 2개 이상일 때 발동한다. 단, missing 주입은 `Crossings.size() > 1 || forcedSingle` 조건이므로 재시도로 남은 강제 단일 P에서도 발동한다. 다중 경로 검증에는 `-skeletal-union-checks 1 -skeletal-multi-cut 1`을 함께 쓴다(MA-6a의 진단 기본값 예외). `-skeletal-multi-missing 1`은 매 시도 실패, `2`는 첫 시도만 실패한다.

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

## MA-5 행렬 결과 (2026-11-30)

환경: ab9317e2, Release, NVIDIA GeForce MX450(드라이버 32.0.15.9186, 노트북 겸 Intel Iris Xe), `-skeletal-break-demo-cut-time 0`, delay 2, `-physics-query-exit 900`, `-cut-perf-quiet 0`. `Run-CutAnywhere.ps1`을 두 번 실행했다(run1/run2).

표기: `class 결과 uncapped 합계ms(run1/run2)`. SKINSTALE(checked)은 전 칸 0이다. 연속 칸은 요청 1/2/3 순이다.

| 칸 | Xbot | CesiumMan |
| --- | --- | --- |
| 01 양 허벅지 | PASS 게시 0, 96/208 | PASS 게시 0, 79/154 |
| 02 허리 | PASS 게시 0, 93/131 | PASS 게시 0, 72/92 |
| 03 척추+양팔 | PASS 게시 0, 89/158 | PASS 게시 **44**, 68/124 |
| 04 어깨 | PASS 게시 0, 96/165 | PASS 게시 **61**, 82/178 |
| 05 무릎 | PASS 게시 0, 79/173 | PASS 게시 0, 63/174 |
| 06 손 | PASS 게시 0, 87/184 | PASS 게시 0, 60/168 |
| 07 허벅지·허벅지·팔 | PASS 3게시 0/0/0, 86/89/72 (131/127/114) | PASS 3게시 **10/6/14**, 61/59/60 (110/119/189) |
| 08 팔·허벅지·허벅지 | PASS 3게시 0/0/0, 94/70/74 (109/147/100) | PASS 3게시 **13/13/6**, 61/60/58 (136/173/103) |
| 09 missing 주입 1 | FAIL MAEXC 거절 0, 301/382 | PASS(기대 거절) 10, 최초 89/재시도 25/합 116 (273/41/322) |
| 10 missing 주입 2 | FAIL MAEXC 거절 0, 296/377 | PASS 재시도 게시 10, 90/56/149 (204/75/285) |
| 11 RigRoot | - | EXPECTED-REJECT 1.3/1.1 |

합계(두 실행 동일): PASS 18, FAIL 2, CRASH 0, EXPECTED-REJECT 1, REJECTED 0, SKINSTALE(checked) 0, 게시 후 미검사 0. 완료 조건 4(비정상 종료 0, SKINSTALE 0)는 충족한다. 표의 FAIL 2건은 Xbot 09/10뿐이다. 시간은 run2가 run1보다 대체로 1.3~2배 느리다(같은 기기, 원인 미조사). uncapped 값은 두 실행에서 전 칸 같았다.

발견:
- Xbot 09/10: `MAEXC MI4h1 transformed selection mismatch`. `-skeletal-union-checks 1` 진단만 예외를 던지고 절단은 변경 없이 거절된다(exit 1). 주입 시나리오가 Xbot에서 성립하지 않는 것이며, 주입 없는 Xbot 칸은 전부 PASS다. 원인은 미조사.
- CesiumMan 09/10: 앞서 확인했듯 0,0.95,0 평면과 missing 2, union-checks 강제 단일 P3 실제 Missing 조합에서 attempt 0의 평면이 형제 평면으로 바뀐 경로가 있다. 이번 행렬의 09/10은 P13 제외 후 P17 재시도(attempt 1)로 09는 Missing 거절, 10은 게시.
- uncapped 합계는 로그의 `MI3e` 루프 segs 합과 같다(03: 1+27+4+1+1+8+1+1=44).

### Torso uncapped (D5 결정 재료)

- 구멍의 위치: CesiumMan 03·04는 `MASEL`에서 P 하나(P3, P7)만 남고 `MI4d2 loop=4294967295`(P의 루프를 못 찾음)이며 `MI3e` 루프 8개·14개가 전부 drop, `caps=0`이다. 즉 절단 평면 자체에 캡이 하나도 생기지 않았다(평면 y=0.95가 어깨·팔 높이라 몸통 링과 팔 부근 루프가 한꺼번에 열린다). 07/08(Cesium)은 P 루프 1개는 캡이 되고(`keep`), 나머지 소형 루프(6~11 segs)가 drop이다. 이 루프는 사각형 밖으로 제외된 다른 사지 표면이 평면에 잘린 단면이다. Xbot은 03 포함 전 칸 uncapped 0이다.
- 팔 본 후보: 03에서 `before=3 after=1 rect=0 excluded={}`로, 교차 후보 3개 중 팔 본이 상위 P3의 자손이라 조상 중복 제거로 빠진다. 팔이 별도 P가 되지 않았으므로 D1/D2 가설(팔이 후보가 되어 구멍을 닫음)은 성립하지 않는다. 04는 팔 P7만 선택되고 P4/child5·child7은 rect 제외다.
- 다중 on/off 비교(Release, `-skeletal-multi-cut 0`, 같은 인자): CesiumMan 03 uncapped 44(on 44), CesiumMan 02 uncapped 0(on 0), Xbot 03 uncapped 0(on 0). 세 칸 모두 선택 P가 하나라 다중 경로가 결과를 바꾸지 않았다. 옛 증상 17은 재현되지 않았다(평면·자세가 다름).
- 선택지(결정 아님):
  - (a) uncapped>0 결과를 게시하지 않고 거절: 이번 행렬에서 CesiumMan 03, 04, 07(3요청), 08(3요청), 10이 거절로 바뀐다(09는 이미 거절). 07/08은 첫 요청이 거절되면 이후 요청의 상태가 달라지므로 그 뒤 결과는 미측정이다. Xbot 칸은 영향 없다.
  - (b) 게시 유지(구멍 허용): 현재 측정 그대로다. 위 칸에서 최대 61 segs의 열린 경계가 남는다(03·04는 평면 캡 전부 없음, 07/08은 소형 부수 루프).
- 결정(2026-11-30, 사용자): (a) uncapped>0 결과는 게시하지 않고 무변경 거절한다. 작은 부수 구멍(07/08)도 거절 대상이다.

### MA-5f 재실행 (2026-11-30)

환경: `1a445b5d`, Release, 같은 기기·같은 인자, `Run-CutAnywhere.ps1` 1회. 빌드 오류 0(기존 C4756 경고만).

합계: cases=21, PASS 13, FAIL 2, CRASH 0, EXPECTED-REJECT 1, REJECTED 5, SKINSTALE(checked) 0, 게시 후 미검사 0.

표기: `class 결과 uncapped 합계ms`. 연속 칸은 요청 1/2/3 순이다.

| 칸 | Xbot | CesiumMan |
| --- | --- | --- |
| 01 | PASS 게시 0 219.7 | PASS 게시 0 84.1 |
| 02 | PASS 게시 0 111.5 | PASS 게시 0 169.7 |
| 03 | PASS 게시 0 90.0 | REJECTED 거절 "uncapped 44" 60.0 |
| 04 | PASS 게시 0 119.4 | REJECTED 거절 "uncapped 61" 37.6 |
| 05 | PASS 게시 0 115.9 | PASS 게시 0 108.5 |
| 06 | PASS 게시 0 111.3 | PASS 게시 0 139.2 |
| 07 | PASS 3게시 0/0/0 102.0/183.9/256.8 | REJECTED 3거절 uncapped 10/13/13, 41.8/81.4/90.4 |
| 08 | PASS 3게시 0/0/0 160.1/226.0/125.3 | REJECTED 3거절 uncapped 13/13/10, 60.1/53.6/92.5 |
| 09 | FAIL MAEXC 거절 0 396.4 | PASS(기대 거절) attempt 1 Missing, 10, 174.1(138.6+31.0) |
| 10 | FAIL MAEXC 거절 0 330.6 | REJECTED attempt 0 Missing → attempt 1 "uncapped 10", 292.4(203.5+79.3) |
| 11 | - | EXPECTED-REJECT "Incoming not OK" 1.5 |

발견:

- 예상대로 CesiumMan 03·04·07·08·10이 uncapped 거절로 바뀌었고 Xbot 칸 결과는 그대로다(09/10은 기존 MAEXC FAIL, 범위 밖).
- 07/08: 거절은 무변경(cut=0)이라 요청 2·3은 원본 상태에서 다시 잘린다. 그래서 MA-5e의 2·3번 값(07: 6/14, 08: 13/6)과 다른 10/13/13, 13/13/10이 나왔고 3요청 모두 거절됐다(`MASEQ published=0 rejected=3`). 게시가 없어 이 두 칸은 SKINSTALE 검사 대상이 없다.
- HUD·MASTAT 사유: `MAHUD reason=uncapped 44`, 재시도 칸은 `uncapped 10 (after retry)`. uncapped 거절은 재시도를 예약하지 않는다.
- 견고성 메모: 판정은 `cutting.LastUncapped`를 쓴다. 패치 경로는 한 번에 한 cut만 제출하고 다음 제출 전에 결과를 drain하므로 다른 결과 값과 섞이지 않는다(독립 리뷰 확인). 동시 제출을 허용하게 되면 결과별 `Uncapped`를 항상 채워 판정해야 한다.
- 실행 메모: `powershell -File`로 부르면 `$PSScriptRoot` 기본 경로가 비어 실패했고, `-Exe`·`-WorkDir`를 명시해 실행했다.

### MA-6 검증 (2026-11-30)

환경: `dd7ca951`(MA-6a), Release·Debug, NVIDIA GeForce MX450, 드라이버 32.0.15.9186(591.86), 보조 Intel Iris Xe.
`SkeletalPatchCopy::RequestBody`의 `-skeletal-multi-cut` 기본값은 1이다. 단, `-skeletal-union-checks`나 `-skeletal-recut-repro`가 0이 아니면 기본 0이며 명시 값이 우선한다.
`Run-CutPerf.ps1`의 단일 본 측정 4종은 `-skeletal-multi-cut 0`을 명시한다.

완료 조건 6: control `9d85683c`(기본 0)과 새 Release의 `-skeletal-multi-cut 0`을 같은 인자·프레임으로 비교했다. 선택·MI 로그(`Skeletal patch target=`, `Skeletal patch selected`, `MASEL`, `MI*`)에서 ms·ID·주소를 제거했다.

| 비교 | 프레임 | 비교 줄 수(control/새 exe) | exit(control/새 exe) | diff |
| --- | --- | --- | --- | --- |
| A Xbot RightUpLeg 단일 | 480 | 22/22 | 0/0 | 0 |
| B CesiumMan leg_joint_R_1 단일 | 480 | 21/21 | 0/0 | 0 |
| C CesiumMan 03 척추+양팔(중심 -0.02,0.95,0.07, 법선 0,1,0, 반폭·반높이 0.4) | 900 | 8/8 | 1/1(uncapped 기대 거절) | 0 |

- RS/AR-4: RS2b copy/K position·skin·kframe·endpoint·RS3 boundary·RS4 두 번째 재절단·AR4 5개 판정 모두 PASS, exit 0.
- ST-4: other-owner(case1~3)·rejected·cancelled·reset-cancel·stale의 snapshots/history 모두 PASS, exit 0. 기존 `SP7e2 pass=4 fail=0 n/a=2`도 유지했다.
- ST-4 3회 절단(RightUpLeg → LeftUpLeg → RightArm, 720프레임): 모두 published, SKINSTALE=0·skin_checked=1·cpu=exact·paletteFinite=1, exit 0. `CutPerf::Enabled` 조건 때문에 후속 절단에는 `-cut-perf-log <파일>`이 필요했다.

기본값 행렬: multi-cut 인자를 생략하되 09/10은 union-checks 때문에 `-skeletal-union-checks 1 -skeletal-multi-cut 1`을 명시했다. 21칸 합계 PASS 13, FAIL 2(Xbot 09/10 기존 `MAEXC MI4h1 transformed selection mismatch`), CRASH 0, EXPECTED-REJECT 1, REJECTED 5, SKINSTALE(checked) 0으로 MA-5f와 분류가 모두 같다.
CesiumMan 07은 uncapped 10/13/14로 세 번째 값이 MA-5f의 13과 다르지만 3요청 모두 거절되어 분류는 같다.

완료 조건 7: Release·Debug 빌드 오류 0, Debug assert 없음. `-debug 1` 출력을 실행 전부터 종료 후까지 네이티브 DBWIN 수집기(DBWIN_BUFFER 이벤트·매핑 구독)로 수집했다.

| 실행 | exit | D3D12 ERROR | CORRUPTION | D3D12 WARNING | DXGI ERROR |
| --- | --- | --- | --- | --- | --- |
| Release (a) ST-4 3회 절단, 기본 다중 경로, 720프레임 | 0 | 0 | 0 | 731 | 1 |
| Release (b) Xbot 01, 기본값, 900프레임 | 0 | 0 | 0 | 911 | 1 |
| Debug (b) 같은 인자 | 0 | 0 | 0 | 23 | 0 |

(a)는 요청 1/2/3 모두 published, (b)는 Release·Debug 모두 published·SKINSTALE=0·skin_checked=1이다. Release 각 실행의 DXGI ERROR 1건은 기존 `IDXGISwapChain::GetContainingOutput ... #80`(swapchain 어댑터·출력 불일치) 소견이며 Debug에는 없다. WARNING은 기존 중복 subresource barrier(#1008) 계열이다.
완료 조건 6·7 검증을 마쳤으며 완료 조건 8(사용자 육안 확인)은 사용자 몫이다.

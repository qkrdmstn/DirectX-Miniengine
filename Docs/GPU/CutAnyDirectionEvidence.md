상태: 진행 중 — CA-4c3 완료(Release 빌드·CPU·회귀·A/B·variety 검증, base bf544aae); CA-4b 완료 — anchor 분류 진단, 빌드·CPU·회귀·variety 재검증 완료(base `94e11564`, 2026-12-01); CA-4a(`94e11564`)·CA-6a·CA-1·CA-2 근거 보존

# 어떤 방향의 절단도 게시하기 — 검증 근거

[설계·단계·완료 조건](CutAnyDirection.md)의 CA-1·CA-2 상세 기록이다. 후속 단계 완료를 뜻하지 않는다.

## CA-1 구현·검증 (2026-11-30, 미커밋)

- `LogCapDiagnostics`는 `OnCutResult`의 재라벨링·Missing 재시도·uncapped 거절 전에 원본 진단을 SP6 writer로 남긴다. `CuttingSystem::UpdateOne`이 작업별 `Status[6]`·`Status[7]`을 결과로 전달한다.
- `RankBoundaryCS::main`의 진단 pass는 ear clipping 전 leader·bad·좌표를 유지하고, 이후 이미 계산된 leader의 cap 완료 비트만 snapshot에 더한다. active 필드의 bit0은 기존 유효성, bit1은 cap 완료다. 출력 geometry·분류·거절 조건은 바꾸지 않는다.
- 합계: `MALOOP request=N attempt=A known=1 loops=L failedEarSegments=F badBoundaryMask=B openBoundarySegments=O`
- loop: `MALOOP request=N attempt=A loop=L bad=B capCompleted=0|1 segments=S`
- GPU 결과 전 거절은 `known=0 loops=0`과 세 합계 `-1`로 미측정을 표시한다. 기존 MASTAT와 같이 quiet=1이면 진단을 생략한다.
- `Tools/CutPerf/Run-CutVariety.ps1 -Set Vertical|Variety|All -OutDir <저장소 밖>`은 원본 세로 10건/12요청·다양한 절단 23건/31요청을 보존한다. `-Exe`, `-WorkDir`, `-TimeoutSec`를 지원한다.
- 사례별 원시 `.log`, 요청별 `summary.csv`·`summary.md`에 최종 PASS/REJECTED/CRASH와 모든 시도의 MALOOP를 기록한다. 결과 누락·예외·시간 초과·비정상 종료도 CRASH로 표시한다.
- PowerShell 문법, 원본 33사례/43평면의 값·순서 일치, 합성 로그의 재시도 보존·요청별 판정·저장소 내부 출력 거절을 확인했다. 별도 Codex 정적 리뷰에서 지적 사항은 없었다.
- Release 빌드 exit 0: `%TEMP%\CA1-Release-804ee32684d1413f9a737d6889d47118\build.log` (미변경 MiniPhysics Release 라이브러리 재사용, vcpkg 설치 생략). 외부 targets를 `ForceImportBeforeCppTargets`로 적용해 출력·중간·shader·추적 경로를 외부로 지정했다.
- 최초 빌드는 늦은 경로 재정의 때문에 저장소의 기존 Intermediate 추적 파일 일부를 갱신하여 중단했다. 기존 파일은 삭제하지 않았다. 재실행은 외부 경로에서 완료했고 build.lock은 해제했다.
- 단일 본 수평 절단 A(Xbot RightUpLeg)·B(CesiumMan leg_joint_R_1), `-skeletal-multi-cut 0`, 480프레임: 이전/새 exe 모두 exit 0. 시각·ID·주소를 제외한 선택·MI·절단/게시 결과 24/24줄·23/23줄 모두 diff 0이다. 같은 외부 폴더의 `before-A/B.log`, `after-A/B.log`에 보존했다.

- 통합 러너 `-Set All` Release 실측: 33사례/43요청, PASS 23·REJECTED 20·CRASH 0·MAEXC 0. Vertical은 12요청 전부 거절, Variety는 31요청 중 PASS 23·거절 8이다. 거절 해소는 후속 단계 범위다.
- 결과: 같은 외부 폴더의 `All/summary.csv`, `All/summary.md`, 사례별 로그. 51개 MASTAT 시도와 51개 MALOOP 합계가 대응하고, 요약의 MALOOP 누락은 0이다. 설치 GPU: NVIDIA GeForce MX450/32.0.15.9186, Intel Iris Xe/27.20.100.9415. 실행은 원본 러너의 프레임·인자를 유지했다.

## MA 행렬 03 설계 검토 근거

- 수용된 검토 메모의 t=0 계산에서 양팔 교점은 모두 사각형 안이다: Xbot (0.17,1.28,-0.01)/(-0.16,1.28,-0.04), CesiumMan (0.10,0.95,0.11)/(-0.16,0.95,-0.07). 이는 CA-1 실행 검증이나 요청 순간 posed bake를 대체하지 않는다.

## CA-2 리뷰 수정 검증 (2026-11-30)

- 수정: `SkeletalPatchCopy::Update`는 재준비가 `ReasonStored`를 설정했으면 구체적인 거절 사유를 유지한다. 준비 단계가 사유를 남기지 않은 경우에만 `RetryPrepareFailed`로 마무리한다.
- `CheckLegacyMAComparison`은 다중 교차 사슬 `(0.8,-1,0)→(0.8,1,0)→(0,-1,0)`에서 legacy의 node=1/side=1과 MASEL 강제 단일 선택의 node=0/side=0 차이를 검증한다. 단일 교차 사슬에서는 node=0/side=0 동등성을 검증한다. legacy side는 `RequestBody`와 같은 부모 부호 규칙으로 계산한다.
- Release CPU 테스트: build/run exit 0, **192 checks PASS**. 신규 ModelViewer Release 빌드 exit 0. 모든 빌드는 공통 `build.lock`으로 직렬화하고 TEMP 출력 경로를 사용했다. 빌드 전후 추적 파일 비교에서 빌드로 인한 변경은 없었다.
- 기준 exe는 기존 CA-1 출력이 CA-2 빌드에 재사용되어 있어 `485aca98` 소스를 TEMP에 추출해 다시 빌드했다(exit 0). 기준 `SkeletalPatchCopy.cpp` blob은 `4b5989e620c44689cee3f8c150dcbe63ef2e73de`로 해당 커밋과 일치한다.
- 신규 exe SHA256: `D6336C12C848B4561CB3EE0DB7BBA59828090C752B963FCEA51565F4517C1BA4`. 기준 exe: `625DBF358204AAEA186C5597E1115B4AC957519BD9DA5D2BCA33837B61FE2D4E`.
- 동시 작업 중 HEAD가 `25755bcf`로 이동했지만 비교에는 위 두 exe를 고정했다. 동시 작업 파일은 수정하지 않았다.
- 근거 루트: `%TEMP%\CA2-Review-Fixes`. `NewExe`, `BaselineExe`, `build.log`, `baseline-build.log`, `cpu-build.log`, `cpu-run.log`, `regressions.csv`, `All/summary.csv`, `Anywhere/summary.csv` 및 사례별 SP6 로그를 보존한다. 모든 GPU 실행의 작업 디렉터리는 `MiniEngine/ModelViewer`다.
- 환경: Release/x64(솔루션 Windows), 등록 GPU/드라이버는 NVIDIA GeForce MX450/32.0.15.9186 및 Intel Iris Xe/27.20.100.9415이며 레지스트리에서 확인했다.

### b. 회귀 8종 (이전 빌드 결과 — 아래 최종 재검증으로 대체)

모든 실행은 `-debug 1`을 사용했다. **6 PASS / 2 FAIL**, SP6 로그의 D3D12 ERROR는 0이다. FAIL과 비정상 종료는 통과로 처리하지 않는다.

| 실행 옵션 (`-debug 1` 공통) | 종료 코드 | 결과 |
| --- | ---: | --- |
| `-skeletal-patch-offset-copy 1 -skeletal-patch-checks 1` | 0 | PASS |
| `-skeletal-patch-break-checks 1` | -1073740791 | FAIL: 후속 요청 MASEL P=0 거절 뒤 비정상 종료 |
| `-skeletal-break-checks 1` | 0 | PASS |
| `-skeletal-break-xbot 1` | 0 | PASS |
| `-attached-recut-checks 1` | 0 | PASS |
| `-rig-bone-cut-checks 1` | 1 | FAIL: P=0 거절 뒤 RBC D5·attachment·fall·joint·forced-failure 검사 실패, FAIL 표기 6개 |
| `-skeletal-break-demo 2 -skeletal-break-demo-delay 2 -physics-query-exit 300` | 0 | PASS |
| 직전 옵션 + `-skeletal-union-checks 1 -skeletal-multi-cut 1` | 0 | PASS |

### d. CutVariety 전체

`Run-CutVariety.ps1 -Set All`: **33사례/43요청, PASS 20 / REJECTED 23 / CRASH 0 / DIAG-MISSING 0**, 러너 exit 0. CA-1의 PASS 23 / REJECTED 20 / CRASH 0 대비 게시 3건 감소: `C08-shin#1`, `C12-forearm-thighs-shin#3`, `X11-hand-thighs-shin#3`가 모두 `P=0 pending`으로 바뀌었다. 다른 거절의 사유 변화는 `variety-diff.csv`에 보존한다.

| 거절 사례 | 요청 | 사유 |
| --- | ---: | --- |
| Cesium-V1-left-side | 1 | uncapped 7 |
| Cesium-V2-right-side | 1 | uncapped 15 |
| Cesium-V3-left-then-right | 1 | uncapped 7 |
| Cesium-V3-left-then-right | 2 | uncapped 15 |
| Cesium-V4-coronal | 1 | Missing |
| Cesium-V5-thigh-lengthwise | 1 | P=0 pending |
| Xbot-V1-left-side | 1 | uncapped 88 |
| Xbot-V2-right-side | 1 | P=0 pending |
| Xbot-V3-left-then-right | 1 | uncapped 88 |
| Xbot-V3-left-then-right | 2 | P=0 pending |
| Xbot-V4-coronal | 1 | Incoming not OK |
| Xbot-V5-thigh-lengthwise | 1 | P=0 pending |
| C05-chest | 1 | uncapped 6 |
| C06-neck | 1 | P=0 pending |
| C08-shin | 1 | P=0 pending |
| C10-knee-then-thigh | 2 | P=0 pending |
| C11-thigh-then-recut-same | 1 | uncapped 10 |
| C11-thigh-then-recut-same | 2 | uncapped 10 |
| C12-forearm-thighs-shin | 3 | P=0 pending |
| X02-thighs-tilt45z | 1 | uncapped 36 |
| X09-knee-then-thigh | 2 | P=0 pending |
| X10-thigh-then-recut-same | 2 | P=0 pending |
| X11-hand-thighs-shin | 3 | P=0 pending |
### e. CutAnywhere 셀별 MA-5f 비교

**PASS 12 / FAIL 2 / REJECTED 6 / EXPECTED-REJECT 1 / CRASH 0**, 러너 exit 0. MA-5f는 PASS 13 / FAIL 2 / REJECTED 5 / EXPECTED-REJECT 1 / CRASH 0이다. 분류 변화는 CesiumMan 06(hand) 한 셀이다. Xbot 09/10의 `MI4h1 transformed selection mismatch`는 그대로 남는다. 셀별 분류와 러너 종료 코드를 별개로 판정했다.

| 셀 | MA-5f | 신규 | 신규 사유(요청 순서) |
| --- | --- | --- | --- |
| Xbot-01-both-thighs | PASS | PASS | Published |
| Xbot-02-waist | PASS | PASS | Published |
| Xbot-03-spine-arms | PASS | PASS | Published |
| Xbot-04-shoulder | PASS | PASS | Published |
| Xbot-05-knee | PASS | PASS | Published |
| Xbot-06-hand | PASS | PASS | Published |
| Xbot-07-seq-thigh-thigh-arm | PASS | PASS | Published; Published; Published |
| Xbot-08-seq-arm-thigh-thigh | PASS | PASS | Published; Published; Published |
| Xbot-09-inject-missing1 | FAIL | FAIL | exception: MI4h1 transformed selection mismatch |
| Xbot-10-inject-missing2 | FAIL | FAIL | exception: MI4h1 transformed selection mismatch |
| CesiumMan-01-both-thighs | PASS | PASS | Published |
| CesiumMan-02-waist | PASS | PASS | Published |
| CesiumMan-03-spine-arms | REJECTED | REJECTED | uncapped 13 |
| CesiumMan-04-shoulder | REJECTED | REJECTED | P=0 pending |
| CesiumMan-05-knee | PASS | PASS | Published |
| CesiumMan-06-hand | PASS | REJECTED | P=0 pending |
| CesiumMan-07-seq-thigh-thigh-arm | REJECTED | REJECTED | uncapped 10; uncapped 13; uncapped 14 |
| CesiumMan-08-seq-arm-thigh-thigh | REJECTED | REJECTED | uncapped 13; uncapped 13; uncapped 10 |
| CesiumMan-09-inject-missing1 | PASS | PASS | Missing |
| CesiumMan-10-inject-missing2 | REJECTED | REJECTED | uncapped 10 |
| CesiumMan-11-rigroot | EXPECTED-REJECT | EXPECTED-REJECT | Incoming not OK |

### c. 완료 조건 7 및 Missing P=1→0

A=`-skeletal-break-demo 1 -skeletal-break-demo-bone mixamorig:RightUpLeg`, B=`-skeletal-break-demo 2 -skeletal-break-demo-bone leg_joint_R_1`, Demo2=`-skeletal-break-demo 2`. 각각 MA 기본 on과 `-skeletal-multi-cut 0`으로 실행했다. 공통 인자는 CA-1 방식의 `-debug 0 -skeletal-break-demo-delay 2 -physics-query-exit 480 -cut-perf-quiet 0`이다. 기준/신규 **12회 모두 exit 0**, 일반 비교 실행의 FAIL·D3D12 ERROR는 0이다.

| 사례 | MA 옵션 | 기준=신규 P/child/B side | MASEL diff | 선택·side diff | MI diff (비교 줄 수) | 게시 diff |
| --- | --- | --- | ---: | ---: | --- | ---: |
| A | 기본 on | 65/66/0 | 0 | 0 | 0 (21/21) | 0 |
| B | 기본 on | 17/18/0 | 0 | 0 | 0 (20/20) | 0 |
| Demo2 | 기본 on | 8/9/0 | 0 | 0 | 0 (20/20) | 0 |
| A | multi-cut 0 | 65/66/0 | 양쪽 없음 | 0 | 0 (21/21) | 0 |
| B | multi-cut 0 | 17/18/0 | 양쪽 없음 | 0 | 0 (20/20) | 0 |
| Demo2 | multi-cut 0 | 8/9/0 | 양쪽 없음 | 0 | 0 (20/20) | 0 |

**위 실제 A/B·Demo2 실행의 동작 차이는 없다.** MASEL은 신규 `nested={...}` 필드를 제외해 비교했다. MA 기본 on에서 신규는 legacy/Rig 선택을 우회하므로 `RigSelect` 한 줄이 생략되고 MASEL에 `nested` 한 필드가 추가된다. 이는 진단 형식 차이이며 P·side·MI·게시 변경이 아니다. 선택 비교는 `LW1 P`, target, GPU selected, `MI2` 기본 side, `MI4d2` childSide 5줄이고 게시 비교는 3줄이다. 식별자·주소를 정규화한 원문과 diff는 `norm-*`, `diff-*`, `comparison.csv`에 보존한다.

- 강제 Missing: `-debug 1 -skeletal-break-demo 2 -skeletal-break-demo-delay 2 -physics-query-exit 600 -skeletal-break-demo-cut-time 0 -cut-perf-quiet 0 -skeletal-multi-missing 1 -ma-loop-diag 1 -ma-plane-list 0.132,0.83,0.21/0,1,0/0.12/0.12`.
- `skeletal-union-checks 1`은 첫 요청 평면을 형제 P 진단 평면으로 교체하므로 위 단일 P 검증에서는 끈다. 최초 MASEL `{P8}`에서 Missing을 주입해 재시도 시 `{}`가 됐다. 주입에 의한 `MI4d2 diagnostic FAIL ... missing real loop`는 의도한 Missing 진단이며, 정리 검사는 `original/mask/constraint=PASS history=PASS publish=0 break=0 mask=0`이다.
- 주입 실행 exit 0, 최종 MASTAT `attempt=1 reason="P=0 pending"`, MAHUD `reason=P=0 pending (after retry)`. 뒤에 `RetryPrepareFailed`로 덮어쓰는 줄은 없다. `missing-injection.log`, `injection-console.log`에 보존한다.
- 조건 7은 이 비교 범위에서 충족한다. b의 회귀 2건 실패와 d/e의 게시 감소가 남아 있어 CA-2 전체 검증을 전부 통과한 것으로 표시하지 않는다.

## CA-2 최종 재검증 (2026-11-30, `ee357a06` 기반, 미커밋)

- 반영: P=0에서 legacy leaf가 AlreadyBroken이면 그 자리에서 `Incoming not OK` 거절(기존 `SP7b rejected: incoming=3` 로그, `m_Completed`는 건드리지 않음 — 올리면 `IsPending()`이 참이 되어 `SP7b second C` 검사가 예외). boneYield 단락 분리, 중복 `skeletal-union-checks` 읽기 제거. 첫 시도에서 `m_Completed`를 올려 회귀 2번이 비정상 종료했고 제거 후 해결했다.
- 환경: Release/x64, 새 폴더 `%TEMP%\CA2-Final-20261130`(Output·Intermediate·로그). 빌드 exit 0, `build.lock` 사용 후 제거. 빌드 후 `git status`에 빌드 산출 추적 변경 없음.
- CPU(Release/기존 명령): SkeletalPatchTests 192 PASS, CrossingComponentsTests 257 PASS, WeldedEdgeTopologyTests PASS, LatticeTopologyTests 2011 PASS.
- 회귀 8종(`-debug 1`): 8/8 PASS, exit 0, FAIL 0, D3D12 ERROR 0. 이전 6/8(패치 break 비정상 종료, rig 검사 실패)이 해소됐다.
- 조건 7 A/B(A·B·Demo2 × MA 기본·`-skeletal-multi-cut 0`, 기준 exe `CA2-Review-Fixes\BaselineExe`): MASEL·선택·MI·게시 diff 모두 0, 6쌍 exit 0.
- CutVariety `-Set All`: 33사례/43요청 PASS 20 / REJECTED 23 / CRASH 0 / DIAG-MISSING 0, 이전과 동일. 사유는 이전과 1건만 다르다: X09-knee-then-thigh#2 `P=0 pending` → `Incoming not OK`(허용). 사유 분포: uncapped 다수, Missing 1, P=0 pending 10, Incoming not OK 2. 목록은 `variety-rejections.txt`.
- CutAnywhere: PASS 12 / FAIL 2(Xbot 09·10 `MI4h1 transformed selection mismatch`, 기존) / REJECTED 6 / EXPECTED-REJECT 1 / CRASH 0, 이전과 동일. 이전과 다른 값은 CesiumMan-07 3번째 요청 `uncapped 14` → `12`(거절 분류 동일).

## CA-6a loop-local crossing (2026-12-01, 미커밋, base `ee550a2b`)

- 환경: Release/x64, NVIDIA GeForce MX450, driver `32.0.15.9186`. 새 빌드·실행·CSV·디버그 출력은 `%TEMP%CA6a-20261201`에 보존했다. 작업 폴더는 `MiniEngine/ModelViewer`, ModelViewer는 순차 실행했다.
- 빌드: 새 Output/Intermediate에서 Jolt·MiniPhysics 포함 전체 빌드 exit 0(181.2초), 리뷰 보완 후 빌드 exit 0(40.5초). 지정 build.lock을 사용·제거했다. 독립 리뷰의 Rank4 대형 입력 이중 순회 지적은 Link와 같은 4096 선분 제한으로 해소했다.
- 기본 0인 `-cap-loop-local-cross 1`만 Link/Rank 교차 판정을 바꾼다. off는 추가 dispatch 0이며 Static에도 같은 설정을 적용한다. CPU 임시 진단·addedBits·파일 덤프를 제거하고 GPU cap 선분의 MACROSSL/MACROSSP만 추가했다.
- off 회귀 8종 8/8 PASS, FAIL·D3D12 ERROR/CORRUPTION 0. 조건 7 A/B·Demo2 × 기본/legacy 6쌍 모두 exit 0, MASEL·선택/side·MI·게시 24항목 diff 0(이전 AB 정규화 방법 그대로).
- CPU: SkeletalPatchTests 192, CrossingComponentsTests 257, WeldedEdgeTopologyTests, LatticeTopologyTests 2011 모두 PASS. 기존 MeshCutting CPU 테스트에 Link/Rank 셰이더 직접 검사는 없으며 GPU 실행으로 검증했다.

| All 33사례/43요청 (cap 옵션 1) | PASS | REJECTED | CRASH / 진단 누락 | 실험 대비 class·reason diff |
| --- | ---: | ---: | --- | ---: |
| ma-comp-extract 0 | 22 | 21 | 0 / 0 | 0 (ExpOff 22/21과 동일) |
| ma-comp-extract 1 | 31 | 12 | 0 / 0 | 0 (ExpOn 31/12와 동일) |

- comp 0 거절: uncapped 9(7×2·15×2·86×2·6×1·10×2), Missing 1, P=0 pending 7, Incoming not OK 2, IslandConflict 2. comp 1: Missing 1, Incoming not OK 3, P=0 pending 6, IslandConflict 2. X02/X03은 comp 1에서도 uncapped 0 뒤 IslandConflict가 남는다(CA-4c).
- 같은 Static `-debug 1 -cut 1 -physics-query-exit 300 -cut-validate 1`: 기준/off/on 모두 exit 0, segments=8, cap loops=1, uncapped=0, error=0, badBoundaryMask=0. capRounds/Marked/Removed/MaxLoop/MappedLoops=2/6/5/8/0 모두 동일; on의 cap 수 증감 0.
- 두 옵션 on + `-debug 1` Vertical 10사례/12요청: PASS 10 / REJECTED 2 / CRASH 0 / 진단 누락 0, D3D12 ERROR/CORRUPTION 0. 일반 All은 기본 debug 0이며 debug 회귀·Static·Vertical에서 실제 디버그 문자열을 수집했다.
- GPU 진단: comp 1 Xbot-V1의 cross-loop 7쌍·교차점 13개를 재현했고 uncapped=0, SKINSTALE=0으로 게시했다. 임시 CPU/GPU 선분 덤프 파일은 생성되지 않았다.
- 기존 DXGI #80·D3D12 WARNING #974/#1008 및 빌드의 pwsh.exe 누락 메시지는 유지됐다(이전 CA2 빌드에도 있음). 외부 디버그 helper의 종료 직후 process 소멸 대기 부족으로 runner가 한 번 중단돼 대기를 추가한 뒤 회귀 8종을 다시 완료했다. 앱 크래시는 아니었다.
- 추가 Xbot-V1 off 대조(기준/신규 각 2회): 원시 MALOOP leader·bad=1 그룹 구성은 같은 exe의 반복에서도 변했다. bit별 선분 수는 모두 동일(첫 시도 bad 0/1/4=19/86/190, cap 완료 19, uncapped 276; 재시도 bad 0/1=21/88, cap 완료 21, uncapped 88). mask·failed-ear·최종 사유도 같으며 원문·집계 JSON을 off-cross-*에 보존했다.
- ModelViewer 잔류 프로세스·build.lock 없음, `git diff --check` 통과. Intermediate 삭제는 자동 승인 검토가 절대 경로 재귀 삭제를 `blocked by policy`로 거절하여 미수행했다. `%TEMP%CA6a-20261201Intermediate`가 남아 있으며 Output의 새 exe·CPU 실행 파일·로그도 보존했다.

## CA-4a 절단 후 연결 그래프 (2026-12-01, 미커밋, base `e7f79eb0`)

- `PostCutGraph::Build`는 잔여 원본·패치 반평면을 용접 변으로 연결한다. `DiagnoseIslands`의 기존 부호와 Submit State↔위상 대응을 보관하며, `OnCutResult`에서 재라벨·거절 전에 MACUTG를 기록한다. 기본 off인 `-ma-loop-diag 1` 전용이며 추가 GPU readback·게시 변경은 없다.
- 산출물: `%TEMP%\CA4a-20261201-042231`의 build.log, CPU/, regressions.csv, Variety-comp/summary.csv, Debug-*/, MACUTG.csv, metrics.json. GPU NVIDIA GeForce MX450, driver `32.0.15.9186`, Release/x64, 작업 폴더 `MiniEngine/ModelViewer`, 전 실행 순차 처리.
- 새 Output/Intermediate에서 Jolt·MiniPhysics 포함 Release 빌드 exit 0(185.9초), 지정 build.lock 생성·제거. CPU: PostCutGraphTests(튜브·연결 잔존·비다양체·중첩 shell·제거·결정성), SkeletalPatchTests 192, CrossingComponentsTests 257 모두 PASS.
- `-debug 1` 회귀 8/8 PASS(202.3초). All도 `-debug 1 -cap-loop-local-cross 1 -ma-comp-extract 1`로 실행: 33사례/43요청 PASS 31 / REJECTED 12 / CRASH 0 / DIAG-MISSING 0(1490.0초). 이전 CA6a-ReviewFix 결과와 43요청 class·reason diff 0, 디버그 출력 D3D12 ERROR/CORRUPTION 0. 기존 DXGI #80은 유지됐다.
- cap readback 37회 모두 MACUTG가 존재하며 167 loop 중 분리 167 / sameComp 0 / 미해결 0. Vertical은 Cesium V1/V2/V3#1=5성분·4loop, V3#2=9·3, V4 두 시도=2·1, V5=2·1; Xbot V1/V3#1=107·12, V2=108·13, V3#2=114·13, V5=99·4. Xbot V4는 readback 전 Incoming not OK로 그래프 없음.
- X02 두 시도=111성분·16loop, X03=109·14로 최종 IslandConflict 유지. 03 유사 X04/X05(중첩 P4/P13/P37)=99·4 / 100·5, 전 loop가 서로 다른 성분을 잇는다. anchor·소유권 변경은 후속 CA-4b/4c 범위다.
- MACUTG ms(p50/max, 계산 호출·retry 포함): 디버거 연결 All에서 Xbot n=18 7190.514/9332.012, CesiumMan n=19 123.829/235.522. 별도 일반 실행 V1+V3 각 3요청은 Xbot 52.165/62.180, CesiumMan 4.185/4.745ms, 6/6 PASS이며 성분·loop·sameComp 수 일치. 연속 두 번째 요청의 노드·변 수는 실행 간 차이가 있어 동일 입력 성능 비교로 해석하지 않는다.
- 별도 읽기 전용 Codex 리뷰에서 지정 survey 대비 추가 구현 결함 없음. 평면 위 변은 survey의 side0=(max>0 또는 양쪽 0), side1=(min<0)을 그대로 따른다. 음수 면의 공면 변 소유와 GPU 방출 기하의 차이는 survey에 명시된 후속 설계 위험이다. 디버거 실행의 높은 할당 비용 원인은 확정하지 않았다.
## CA-4a 리뷰 보완 재검증 (2026-12-01, 미커밋, base `e7f79eb0`)

- 초기 리뷰에서 후속 위험으로 남긴 공면 변을 보완했다. `PostCutGraph::Build`는 side 1의 공면 변 접촉도 보존하며 같은 삼각형의 양쪽 노드는 직접 연결하지 않는다. 활성 kind 2 선분은 용접 변 incident의 음수 세 번째 정점에서 패치·잔여 원본 성분을 조회한다. 일반 교차 조회는 유지하며 성분 후보·선분 쌍 불일치는 ambiguous, 누락은 unresolved 루프로 남긴다.
- 변 집합·이웃 임시 벡터를 제거하고 발견 즉시 union한다. 비다양체 incident는 참조로 순회하고 부모·패치 역참조 배열을 재사용한다. MACUTG는 고유 변 수 대신 `valid`, 실패 `reason`·`leader`/`tri`, `ambiguousLoops`, `unresolvedLoops`, `boundaryEdges`, `nonManifoldEdges`, `ms_nodes`·`ms_union`·`ms_loops`를 기록한다. 입력 준비·Build 예외는 게시와 격리한다.
- 산출물: `%TEMP%\CA4a-Fixes-20261201-050629`의 build.log·CPU/·regressions.csv·Variety-comp/summary.csv·MACUTG.csv·MACUTG-phases.csv·MACUTG-totals.json·comparison-result.txt. 새 Output/Intermediate·Jolt 포함 Release/x64 빌드 exit 0, 187.6초, 지정 build.lock 생성·제거.
- CPU 3종 PASS: PostCutGraph(음수-음수 공면 접촉·양방향 패치/잔여 접합·완전 공면 인접·kind 2/4 전용 및 일반 교차 혼합 루프·음수 incident 누락·모호성 포함), SkeletalPatch 192, CrossingComponents 257. `-debug 1` 지정 회귀 8/8 PASS, exit 0·timeout/FAIL 0, 73.2초.
- 일반 실행(디버거 없음) `Run-CutVariety.ps1 -Set All -ExtraArgs "-cap-loop-local-cross 1 -ma-comp-extract 1"`: 33사례/43요청 PASS 31 / REJECTED 12 / CRASH 0 / DIAG-MISSING 0, 804.7초. 최초 CA-4a 기준 43요청 class·reason diff 0. ModelViewer는 전 실행 순차 처리했다.
- MACUTG 37호출에서 valid=0은 0회. 167루프의 ambiguous/unresolved/sameComp는 각각 0/0/0이며 모두 서로 다른 성분 쌍을 조회했다. 두 모델 모두 boundaryEdges/nonManifoldEdges=0. 아래 시간은 retry 포함 일반 실행의 p50/max(ms), 로그 문자열 생성은 측정 밖이다.

| 모델 (호출) | 전체 ms | ms_nodes | ms_union | ms_loops |
| --- | ---: | ---: | ---: | ---: |
| CesiumMan (19) | 0.235 / 0.403 | 0.015 / 0.024 | 0.215 / 0.378 | 0.004 / 0.008 |
| Xbot (18) | 2.018 / 4.114 | 0.109 / 0.867 | 1.871 / 3.913 | 0.0065 / 0.080 |

- 새 파일 3개 BOM·C++14 CPU 빌드·`git diff --check` 확인. 종료 후 ModelViewer·build.lock 없음. 자동 승인 검토가 새 빌드의 Intermediate 재귀 삭제를 `blocked by policy`로 거절하여 해당 하위 폴더는 남겼다. 기존 변경과 이전 빌드 폴더는 보존했다.
## CA-4b anchor 분류 진단 (2026-12-01, base `94e11564`)

- `AnchorClassify::BuildCache`가 위상 삼각형별 지배 joint(rest weight 합 argmax, 동점 낮은 팔레트 번호)와 rest 면적을 지연 생성한다. welded-edge 위상처럼 `Model::m_AnchorClassifyCache`가 소유해 모델 해제·교체 후 같은 주소가 재사용되어도 이전 캐시를 물려받지 않는다. 패치 노드(N+2·patch+side)는 원본 삼각형으로 역참조한다.
- 현재 규칙: root anchor는 스켈레톤 최상위 joint의 지배 삼각형이며, 비면 유효한 legacy 자식 anchor가 있는 P의 자식 subtree 밖 BFS 첫 joint를 쓴다(`rootFallback`). root anchor 성분 중 면적 최대가 A(동점 낮은 성분 번호), 나머지 root anchor 성분은 loop 자식 쪽에 닿아도 B에 넣지 않고 독립으로 남긴다.
- B_i는 P_i 교점을 감싸는 모든 cap loop의 자식 쪽 성분이다. 양쪽 성분이 같거나 자식 쪽에 root anchor가 있거나 성분이 미해결·모호한 loop는 후보에서 뺀다. 한 성분을 여러 중첩 P가 주장하면 가장 깊은 P가 가진다. 쓸 후보가 없으면 `notSeparated`, A·B에 속하지 않은 성분은 독립이다.
- 옛 자식 joint anchor/BFS·최상위 P 규칙은 `legacyB=` 비교 전용이다. 자식 subtree에 anchor가 없다는 제외도 `legacyExcludedP=`에만 기록하며 현재 loop 기반 B 후보를 제외하지 않는다. `legacyNotSeparated=[P:root 성분 비율%]`도 비교용이다.
- `OnCutResult`는 MACUTG 직후 같은 그래프로 dedup(`m_CutRoots/m_CutChildren`)과 nested(`m_NestedCuts`) 두 집합을 `MAANCH`로 남긴다. 게시·거절 동작 변경 없음.
- CPU 검증: root anchor 성분 0·1 중 A=0이고 loop 자식 쪽=1인 경우 1이 독립으로 남는 회귀 검사와, 자식 subtree anchor가 없어도 loop 기반 B는 유지되는 검사를 추가했다. 이번 수정본의 컴파일·실행 결과는 아래 기록 참조.
- 검증(2026-12-01, 현재 수정본): 지정 명령 `MSBuild ModelViewer.slnx /m /p:Configuration=Release /p:Platform=Windows` exit 0(164.0초, Debug 빌드는 수행하지 않음). CPU 4종 PASS(AnchorClassify, PostCutGraph, CrossingComponents 257, SkeletalPatch 192). `-debug 1` 회귀 8/8 PASS(40.2초, exit 0·FAIL 0). 일반 `Run-CutVariety.ps1 -Set All -ExtraArgs "-cap-loop-local-cross 1 -ma-comp-extract 1"`: 33사례/43요청 PASS 31 / REJECTED 12 / CRASH 0, 658.0초, CA-4a 수정본 대비 class·reason·outcome diff 0, 로그 D3D12 ERROR/CORRUPTION 0. 산출물은 `%TEMP%\CA4b-Verify-<타임스탬프>`(CPU/, regressions.csv, Variety/, Anywhere/)에 보존했다.
- MAANCH 비용(variety 로그, ms, 분류 호출 p50/max): CesiumMan 38회 0.048/0.17, Xbot 36회 0.324/0.528. 캐시 1회 생성은 CesiumMan 16회 0.186/0.558, Xbot 15회 1.18/2.496. valid=0은 74회 중 0회.
- 셀 03(`Run-CutAnywhere.ps1 -ExtraArgs "-ma-loop-diag 1 -cap-loop-local-cross 1 -ma-comp-extract 1"`, 2사례 PASS): CesiumMan dedup은 comps 4·A=3·B=[]·독립 3개(성분 0·1·2)·notSeparated=[P3](enclosed P3:1/0, legacyNotSeparated P3 100%), nested는 B=[P7:1,P10:2]·독립 [0]·notSeparated=[P3]이다. Xbot dedup은 comps 100·A=48·B=[P5:4]·독립 98(legacyB=P5:49), nested는 B=[P5:4,P13:56,P37:75]·독립 96(legacyB 5개)·notSeparated 없음, rootFallback=3이다. variety 전체 valid 호출 중 Xbot은 36/36이 분리됐고 CesiumMan은 38회 중 notSeparated 12회·B 빈 경우 10회다. 모두 진단이며 게시·거절은 변하지 않았다.
- 한계: 겹친 shell의 여러 성분을 한 P가 소유할 수 있다. 실제 ragdoll 몸체 귀속·게시 변경은 CA-4c 이후 범위다.
- 단계 크기 예외: CA-4b는 진단과 CPU 테스트를 함께 포함해 기존 약 760줄 규모의 예외를 유지하며, 이번 수정은 리뷰 지적 범위로 한정한다.
- 리뷰 수정 CPU 검증(2026-12-01): 파일 헤더의 cl 명령(C++14, /utf-8 /W4 /O2)으로 컴파일·실행 exit 0, AnchorClassifyTests PASS. 산출물은 %TEMP%\CA4b-ReviewFix-20261201-093415에 보존했다. 새 파일 3개 BOM(EF BB BF) 확인. MSBuild·앱 실행은 수행하지 않았다.

## CA-4c1 입력 승격 (2026-12-01)

- 빌드: `MSBuild ModelViewer.slnx /m /p:Configuration=Release /p:Platform=Windows` exit 0(81.2초, Debug 미수행).
- CPU: AnchorClassifyTests PASS, PostCutGraphTests PASS(파일 헤더 cl 명령, exe/obj 삭제).
- 회귀: `-debug 1` 8/8 PASS(옵션 꺼짐).
- variety(`-cap-loop-local-cross 1 -ma-comp-extract 1 -ma-comp-owner 1`): 33사례/43요청 PASS 31 / REJECTED 12 / CRASH 0, CA-4b 결과와 class·outcome·reason diff 0, D3D12 ERROR/CORRUPTION 로그 0.
- `MAOWN stored` 37회 전부 valid=1 fallback=none, valid=0 0회.
- 셀 03(`-ma-loop-diag 1 -cap-loop-local-cross 1 -ma-comp-extract 1 -ma-comp-owner 1`, 2사례 PASS):
  - CesiumMan: `MAOWN stored valid=1 fallback=none comps=4 A=3 dedupB=0 nestedB=2 indep=3 notSeparated=[P3]` / `MAOWN why P=3 loops=[0:0:3] rootAnchorComps=[0,3]`
  - Xbot: `MAOWN stored valid=1 fallback=none comps=100 A=48 dedupB=1 nestedB=3 indep=98 notSeparated=[]`
- `-ma-comp-owner 1`만 켠 실행(`-ma-comp-extract` 없음): 실행당 `MAOWN ignored reason=comp-extract-off` 정확히 1줄(CesiumMan·Xbot 각 1).
- 산출물: %TEMP%\CA4c1-Verify-20261201-103844.

## CA-4c2 소유권 순수 함수 (2026-12-01)

- 빌드: `MSBuild ModelViewer.slnx /m /p:Configuration=Release /p:Platform=Windows` 오류 0(39.5초, 경고 17), Debug 미수행.
- CPU: ComponentOwnershipTests·AnchorClassifyTests·PostCutGraphTests 모두 PASS(파일 헤더 cl 명령, exe/obj 삭제).
- 회귀: `-debug 1` 8/8 PASS(옵션 꺼짐).
- variety(`-cap-loop-local-cross 1 -ma-comp-extract 1 -ma-comp-owner 1`): 43요청 PASS 31 / REJECTED 12 / CRASH 0, CA-4c1 결과와 앞 8열(id~reason) diff 0, D3D12 ERROR 로그 0. `MAOWN stored` 37줄 전부 valid=1, valid=0은 0줄.
- 셀 03(진단 끔, 두 모델) PASS. `-ma-loop-diag 1` 추가 시 CA-4c1과 같은 MAOWN 줄:
  - CesiumMan: `MAOWN stored valid=1 fallback=none comps=4 A=3 dedupB=0 nestedB=2 indep=3 notSeparated=[P3]` / `MAOWN why P=3 loops=[0:0:3] rootAnchorComps=[0,3]`
  - Xbot: `MAOWN stored valid=1 fallback=none comps=100 A=48 dedupB=1 nestedB=3 indep=98 notSeparated=[]`
- 순수 함수(ComponentOwnership)는 아직 게시 경로에서 호출되지 않아 동작 변화 없음. 저장 경로 수정은 SkeletalPatchCopy.cpp.
- 산출물: %TEMP%\CA4c2-Verify-20261201-111355.

## CA-4c3 소유권 계획 소비 (2026-12-01, 미커밋, base bf544aae)

- `PrepareOwnership`이 저장 graph·dedup/nested anchor 입력을 합쳐 `ComponentOwnership::Build`를 한 번 호출하고 두 변환 helper로 CPU 업로드 표를 만든다. 정상 비-P loop도 양쪽을 유지한다.
- `OnCutResult`의 owner 성공 분기는 Relabel/Diagnose를 건너뛰며 `ClassifyCutBodies`는 GPU island override 대신 CPU 표를 업로드한다. body 슬롯은 기존 dedup 수를 유지한다.
- dedup P 제거는 `notSeparated`가 아니라 nested→dedup 병합 뒤 `ComponentBody`의 body i+1이 비었는지로 결정한다(`RemovedDedupP`). nested가 주장한 성분이 있으면 dedup P를 유지한다.
- 일부 P만 제거될 때는 기존 제출 함수에 분산된 snapshot·애니메이션 추종·길이표·부착 상태를 약 120줄 내 재생성하기 어려워, 표·break·detach 변경 전에 `MAOWN fallback=partial-removal`으로 off 경로에 돌린다. body 슬롯과 모든 P별 상태는 원래 전체 집합 그대로 유지한다. X02(P49 loops=[])의 P49 제외 게시는 이번 수정에서 미지원이다.
- 모든 P가 제거되면 기존 `P=0 pending` 거절을 유지한다. 매핑 실패도 표와 break 변경 없이 기존 경로로 돌아가며 `MAOWN fallback=`을 Quiet에서도 한 줄 기록한다.
- 리뷰 수정 CPU 재검증: nested P9가 성분을 가진 P7 유지·loop 없는 P49만 제거·전체 제거를 추가 검사했다. ComponentOwnershipTests·AnchorClassifyTests·PostCutGraphTests 모두 PASS(exit 0). 산출물은 저장소 밖 `%TEMP%\CA4c3ReviewCPU`에 보관했다.
- CPU: 파일 헤더 cl 명령(`/std:c++14 /utf-8 /W4 /O2`)으로 ComponentOwnershipTests·AnchorClassifyTests·PostCutGraphTests 모두 PASS. 산출물은 저장소 밖 `%TEMP%\CA4c3CPU`에 보관했다. cl 환경 초기화의 vswhere 탐색 경고는 있었으나 컴파일과 실행은 모두 exit 0이다.
- 실행 검증(Release 빌드 exit 0, 결과 `%TEMP%\CA4c3b-Verify-20261201-115846`): CPU 3종 PASS. owner off 회귀 `-debug 1` 8/8 PASS(FAIL·D3D12 ERROR 0). 조건 7 단일 수평 A(Xbot RightUpLeg)·B(CesiumMan leg_joint_R_1) 신규 vs `CA2-Review-Fixes\BaselineExe`: 4회 exit 0, 선택·MI·게시 정규화 diff 0(16/16, 15/15).
- owner on variety All(`-cap-loop-local-cross 1 -ma-comp-extract 1 -ma-comp-owner 1`): 33사례/43요청 PASS 33·REJECTED 10·CRASH 0, D3D12 ERROR 0. 요청별 결과·사유는 직전 CA4c3 검증과 동일. CA-4c2 대비 X02·X03은 IslandConflict 거절에서 Published로 바뀌었고 Cesium-V4는 Missing에서 `P=0 pending`으로 바뀌었다.
- `MAOWN fallback=` 전체 1건: X02의 `partial-removal`(P49, loops=[]). 이 경로는 off 경로로 돌렸고 이후 요청은 계획 소비로 Published였다. X03은 폴백 없음.
- 셀 03(`-ma-loop-diag 1`, owner on): CesiumMan·Xbot 모두 Published, 폴백 없음. CesiumMan `notSeparated=[P3]` → plan `bodies=2 loops=3 nestedMap=[7:3,10:3]`; Xbot plan `bodies=2 loops=5`.

## CA-4c4 통합 검증 (2026-12-01)

- 대상: CA-4c1 `34e50775`, CA-4c2 `bf544aae`, CA-4c3 `4442b20a`, CA-4c3b `0439b552`, CA-4c3c `2f793d00`. Release 빌드 exit 0.
- off(옵션 없음): 회귀 `-debug 1` 8/8 PASS, 조건 7 단일 수평 A·B 신규 vs `CA2-Review-Fixes\BaselineExe` diff 0, Static `-cut 1` 값은 baseline과 동일.
- on(`-cap-loop-local-cross 1 -ma-comp-extract 1 -ma-comp-owner 1`): variety All 33사례/43요청 PASS 33·REJECTED 10·CRASH 0, Vertical 10사례/12요청 PASS 10·REJECTED 2·CRASH 0. X02는 부분 제거(P49, loops=[]) 뒤 Missing 재시도로 attempt 1 Published. 셀 03은 Xbot·CesiumMan 모두 Published, CesiumMan plan `bodies=2 loops=3 nestedMap=[7:3,10:3]`(척추 B 있음), Xbot plan `bodies=2 loops=5`.
- CA-4c3c 재검증(결과 `%TEMP%\CA4c3c-Verify-20261201-125354`): off 회귀 8/8 PASS. CesiumMan 양 허벅지 owner on, `-skeletal-multi-missing 1`: MAREJ attempt 0 Missing retry=1, attempt 1 Missing final, `MAHUD reason=Missing (after retry)`, 주입 정리 PASS. `-skeletal-multi-missing 2`: attempt 0만 주입, attempt 1 Published(`MAHUD cleared`). 러너 class는 CesiumMan 10에 옛 기대(uncapped 거절)가 남아 FAIL로 표시되나 의도한 결과다. owner off는 이전 InjOff와 같다(1: Missing 최종 거절, 2: uncapped 10 거절).
- owner on variety 재측정은 이전 실행과 요청별 결과·사유 diff 0. MALOOP 문자열의 loop 번호 순서는 실행마다 달라 비교에서 제외했고, 한 실행에서 Xbot-V3 두 번째 요청의 loop seg 값이 다르게 나왔으나 재실행에서는 이전과 일치했다(실행 간 변동).
- 제약: Xbot 양 허벅지 주입 사례(09·10)는 기존 `MI4h1 transformed selection mismatch` 예외로 주입 이전에 거절되어 검증에 쓸 수 없다(CA-4c와 무관한 기존 문제).
- 독립 성분은 A로 임시 처리한다. nested body 소유는 [CutAnyDirectionNested.md](CutAnyDirectionNested.md)에서 다룬다.
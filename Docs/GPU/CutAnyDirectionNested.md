상태: 진행 중 — CA-4d1·CA-4d2·CA-4e1·CA-4e2·CA-4e3·CA-4e4a 완료, CA-4e4b nested break·detach·게시 연결 구현(이 커밋), CPU D/R PASS; 빌드·런타임 검증은 호출자 몫이라 미완료

# CA-4d/4e 중첩 P 분리 결정

상위: [CutAnyDirection.md](CutAnyDirection.md) D7, [CutAnyDirectionOwnership.md](CutAnyDirectionOwnership.md)(CA-4c). 조사: Codex 읽기 전용 메모(2026-12-01, `PrepareBreak`·`BuildCutBodyGroups`·`RequestBody`·`DetachRecord` 경로).

## 목표

셀 03(척추+양팔 가로 절단)에서 두 모델 모두 A + 척추 + 왼팔 + 오른팔 4조각, incoming break 3개, 팔이 척추와 독립으로 움직인다. CA-4c는 nested P 성분을 dedup 조상 body에 합치는 임시 규칙이었다.

## 결정

- 범위 제한: 중첩 P는 `-ma-comp-owner`가 유효할 때만 연다. owner off·Static·단일 절단 경로는 지금 계약 그대로다(공용 함수는 nested 입력이 없으면 기존 결과와 같아야 한다).
- body 계획: A=0, 분리되는 P마다 body 하나. 순서는 MASEL `nested=` 집합의 기존 순서(결정적)이다. `m_BodySides` 대신 body별 `ChildSide`를 둔다. triangle-side·loop-side 표, snapshot, attachment, piece ID, break, detach 입력이 모두 이 순서를 쓴다.
- 상태 생성 시점: `RequestBody`에서 owner가 유효하면 dedup 대신 nested 집합으로 groups·snapshot·길이표를 만든다(요청 시점 pose). 절단 결과 계획에서 일부 P가 빠지면 CA-4c3b의 Missing 재시도로 그 P를 제외하고 다시 요청한다. 그래서 상태와 최종 집합이 항상 같다(사후 재매핑 없음).
- 물리 분리 계약: 같은 배치의 다른 요청이 Remove하는 constraint를 경계로 각 P의 subtree를 자른다. 조상 P의 subtree는 자손 P의 incoming constraint에서 멈추고, 그 constraint는 어느 Enable에도 넣지 않는다. 같은 배치에서 Remove되는 경계는 외부 pin 검사에서 허용한다. 중복 Remove, Enable 교집합, body 중복 배정, 진짜 외부 pin은 계속 거절한다. 전부 준비·검증한 뒤 commit하며, 준비가 하나라도 실패하면 아무것도 commit하지 않는다. Remove∩Enable·중복 Enable은 구조상 생기지 않으며 방어 검사로만 남긴다.
- groups·Frozen: `BuildCutBodyGroups`는 각 node를 가장 가까운 선택 P에 배정한다. 척추 body는 팔 joints를 Frozen으로, 팔 body는 자기 joints만 live로 둔다. 중복 root·순환·범위 검증은 유지한다.
- 길이 보정: `m_RemainLengthTables`는 지금처럼 A만 채운다. 척추 body의 팔 경계 보정은 1차 범위 밖이며 Evidence에 한계로 남긴다.
- detach history: P마다 record 하나(RootNode=P 자식, 요청 snapshot 공유)를 남긴다. 적용 결과는 순서와 무관해야 한다(조상·자손 record를 어떤 순서로 적용해도 같은 Frozen).
- CA-4e3 적용 보완(Opus 결정): attachment가 RootNode subtree 안이거나 해당 record의 P와 같으면 적용하지 않는다. 나머지는 subtree의 미고정 joint만 Frozen에 더한다. 기존 dedup record는 추가 P 제외 없이 종전 subtree 규칙을 유지한다.
- 독립 성분은 계속 A에 둔다(CA-4f).

## 단계 (각 약 300줄; Codex 구현 → 별도 Codex 리뷰 → Release 검증 → 로컬 커밋)

| 단계 | 내용 | 검증 |
| --- | --- | --- |
| CA-4d1 | 완료: `BuildBoundaryBreakPlan` + `BoundaryBreakTests` | 조상·자손, 형제, 이미 끊긴 경계, 외부 pin, 중복 Remove, Remove∩Enable=∅, body 1회 배정 |
| CA-4d2 | 구현·리뷰 보완(미커밋): nested 연결·world 배치 경계 검증 | `SkeletalBreakTests` 조상·자손·외부 pin 우회 거절, 기존 단일·형제 결과 동일; 런타임 회귀 8/8 미실행 |
| CA-4e1 | `BuildCutBodyGroups` nearest-P 배정 | `SkeletalPatchTests` nested 기대 갱신, 깊이 3·입력 순서·중복·순환 |
| CA-4e2 | 구현(미커밋): owner on·집합 차이가 있을 때 `RequestBody`의 별도 nested 계획·`ChildSide`·요청 pose 상태 생성, 기존 dedup 소비 유지 | CPU Debug/Release 각각 309/309 PASS; GPU·런타임 미실행 |
| CA-4e3 | 완료: P별 자식 root record 생성 함수(게시 미연결)와 자기 P 제외·순서 무관 적용 | CPU Debug/Release 각각 654 PASS: 6순열·반복·재절단·다른 owner·SourceFrozen·dedup 동등; Release 회귀 8/8, CutAnywhere on·off SKINSTALE 0·07/08 유지; 리뷰 should 2(빌더·실제 재절단 테스트 부재)는 CA-4e4 런타임(셀 03·07/08)으로 확인 |
| CA-4e4 | 통합(4e4a·4e4b로 분할): 소유권 body 확장 → nested break 요청 → `ConsumeMultiBreak` 게시 | 아래 완료 조건 |
| CA-4e4a | 구현·리뷰 반영(이 커밋): `-ma-nested 1` 소유권 body 확장·요청 pose 상태 소비, 압축 성공 뒤 안전 거절·계획 실패 사유 상시 기록 | CPU D/R PASS; Release 빌드 접근 거부. 기존 exe 회귀 8/8·CutAnywhere on/nested/off CRASH 0, 셀 03 두 모델 bodies=4·안전 거절; 현 소스 런타임·장면 전후 직접 비교 미완료 |
| CA-4e4b | 구현(이 커밋): nested break requests + nested detach records + `ConsumeMultiBreak` publish | CPU 4종 D/R PASS; 아래 완료 조건 및 셀 03·07/08·강제 실패·stale은 런타임 미실행 |

## 완료 조건

- 셀 03 두 모델: 게시, 조각 4, constraint·topology 감소 3, maskCalls=1, SKINSTALE 0.
- owner off: 회귀 8/8, 조건 7 diff 0, Static 값 동일.
- owner on variety All: CRASH 0, 거절 10 이하, 새 거절 종류 없음, D3D12 오류 0.
- 강제 실패·stale 주입 시 장면 불변(기존 multi-fail/stale 시험).

## CA-4d1 구현 근거

- `Scene/BoundaryBreakPlan.*`의 `BuildBoundaryBreakPlan`은 물리 body에 대응하는 joint 부모 index(root=UINT32_MAX), constraint 배열 index, 입력 P 순서만 사용한다. Scene·world handle·pose는 참조하지 않는다.
- `BoundaryBreakResult`는 실패 enum과 빈 Plans 또는 검증 완료된 전체 Plans를 반환한다. 이미 끊긴 비선택 경계는 건너가지 않고, 끊긴 incoming을 선택하면 AlreadyBroken으로 거절한다.
- Enable·Bodies는 기존 `PrepareBreak`의 constraint 배열 순서 BFS를 유지한다. 모든 Remove를 먼저 모아 nested 경계와 pin 검사에 함께 적용한다.
- CA-4d1 시점에는 엔진 미연결이었다. CA-4d2에서 아래와 같이 연결했다.

## CA-4d2 구현 근거

- `BreakConstraints`는 살아 있는 조상·자손 요청이 있는 owner에만 `BuildBoundaryBreakPlan`을 적용한다. 단일·형제는 기존 `PrepareBreak` BFS와 빈 배치 경계를 사용한다.
- 중첩 준비는 순수 계획의 Bodies·Enable을 runtime handle로 변환한 뒤 `PrepareConstraintBreaks`로 함께 검증한다. world가 같은 배치의 실제 Remove 수명·중복을 확인해 pin 제외 집합을 만들며, BatchRemoves의 모든 항목도 이 집합에 있어야 한다. 단일 `PrepareConstraintBreak`·`ApplyConstraintBreak`는 비어 있지 않은 BatchRemoves를 거절한다. Remove∩Enable은 계속 거절한다.
- `BreaksConflict`의 중복 Remove·Enable·body 검사는 유지한다. 모든 준비·게시 직전 검사를 통과한 뒤에만 기존 `CommitPrepared`로 게시한다.
- `SkeletalBreakTests`: 단일·형제의 순수 계획과 엔진 준비 결과 직접 대조, 두 입력 순서의 중첩 분할·내부 Enable·stale·준비 실패·외부 pin·속도 상속·개별 impulse·제거 수·반복 무변경을 검사한다.
- 리뷰 보완: 제거하지 않는 pin 목록·단일 API 배치 목록·다른 world의 충돌/미존재 handle 거절을 추가했다. `CaptureBreakSnapshot`은 중첩 fixture의 5 body 운동 방식·sensor·선/각속도·위치·회전과 4 joint enable을 모두 비교한다.
- 2026-12-01 CPU Debug/Release: SkeletalBreakTests 각각 1085/1085 PASS(리뷰 보완 후 재실행), BoundaryBreakTests 각각 71 PASS. 산출물은 `%TEMP%/CA4d2-review-fix/{Debug,Release}`에만 둔다. 테스트 헤더에 Physics.props의 JPH_DEBUG_RENDERER 정의를 반영했다.
- MSBuild·런타임 회귀 8종은 이번 작업에서 실행하지 않았다. `SkeletalPatchCopy` 호출자는 변경하지 않았으며 nested 요청 발행은 CA-4e4 범위다.

## CA-4e2 구현 근거

- `BuildNestedBodyPlan`은 유효 owner와 집합 차이를 검사하고 MASEL 순서의 A=0 + P별 body, body별 반공간, `BuildCutBodyGroups(..., true)` 결과를 만든다. 같은 집합·단일·형제·owner off는 빈 별도 계획이다.
- `SelectMultiCut`은 집합 차이가 있을 때만 기존 nested 교차 snapshot을 이동해 보존한다. `RequestBody`는 요청 pose에서 `m_NestedPlan`의 attachment·piece ID·skin snapshot·Frozen·AnimFollow·palette error 배열을 body 수에 맞춘다. 길이표와 section 폴백은 A만 채운다.
- `NestedBodies`는 별도 계획의 몸체 수가 nested 기준임을 표시한다. `-ma-loop-diag`에서 `MANEST plan bodies=... roots=[P..] childSides=[..] frozen=[body:count..]`를 남긴다. 다음 요청·Reset·최종 거절에서 별도 계획을 지운다.
- 기존 dedup 상태, `ComponentOwnership`의 NestedToDedup, break 요청, `PrepareMultiBodies`·`PrepareMultiPublication`·게시 경로는 변경하지 않았다. 별도 계획은 CA-4e4 전까지 소비하지 않으며 준비 실패는 기존 요청의 결과를 바꾸지 않는다.
- `SkeletalPatchTests` CPU Debug/Release 각각 309/309 PASS. 헤더의 cl 명령으로 실행했으며 산출물은 `%TEMP%/CA4e2/{Debug,Release}`에만 둔다. owner off·집합 동일·중첩 순서·반공간·Frozen·중복·순환·범위를 검사한다. 실제 skin snapshot·AnimFollow·MANEST 로그의 GPU 실행 검증은 미실행이다.
- 한계: A 이외 길이표는 비어 있다. 척추 body의 팔 경계 보정, nested break·소유권 확장·게시는 후속 단계다. MSBuild 및 런타임 회귀는 실행하지 않았다.

## CA-4e3 구현 근거

- `SelectDetachJointSlots`는 owner/model 일치, SourceFrozen, attachment의 subtree 소속 및 자기 P 제외를 순수 입력으로 판정한다. 기존 Frozen 슬롯은 반환하지 않으므로 기존 snapshot 값은 보존하며, 각 기록의 적용은 Frozen 집합에 슬롯을 더하기만 한다.
- `ApplyDetachRecord`는 이 helper의 슬롯만 같은 요청 pose로 변환한다. 척추 P5는 자기 기록을 건너뛰고 P13·P37의 자식 subtree만 고정한다. A는 세 subtree를 모두 고정한다. `ApplyRecutDetachHistory`도 같은 적용 함수를 사용한다.
- `RequestBody`는 `m_NestedPlan.DetachRoots`에 교차 snapshot의 자식을 P 순서대로 저장한다. `BuildNestedDetachRecords`는 P별 자식 RootNode와 OwnP를 지정하고 동일한 `m_PendingDetach` 요청 snapshot 값들을 복사한다(기존 값 소유 구조 유지). 생성 함수는 아직 호출하지 않으며 `PublishDetachRecord`의 dedup 게시·순서·소비 동작은 변경하지 않았다. dedup의 OwnP 기본값은 무효이며 기존 진단 바이트열도 유지한다.
- 기존 등록 파일인 `SegmentJointSelection.h`와 `Scene/tests/SkeletalPatchTests.cpp`를 확장했다. 신규 파일은 없으므로 vcxproj/filters 등록 추가는 없다. 추가 코드는 C++14 문법이다.
- 테스트 헤더의 cl 명령으로 CPU Debug/Release 각각 654 PASS. 산출물은 `%TEMP%/CA4e3/{Debug,Release}`에만 둔다. 6순열에서 A·척추·양팔·subtree 내부 부착, 반복 무변경, 재절단의 이력 따라잡기·기존 값 보존, 다른 owner/model 제외, SourceFrozen, 기존 dedup 슬롯 선택 동등을 검사한다.
- 한계: 실제 게시·GPU 팔레트·SKINSTALE 진단과 런타임은 미실행이다. nested record 소비 전환과 통합 검증은 CA-4e4 범위다. MSBuild와 커밋은 실행하지 않았다.

## CA-4e4a 구현 근거

- `EnableComponentOwnership`은 `-ma-nested 1`(기본 0)을 유효한 `-ma-comp-owner`에만 종속시킨다. owner가 무효하면 `MANEST ignored reason=comp-owner-off`를 실행당 한 번 남긴다. 기본 0은 기존 dedup 소유권·상태·게시 경로를 유지한다.
- `ComponentOwnership::Build`의 선택적 `Input::BodyP`는 `m_NestedPlan.Bodies.Roots` 순서의 P마다 body i+1을 지정한다(A=0). 가장 깊은 P 우선·A 보호·독립 성분 A 규칙은 유지한다. `RemovedDedupP`는 빈 nested body의 P도 포함하며 부분 제거는 기존 Missing 제외·1회 재시도로 보낸다.
- `PrepareOwnership`은 nested body 수로 triangle-side·loop-side 표 범위를 검증한 뒤 ChildSide·attachment·piece ID·skin snapshot·palette error·remain-length 배열을 요청 pose 계획의 값으로 함께 전환한다. 길이표는 A만 채운 기존 계획을 그대로 쓴다.
- `FinishCutResult`는 분류·비동기 압축 성공 후 `MANEST bodies=<n> tris=[b:count..]`를 남기고 `nested publish pending`으로 공통 무변경 거절한다. 압축 실패도 공통 거절하며 기존 side 게시로 폴백하지 않는다. 두 MANEST 결과 로그는 Quiet에서도 보존한다. 다음 요청·Reset·거절에서 활성 표시와 계획을 지운다.
- `m_MultiBreaks`·detach record·`PrepareMultiBodies`·`PrepareMultiPublication`·`ConsumeMultiBreak` 게시 연결은 변경하지 않았다. CA-4e4b에서 nested 입력으로 전환한다.
- CPU 테스트는 척추+양팔 4 bodies, 명시 순서·후보 순서 독립, deepest-P, A 보호, 독립 성분 A, 양쪽 표, 팔·척추 부분 제거, 잘못된 body 입력, 기본 dedup 복귀를 검사한다. 헤더의 cl 명령으로 ComponentOwnershipTests와 SkeletalPatchTests(654 checks)를 Debug/Release 각각 통과했다. 산출물·로그는 `%TEMP%/CA4e4a/`에만 둔다. 두 테스트 빌드·실행 합계는 Debug 약 6초, Release 약 14초였다.
- 리뷰 반영(이 커밋): `ClearNestedPlan`은 유효한 `-ma-nested 1` 요청의 미완성 계획을 폐기할 때 `MANEST fallback reason=...`을 diag와 Quiet에 관계없이 기록한다. `PatchLog`의 Quiet 허용 목록에 같은 접두사를 추가했다. nested 0의 기존 진단 조건·출력은 유지한다.
- 2026-12-01 재검증: 헤더 cl 명령으로 ComponentOwnershipTests·SkeletalPatchTests를 Debug/Release 모두 통과했다(SkeletalPatchTests 각각 654 checks). 두 테스트 빌드·실행 합계 Debug 10.3초, Release 16.6초. 산출물·러너·로그는 `%TEMP%/CA4e4a-Verify/`에 둔다.
- 요청한 MSBuild Release 명령은 1회 실행했고 52.7초 뒤 실패했다. MeshCutting/Model의 `.lastbuildstate`와 Jolt CMake 캐시 쓰기가 접근 거부됐다. exe는 2026-12-01 16:40:18 파일 그대로이므로 아래 결과는 기존 exe에 한정하며 이번 로그 수정의 실행 검증으로 간주하지 않는다. 커밋은 하지 않았다.
- 기존 Release exe 회귀 8종은 작업 디렉터리 `MiniEngine/ModelViewer`에서 각 120초 제한으로 실행해 8/8 PASS(모두 exit=0·대문자 FAIL 없음·timeout 없음, 사례당 8.9~15.5초). 러너는 Run-CutAnywhere와 같은 `%TEMP%/SP6-SkeletalPatchChecks.log`의 실행별 추가 바이트 구간만 복사한다.

| 기존 exe CutAnywhere | PASS | REJECTED | FAIL | EXPECTED-REJECT | CRASH | 기준 대비 차이 |
| --- | --- | --- | --- | --- | --- | --- |
| owner on | 14 | 4 | 2 | 1 | 0 | CA-4c3d 합계 일치, CesiumMan 03 게시 |
| owner on + nested | 8 | 10 | 2 | 1 | 0 | 두 모델 03 안전 거절; 그 외 Xbot 02·04·06, CesiumMan 02가 새로 `nested publish pending` 거절 |
| owner off | 12 | 6 | 2 | 1 | 0 | CesiumMan 03 재시도 후 uncapped 13, 07·08 각 3요청 uncapped 거절 유지 |

- 세 행렬의 FAIL 2건은 모두 기존 Xbot 09/10의 `MI4h1 transformed selection mismatch`; 검사된 SKINSTALE>0은 0, published-unchecked는 0이다. patch 로그의 D3D12 ERROR/CORRUPTION·DXGI_ERROR_DEVICE 패턴은 0이나 전체 디버그 계층 출력은 수집하지 않았다. 원시 로그·요청별 CSV는 `owner-on/`, `owner-nested/`, `owner-off/`에 있다.
- nested 셀 03: Xbot `MANEST bodies=4 tris=[0:2914 1:98 2:82 3:84]`, CesiumMan `MANEST bodies=4 tris=[0:206 1:345 2:46 3:50]`. 둘 다 `cut=0 outcome=rejected reason="nested publish pending"`이며 게시 로그가 없다. 소스의 `FinishCutResult` → `RejectCutResult`는 break·mask 게시 전에 숨긴 준비물을 폐기한다. 장면 전체의 전후 상태를 직접 비교하는 런타임 로그는 없어 실제 불변성 검증은 미완료로 남긴다.
- 장치 레지스트리에서 NVIDIA GeForce MX450(32.0.15.9186), Intel Iris Xe(27.20.100.9415)를 확인했다. 실제 선택 어댑터는 이번 patch 로그에 없어 확정하지 않았다.
- 남은 검증: 빌드 쓰기 권한을 해결한 뒤 현 소스의 Release 빌드·런타임, diag off/Quiet의 계획 실패 주입과 장면 전후 직접 비교. 척추 body의 팔 경계 길이 보정과 실제 nested 분리·게시는 후속 범위다.

## CA-4e4b 구현 근거

- `RequestBody`는 nested 계획 성공 뒤 `Bodies.Roots` 순서로 `FindIncomingJoint`를 호출해 P별 `BreakRequest`를 `NestedRequestPlan::Breaks`에 준비한다. owner·rig/topology 세대는 요청 시점 `m_Break` 값을 유지한다. incoming이 Ok가 아니거나 P가 2개 미만이면 `MANEST break-prep failed`/`MANEST rejected` 로그 뒤 `FinishRejectedRequest`로 거절하며 dedup으로 줄이지 않는다.
- `PrepareOwnership` nested 성공 분기가 body 상태와 함께 `m_MultiBreaks`를 교환하고 `m_MultiPrepare=true`로 전환한다(dedup 하나였던 요청 포함). dedup P용 `m_PendingDetachRoots`는 비운다. 개수 불일치·body 3개 미만은 `nested-state-count-mismatch` 폴백이다.
- `FinishCutResult`는 `MANEST bodies=` 로그 뒤 `nested publish pending` 거절을 제거하고 기존 `PrepareMultiBodies`→`PrepareMultiPublication`→`QueueBreaks` 한 배치 경로를 쓴다. 큐 제출 전에 `BuildNestedDetachRecords()` 후보를 `m_NestedDetach`에 만들고 P 수와 다르면 제출하지 않고 거절한다.
- `PublishDetachRecord`는 `ConsumeMultiBreak`가 전체 Applied일 때만 `m_NestedDetach`(RootNode=선택 자식, OwnP=P)를 이력에 넣고 `ApplyDetachRecord`로 소비한다. `ClearNestedPlan`이 후보도 비우므로 거절·Reset·다음 요청에서 정리되고 게시 이력은 보존된다. 성공 게시 끝에서도 `ClearNestedPlan()`을 호출한다.
- `-ma-nested 0`·owner off·dedup 게시는 코드 경로가 같다. CPU 테스트 소스는 변경하지 않았고 헤더의 cl 명령으로 ComponentOwnershipTests·SkeletalPatchTests(654)·BoundaryBreakTests(71)·SkeletalBreakTests(1085)를 Debug/Release 모두 통과했다. 산출물은 `%TEMP%/CA4e4b/`. MSBuild·런타임은 미실행이다.

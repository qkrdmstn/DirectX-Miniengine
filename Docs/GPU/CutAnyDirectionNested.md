상태: 진행 중 — CA-4d1·CA-4d2·CA-4e1·CA-4e2·CA-4e3 완료, 다음 CA-4e4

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
| CA-4e4 | 통합: 소유권 body 확장 → nested break 요청 → `ConsumeMultiBreak` 게시 | 아래 완료 조건 |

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

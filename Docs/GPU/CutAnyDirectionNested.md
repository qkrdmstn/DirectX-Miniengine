상태: 진행 중 — CA-4d1 순수 경계 계획 구현(이 커밋, 리뷰 반영, CPU 71 PASS, 2026-12-01); CA-4d2~4e4 미구현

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
- 독립 성분은 계속 A에 둔다(CA-4f).

## 단계 (각 약 300줄; Codex 구현 → 별도 Codex 리뷰 → Release 검증 → 로컬 커밋)

| 단계 | 내용 | 검증 |
| --- | --- | --- |
| CA-4d1 | 완료: `BuildBoundaryBreakPlan` + `BoundaryBreakTests` | 조상·자손, 형제, 이미 끊긴 경계, 외부 pin, 중복 Remove, Remove∩Enable=∅, body 1회 배정 |
| CA-4d2 | `PrepareBreak`·`BreaksConflict`·`BreakConstraints` 연결(nested 배치일 때만) | `SkeletalBreakTests` 조상·자손 기대 갱신, 기존 단일·형제 결과 동일, 회귀 8/8 |
| CA-4e1 | `BuildCutBodyGroups` nearest-P 배정 | `SkeletalPatchTests` nested 기대 갱신, 깊이 3·입력 순서·중복·순환 |
| CA-4e2 | owner on일 때 `RequestBody`가 nested 집합으로 상태 생성, body 계획·`ChildSide` | 단일·형제 결과 동일, snapshot·Frozen 일치 |
| CA-4e3 | P별 detach record와 순서 무관 적용 | 적용 순서·반복·재절단·다른 owner 불변·SKINSTALE |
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
- 엔진의 `PrepareBreak`·`BreaksConflict`·`BreakConstraints`와 world Remove/Enable·pin 검사는 그대로다. adapter·commit 연결은 CA-4d2 범위다.

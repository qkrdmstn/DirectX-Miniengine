상태: 진행 중 — CA-4b 완료(anchor 분류 진단, base `94e11564`, 2026-12-01); CA-4c 완료(CutAnyDirectionOwnership.md, 2f793d00, 2026-12-01); CA-4a·CA-6a·CA-3a2b 완료, 근거는 Evidence 참조; CA-7b 기본값 전환(2026-12-02, 검증 중)

# 어떤 방향의 절단도 게시하기 (CA)

## 목표

"스켈레탈 메시를 스태틱 메시처럼 마음대로 자를 수 있도록 해봐 알겠지?"

- 판단 기준: Static 절단이 게시하는 평면(위치·방향·크기, 연속 절단 포함)은 스켈레탈에서도 게시한다. 관절 있는 조각은 ragdoll B, 관절 없는 조각은 독립 조각이다. Static과 결과가 다른 경우는 결함으로 단계에 넣는다.
- Static 동등성: Static은 교선이 사각형을 벗어나면 그 메시 절단 전체를 거절하고, uncapped여도 구멍 난 채 게시한다. D3의 사각형 기준(사각형 안 교차 성분 + 기존 패치와 겹치는 성분)은 Static 게시 경우를 모두 포함하므로 유지한다. 목표는 uncapped 0 게시이며, 잔존 사례는 D6의 미결 사항이다.
- 대상: 세로·길이 방향, 기울인 평면, CesiumMan 가슴·목·허벅지, 이미 잘린 조각을 다시 자르는 연속 절단.
- 사각형 안에서 평면이 지나간 곳은 모두 잘린다.
- 단면 loop를 가짜로 drop해 지나간 단면을 이어 붙이지 않는다.
- 상체 가로 절단(MA 행렬 03, 척추+양팔)에서 평면이 팔을 지나면 팔도 잘린다.
- MI 조상 중복 제거로 P가 척추 하나만 남아 팔이 통째로 상체를 따라가는 동작과 Xbot 03 게시의 팔 단면 loop drop은 잘못된 동작이다.
- 기반: [MA](MultiBoneCutAnywhere.md)(후보 선택·무변경 거절), [MI](MeshIslandMultiBoneCut.md)(격자 섬 판정), [AR](AttachedPatchRecut.md)(독립 Static 조각).

## 원인 (조사 메모 요약, Codex 2026-11-30)

| 거절 | 원인 | 근거 등급 |
| --- | --- | --- |
| uncapped (세로·몸통·목·허벅지) | 패치는 선택 P의 weight 영역만 복사한다(`PatchExtractCS`). 그런데 cutter는 사각형을 패치 전체로 넓혀 자른다(`SkeletalPatchCopy::Update`). 그래서 평면이 패치 경계를 지나는 곳에 열린 loop가 생긴다. | 패치 경계 수·로그는 근거, 선분별 인과는 추론 |
| 모델 차이 | 원본 메시는 두 모델 모두 닫힌 다양체다. 차이는 weight 분포에 따른 패치 경계 위치에서 온다. | 근거(GLB 검사) |
| Missing | loop가 열렸거나, bad=2(접촉) 판정이 CPU(`RelabelCapLoops`)와 GPU cap에서 다르거나, loop가 본 교차점을 품지 않는다. | 추론 |
| 연속 절단 | 생성 조각을 절단 입력에 합치는 경로가 없다. 단일 경로는 분리된 P를 다시 고르고(C10), rect 밖 leaf fallback은 손가락을 고른다(X11). | 근거 |
| X02(경계는 닫혔는데 uncapped) | posed 경계의 겹침·교차 또는 ear 실패로 보인다. | 추론, 진단 부족 |

## 결정

**D1. 진단을 먼저 보존한다.**
- 요청·시도마다 loop별 bad·cap 완료 여부, `failedEarSegments`, `badBoundaryMask`, 열린 경계 선분 수를 SP6 로그(MASTAT 계열)에 남긴다.
- 시험 세트 두 개(세로 10건, 다양한 절단 23건)를 `Tools/CutPerf/Run-CutVariety.ps1`로 저장소에 넣는다.

**D2. 선택 경로를 MASEL 결과 하나로 통일한다.**
- MASEL P는 교차 후보 집합이다. `SelectMultiCut`이 `SelectCrossingJoints`에 MA 전용 중첩 선택 옵션을 전달해 조상 중복 제거를 해제한다(D7). CA-2는 MASEL 진단까지 하고 게시를 보류한다.
- D4로 실제 분리·anchor 병합을 판정한 뒤 최종 몸체·break 집합을 확정한다.
- 중첩 P도 `BuildJointUnionMasks`의 P별 본 OR를 유지한다. 공유 weight·D3 추가 성분은 provenance당 1회 추출·제거한다. 추출 마스크는 D4 소유권이 아니다.
- MA 요청에서 P=0이면 단일 fallback 없이 `selected.NodeId`·incoming 검사를 건너뛰고 D3·D4 경로(관절 break 없음)로 처리한다. 평면이 메시에 닿지 않으면 "no crossing"으로 거절한다.
- P가 1개면 MASEL이 고른 P를 그대로 쓴다. 기존 `ForcedSingleP` 경로를 재사용하며, `SelectSegmentJoint`의 rect 밖 leaf fallback은 쓰지 않는다.
- `OnCutResult`의 단일 A/B 분기는 P≥1에서 유지한다.
- 임시 예외(CA-4에서 P=0 게시 경로가 열리면 재결정):
  - (a) P=0~1이고 Rig D5면 기존 Rig D5 뼈 절단을 쓴다(조건 7 유지). MASEL의 P=1 관절이 D5 뼈와 다르면 D5 뼈 절단이 이긴다.
  - (b) P=0인데 대상 관절이 AlreadyBroken이면 "P=0 pending" 대신 "Incoming not OK"로 거절한다.
  - (c) `rigQuery && rig.HasHits && rig.Owner == Invalid` 조기 return은 MA 요청에도 MASEL 전에 적용된다(baseline과 동일).

**D3. 패치를 교차 성분으로 닫는다.**
- 교차 판정 기준
  - 부호: `SkeletalPatchJob::Submit`과 같은 pose·section frame·world snapshot으로 전체 메시 정점의 평면 부호를 구한다.
  - 영점 규칙: `ClipTrianglesCS`와 같은 epsilon(1e-5)과 공면 소유 규칙을 쓴다.
  - 부호가 갈리는 삼각형(영점 꼭짓점 포함)을 교차 삼각형으로 본다.
- 연결은 welded-edge 인접성으로 판정한다.
  - 로드 때 rest 위치가 같은 정점을 용접한 변 인접 표를 만든다. 이것으로 UV seam과 section 경계가 이어진다.
  - 격자는 이웃 후보를 찾는 가속에만 쓴다. 다른 표면이 같은 셀에 들어 잘못 합쳐질 수 있기 때문이다.
  - 겹친 별도 shell은 변을 공유하지 않으므로 따로 남는다.
- 교차 삼각형을 이 인접성으로 묶은 것을 교차 성분이라 한다. 성분 하나가 loop 하나라는 보장은 없다.
- 다음 성분을 통째로 패치에 더하고, 기존 P weight 영역은 그대로 둔다.
  - (a) 사용자 사각형 안에 교차점이 있는 성분
  - (b) 기존 weight 패치와 삼각형 하나라도 겹치는 모든 성분
  - 기준 (b)가 있어야 확대된 cutter가 미선택 성분을 반쯤 자르지 않는다. `PatchExtractCS`의 제거 상태 검사는 유지한다.
- 성립 조건: 원본이 닫힌 다양체이고 평면이 일반 위치에 있어야 한다. 이때 평면을 건너는 패치 경계 변은 이웃 삼각형도 교차 성분에 들어와 패치 안쪽이 된다. 이것이 cap 성공까지 보장하지는 않는다(D6).
- 사각형 밖에서만 평면에 걸리고 (b)에도 해당하지 않는 부위는 자르지 않는다. MA D1의 뜻을 유지한다.
- 비용: Xbot 약 49k 삼각형의 CPU 부호 계산 시간·메모리를 CA-3a에서 재고 기존 GPU 거리 경로(`IslandDistanceCS`)와 비교한다.
- MACOMP(`CrossingSnapshot::Analyze`, `-ma-loop-diag 1`)는 CPU 예측으로 1e-5 경계에서 GPU와 몇 개 다를 수 있다. `inRect`는 추출 사각형 기준(패치 절단은 무한 평면)이며 성능 측정 때 끈다.

**D4. 관절 anchor로 조각의 주인을 정하고, 관절 없는 분리 조각은 독립 Static으로 떨어뜨린다.**
- 예외(CA-4f 결정 3·6, 2026-12-01): 패치 노드 삼각형 16개 미만인 독립 후보는 A에 합친다. 미귀속 성분이 어떤 joint의 home(지배 면적 최대 성분)이면 관절 있는 조각으로 보고 A 또는 가장 깊은 B_i에 귀속하며, 어떤 joint의 home도 아닌 성분만 독립이다. 자세한 규칙은 [CutAnyDirectionIndependent.md](CutAnyDirectionIndependent.md).
- 연결 판정
  - 절단 뒤 연결 그래프를 만든다. 노드는 현재 mask를 반영한 원본 잔여 삼각형과 이번 결과 조각이다.
  - 연결은 welded-edge와 provenance 접합 변으로 잇고, 실제로 잘린 연결만 제거한다.
  - 격자만으로는 절단 교점·cap·기존 생성 조각의 접합을 표현하지 못하므로 쓰지 않는다.
- anchor
  - 스켈레톤 루트 joint의 영향이 가장 큰 원본 삼각형 묶음이 루트 anchor다.
  - B_i는 절단으로 정한다. P_i 뼈 구간과 평면의 교점(평면 2D 좌표)을 감싸는 모든 cap loop(겹친 셸이면 여러 개)에서 자식 joint 쪽 side의 성분이 B_i 후보이고 반대 side는 부모 몸체다. 감싸는 loop가 없으면 P_i는 분리되지 않은 것이다. 자식 joint의 지배 삼각형 일치는 쓰지 않는다(CesiumMan 척추는 모두 A 쪽이라 상체가 빠진다).
  - 한 성분이 여러 P_i의 자식 쪽이면 더 깊은 P_i가 가진다(팔뚝은 B_팔, 상체는 B_척추). weight 다수결은 쓰지 않는다.
- 주인 규칙
  - 루트 anchor 성분 중 면적 최대 → A(동점 낮은 성분 번호), 나머지 루트 성분 → 독립(B 후보에서 항상 제외)
  - P_i 교점을 감싼 cap loop의 자식 쪽 성분 → B_i(모든 root anchor 성분 제외, 중복 주장 시 가장 깊은 P)
  - A·B_i에 속하지 않은 성분 → 독립 Static 조각
  - 교점을 감싼 loop 중 양쪽 성분이 다르고 자식 쪽에 root anchor가 없는 확정 성분을 하나도 얻지 못하면 그 P_i는 분리되지 않은 것이다. break에서 뺀다. 중첩 P의 분리된 자손 토막은 합치지 않는다(D7).
  - `RelabelCapLoops`·`DiagnoseCapLoops`·`ClassifyCutBodies` 귀속도 이 연결 성분으로 정한다. 자손 절단 부모 쪽은 B_parent, 자식 쪽은 B_j다. 한 몸체가 양쪽 반공간 삼각형을 소유할 수 있다.
  - P 대응 여부로 loop를 drop하지 않는다. P=0·독립 조각 단면도 보존한다.
  - `BuildCutBodyGroups`(현재 nested roots 거절, 테스트 `nested roots rejected`)·attachment·Frozen·break 목록은 최종 집합을 쓴다.
- 게시
  - 독립 조각: posed 위치로 굽고, `BuildDetachedCollision` → Attachment 없는 게시 → `PhysicsSystem::SyncBodies` 순서를 따른다(AR 반대쪽 조각과 같은 처리).
  - `PrepareMultiPublication`에 독립 조각 준비 분기를 더하고, `ConsumeMultiBreak`의 mask 1회 게시에 합친다.
  - P=0이면 `QueueBreaks` 없이 같은 게시 경로를 쓴다.

**D5. 연속 절단은 공통 요청 진입점에서 재절단 경로를 함께 부른다.**
- 사용자 평면, 스켈레탈 데모, MA 목록이 모두 같은 진입점을 쓰게 한다. 진입점은 `RequestAll`(AR/RS 생성 조각 재절단)과 스켈레탈 `Request`를 함께 부른다. 지금은 `ModelViewer::Update`만 이렇게 한다.
- 원자성은 보장하지 않는다. 재절단 후보는 bake(`MeshComponent::BakePatchSkin`)부터 입력을 바꾸고 후보별로 게시한다. 그래서 한 요청 안에서 부분 성공이 날 수 있으며, 이를 문서에 명시한다.
- 후보와 pose는 요청 시점에 고정한다. AR의 node 거리 1 mm 이하 거절은 남는다. 시험에서 걸리면 D6처럼 따로 다룬다.
- NDC식 "생성 조각과 새 복사본을 합친 뒤 자르기"는 이번 범위가 아니다.

**D6. 남는 cap 실패는 D1 진단을 근거로 고친다.**
- Xbot의 Beta_Joints/Beta_Surface shell이 서로 파고들어 cross-loop 교차가 bad=4 → uncapped가 된다.
- CA-6a `-cap-loop-local-cross 1`(기본 0)은 Static·Skeletal 공통으로 같은 loop의 proper 교차만 bit 4로 거절한다.
- CA-4c 뒤 `-ma-comp-extract`와 함께 기본 on으로 전환한다. 그 전에는 X03 IslandConflict가 남는다. bad=2·ear 실패는 후속 보정한다.
- 겹치는 shell의 소유권 위험(`RelabelCapLoops`의 `SmallestContainingLatticeLoop` / `DiagnoseCapLoops` 투표)은 기본 on 전에 CA-4c에서 해결해야 한다.
- 목표는 uncapped 0 게시다. 미결: CA-6 뒤에도 남는 사례가 있으면 MA-5f 거절 유지 대 구멍 채 게시(Static 동등)를 사용자 결정으로 올린다. 이는 MA-5 D5(a) 변경이며, 결정 전에는 거절 안전장치를 유지한다.

**D7. 중첩 P**
- 사각형 안에서 평면과 교차하는 본 구간은 조상·자손 관계여도 모두 P로 남긴다.
- MA 경로에서는 MI 결정 "조상이 끊기면 자손 관절은 끊지 않는다"(조상 중복 제거)를 대체하며, Legacy single 경로는 그대로 둔다.
- 최종 분리 집합은 D4로 정하며, 실제 분리된 각 P_i의 자식 쪽은 ragdoll 몸체 B_i다.
- 중첩된 자손 P_j의 자식 쪽 토막(예: 평면 아래 팔뚝)은 B_parent에 합치지 않고 별도 B_j로 떨어뜨린다.
- B_parent는 P_j 위쪽(부모 쪽)만 갖는다.
- `PrepareBreak`·`BreaksConflict`·`BreakConstraints`의 subtree 중복 거절 계약을 바꾼다. 최종 분리 집합을 사전 검증하고, 제거 constraint는 Enable에서 제외하며, 공유 body 상태 변경은 1회만 한다. 전체 성공 후 `ConsumeMultiBreak`로 게시한다. 정렬·batch 분할로 대체하지 않는다.
- `BuildCutBodyGroups`와 `BuildPatchPalette`·`PublishDetachRecord`·`ApplyDetachRecord`의 Frozen·분리 이력도 최종 집합으로 검증한다.
- D4의 B_i는 P_i 교점을 감싼 loop의 자식 쪽 성분으로 정한다. 모든 root anchor 성분을 제외하고 중복 주장 시 가장 깊은 P가 가지며 A·B_i 밖은 독립 Static이다.
- 두 단계를 넘으면 단계 분할, 회귀 실패면 미완이다. anchor 있는 토막의 Static 전환은 D4·rig/분리 이력·완료 조건을 함께 바꾸는 별도 설계 변경이며 D7 완료가 아니다.

## 단계 (단계당 한 개념, 약 300줄, Codex 구현 → 별도 Codex 리뷰 → Debug/Release 검증 → 사용자 확인·커밋)

| 단계 | 내용 |
| --- | --- |
| CA-1 | D1 진단 보존 + `Run-CutVariety.ps1` |
| CA-2 | D2 선택 통일(P=0·P=1·leaf fallback 금지)·MA 전용 중첩 선택 옵션 + MASEL 진단, 게시 보류 |
| CA-3a | 로드 때 welded-edge 인접 표 + 절단 때 posed 부호·교차 성분, 진단 로그와 비용 측정만 |
| CA-3b | 교차 성분 추출 마스크 확장(`PatchExtractCS`), provenance당 1회 추출·제거 |
| CA-4a | 완료 `94e11564`: PostCutGraph·MACUTG 진단만(공면 변·kind 2 보완), CPU 3종·Release·회귀 8/8·All 31/12/0 검증 |
| CA-4b | 완료(base `94e11564`): `AnchorClassify`·`MAANCH` 진단만(dedup·nested). B_i는 P 교점을 감싼 cap loop의 자식 쪽 성분, 가장 깊은 P 우선. 모든 root anchor 성분을 B에서 제외하며 면적 최대만 A, 나머지는 독립. 자식 joint anchor·최상위 P·자식 anchor 누락 제외는 `legacyB=/legacyExcludedP=` 비교 전용. 모델 소유 캐시로 주소 재사용 방지. CPU 4종·회귀 8/8·variety 43요청 diff 0 재검증 완료(Evidence) |
| CA-4c | 완료 — 연결 성분 기반 중첩 소유권: `RelabelCapLoops`·`DiagnoseCapLoops`·`ClassifyCutBodies` — 결정 [CutAnyDirectionOwnership.md](CutAnyDirectionOwnership.md)(4c1~4c4), 근거 Evidence |
| CA-4d | 중첩 물리 break 계약: `PrepareBreak`·`BreaksConflict`·`BreakConstraints`·`ConsumeMultiBreak` — 결정 [CutAnyDirectionNested.md](CutAnyDirectionNested.md) |
| CA-4e | 최종 group/attachment·Frozen: `BuildCutBodyGroups`·`BuildPatchPalette`·`PublishDetachRecord`·`ApplyDetachRecord` |
| CA-4f | 독립 조각 준비(굽기·충돌) — 결정 [CutAnyDirectionIndependent.md](CutAnyDirectionIndependent.md)(4f1~4f3) |
| CA-4g | 게시 통합(mask 1회·P=0 경로·최종 집합 적용) — 같은 결정 문서(4g1~4g2) |
| CA-5a | 공통 요청 진입점 |
| CA-5b | 재절단 순서·부분 성공 기록 |
| CA-6a | loop 내부 교차만 bad=4 판정(기본 off), GPU MACROSSL/MACROSSP 진단 |
| CA-6 | 남은 cap 실패 보정, 잔존 uncapped는 D6 사용자 결정 |
| CA-7a | Static 대조 runner: 요청 순간 posed 전체 메시를 Static으로 굽기 → 같은 평면 목록을 `RequestAll`로 순차 제출 → 연결 성분 수로 정규화해 "Static 게시 => skeletal 게시" 비교; cap-loop·uncapped·failed-ear는 보조 |
| CA-7b | 시험 세트 3종·기존 회귀 재실행·문서·기본값 확인, Static 대비 차이는 해당 단계 결함으로 추적 |

## CA-7b 기본값 전환 (2026-12-02)

옵션 없이 실행하면 어떤 방향 절단 경로를 쓴다. 아래 다섯 옵션의 기본값이 1이며 명시한 값 0으로 각각 끈다. 검증 중이다.

| 옵션 | 기본 | 끄는 법 |
| --- | --- | --- |
| `-cap-loop-local-cross` | 1 | `-cap-loop-local-cross 0` |
| `-ma-comp-owner` | 1 | `-ma-comp-owner 0` |
| `-ma-comp-extract` | 1 | `-ma-comp-extract 0` |
| `-ma-indep` | 1 | `-ma-indep 0` (owner·extract가 유효할 때만 효과) |
| `-ma-nested` | 1 | `-ma-nested 0` (owner·extract가 유효할 때만 효과) |

- "무시됨" 진단(`MAOWN`·`MAINDEP`·`MANEST ignored`)은 사용자가 해당 옵션에 명시한 값 1을 주었는데 owner가 꺼져 무시될 때만 남긴다.
- 전체를 예전 동작으로 되돌리려면 위 다섯 옵션에 모두 0을 준다.
- Run-CutAnywhere.ps1의 CesiumMan 주입 2 기대값은 `-ma-comp-owner`·`-ma-comp-extract`가 없으면 켜짐으로 판단한다.

## CA-1·CA-2 구현 근거

- CA-1(`485aca98`): Release 33사례/43요청 PASS 23·REJECTED 20·CRASH 0. [진단·빌드·회귀 근거](CutAnyDirectionEvidence.md).
- `SkeletalPatchCopy::RequestBody`는 MA 사용 여부와 게시용 P 수를 별도로 보관한다. MA는 legacy·Rig 선택을 우회하며 pose/component 검증은 유지한다.
- P=0은 incoming 준비·break·선택 본 접근 전에 `P=0 pending`으로 무변경 거절한다. 기존 MASTAT/MAREJ/HUD 경로를 사용하며 메시 접촉 판정 전에는 `no crossing`을 기록하지 않는다.
- P=1은 `TryBuildForcedSingleP`로 MASEL의 부모·자식·side를 고정하고 기존 단일 준비 경로를 쓴다. legacy의 rect 밖 leaf fallback은 변경하지 않는다.
- P≥2의 게시용 roots는 기존 조상 중복 제거 집합이다. `SelectMultiCut`은 MA 전용 `SelectCrossingJoints` 옵션의 중첩 집합을 MASEL `nested={ P...}`에만 기록한다. `final={ P...}`과 `after`는 게시용 집합이며 quiet에서는 중첩 진단을 생략한다.
- `SkeletalPatchCopy::OnCutResult`의 legacy A/B 예외 폴백은 실제 P≥1을 요구한다. 강제 단일·다중 요청의 기존 엄격한 거절 규칙은 유지한다.
- 리뷰 수정: `Update`는 재준비가 저장한 거절 사유를 보존하고 사유가 없을 때만 `RetryPrepareFailed`를 쓴다. `CheckLegacyMAComparison`은 다중 교차에서 legacy·MASEL 강제 단일 선택의 차이와 단일 교차의 P·side 동등성을 검증한다.
- 검증(Release, `%TEMP%\CA2-Final-20261130`): 빌드 exit 0, CPU 4종 PASS(SkeletalPatch 192·CrossingComponents 257·WeldedEdgeTopology·Lattice 2011), 회귀 8종 8/8 PASS(D3D12 ERROR 0), 조건 7 A/B·demo 2 6쌍 diff 0, CutVariety PASS 20/REJECTED 23/CRASH 0, CutAnywhere PASS 12/FAIL 2(Xbot 09·10 기존)/REJECTED 6/기대 거절 1/CRASH 0. [상세](CutAnyDirectionEvidence.md).

## 완료 조건

1. 세로 10건, 다양한 절단 23건, MA 행렬 21칸 모두 크래시 0, MAEXC 0이다.
2. 같은 평면 목록에서 Static이 게시한 요청은 skeletal도 모두 게시한다(위치·방향·크기·연속 절단 포함). 거절은 "평면이 메시에 닿지 않음"과 진단 주입 칸에서만 나오며 D6 미결은 완료 전에 해결한다.
3. 게시된 결과는 다음을 모두 만족한다.
   - uncapped 0, SKINSTALE 0
   - 성분별로 닫힘
   - 면적 보존(입력 삼각형 면적 = 결과 면적 합, 허용 오차 내), 중복 삼각형 없음
   - 몸체 수가 anchor 규칙과 일치
4. 실패한 요청은 장면을 바꾸지 않는다. 단, D5의 재절단 부분 성공은 기록하고 예외로 둔다.
5. 다음 경우를 각각 한 번 이상 검증한다.
   - UV seam, 다중 section(Xbot), 중첩 공유 weight·기존 제거 mask에서도 provenance당 1회 추출·제거
   - 영점 꼭짓점·변·면이 평면 위에 놓인 경우
   - 연속 절단
   - "닿기만 함"(분리 없음)과 실제 분할의 구분
6. 기존 회귀(패치·break·xbot·recut·rig 검사, 기본 다중 데모)가 PASS이고, D3D12 ERROR 0이다. 중첩 P의 최종 집합·constraint 제거·공유 body 1회 변경·전체 성공 후 게시와 group/attachment·Frozen 이력을 검증한다.
7. 단일 본 수평 절단은 기존 비교 로그(MA-6 A/B)와 diff 0을 유지한다.
   - 중첩 P는 교차가 2개 이상이고 조상·자손 관계로 중첩될 때만 생긴다.
8. 사용자 육안 확인(세로·연속·몸통 절단 각 1건 이상).
9. MA 행렬 03은 두 모델 모두 척추·양팔 단면을 보존하며 anchor 분리 그룹은 A/B_척추/B_왼팔/B_오른팔 4개다. 물리 body handle 수·component 수는 따로 기록하고 anchor 없는 추가 성분은 D4로 게시·보고한다.
10. Static 대조는 요청 순간 같은 posed bake를 쓴다(bind pose·cut-time 0 대체 불가). Static의 side별 component 수를 연결 성분 수로 정규화한다. cap-loop·uncapped·failed-ear는 보조 지표이며 `LastUncapped`는 선분 수다. P=0·독립 조각에도 단면 drop이 없다.

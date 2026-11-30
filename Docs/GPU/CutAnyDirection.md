상태: 설계안 — 기준 master `87b5aeca` (2026-11-30)

# 어떤 방향의 절단도 게시하기 (CA)

## 목표

절단면의 위치와 방향에 상관없이 절단 결과를 게시한다. 거절은 평면이 메시에 닿지 않는 경우와 진단 주입에서만 허용한다.

- 대상: 세로·길이 방향, 기울인 평면, CesiumMan 가슴·목·허벅지, 이미 잘린 조각을 다시 자르는 연속 절단.
- 시험 세트(2026-11-30, master `87b5aeca`): 세로 10건은 전부 거절, 다양한 절단 23건(31요청) 중 9요청이 거절됐다. 크래시는 0이다.
- 기반 문서
  - [MultiBoneCutAnywhere.md](MultiBoneCutAnywhere.md)(MA): 후보 선택, 무변경 거절
  - [MeshIslandMultiBoneCut.md](MeshIslandMultiBoneCut.md): 격자 섬 판정
  - [AttachedPatchRecut.md](AttachedPatchRecut.md): 독립 Static 조각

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
- 요청·시도마다 다음을 SP6 로그(MASTAT 계열)에 남긴다.
  - loop별 bad와 cap 완료 여부
  - `failedEarSegments`, `badBoundaryMask`
  - 열린 경계 선분 수
- 시험 세트 두 개(세로 10건, 다양한 절단 23건)를 `Tools/CutPerf/Run-CutVariety.ps1`로 저장소에 넣는다.

**D2. 선택 경로를 MASEL 결과 하나로 통일한다.**
- MA 요청에서 교차 P가 0개면 단일 fallback으로 가지 않는다.
  - 이때는 `selected.NodeId`·incoming 검사를 건너뛰고 D3·D4 경로(P=0, 관절 break 없음)로 처리한다.
  - 평면이 메시에 닿지 않으면 "no crossing"으로 거절한다.
- P가 1개면 MASEL이 고른 P를 그대로 쓴다. 기존 `ForcedSingleP` 경로를 재사용하며, `SelectSegmentJoint`의 rect 밖 leaf fallback은 쓰지 않는다.
- `OnCutResult`의 단일 A/B 분기는 P≥1에서 유지한다.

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
- 비용: Xbot 약 49k 삼각형 전체 부호 계산의 CPU 시간·프레임 지연·메모리를 CA-3a에서 재고, 기존 GPU 거리 경로(`IslandDistanceCS`)와 비교한다.

**D4. 관절 anchor로 조각의 주인을 정하고, 관절 없는 분리 조각은 독립 Static으로 떨어뜨린다.**
- 연결 판정
  - 절단 뒤 연결 그래프를 만든다. 노드는 현재 mask를 반영한 원본 잔여 삼각형과 이번 결과 조각이다.
  - 연결은 welded-edge와 provenance 접합 변으로 잇고, 실제로 잘린 연결만 제거한다.
  - 격자만으로는 절단 교점·cap·기존 생성 조각의 접합을 표현하지 못하므로 쓰지 않는다.
- anchor
  - 스켈레톤 루트 joint의 영향이 가장 큰 원본 삼각형 묶음이 루트 anchor다.
  - 각 P_i의 자식 joint에 대해서도 같은 방식으로 자식 anchor를 둔다. weight 다수결은 쓰지 않는다. 떨어진 살점에도 원래 관절의 weight가 남기 때문이다.
- 주인 규칙
  - 루트 anchor를 포함한 성분 → A
  - P_i 자식 anchor만 포함한 성분 → B_i
  - anchor가 없는 성분 → 독립 Static 조각
  - 루트와 자식 anchor가 한 성분에 함께 있으면 그 P_i는 실제로 분리되지 않은 것이다. 그 P_i는 break에서 빼고 A로 둔다.
  - 자식 anchor 여러 개가 한 성분에 있으면 가장 위 P_i 하나의 B로 합친다.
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
- bad=2 판정을 CPU와 GPU에서 맞추고, ear 실패 loop를 보정한다. 대상은 D3 이후에도 uncapped가 남는 사례뿐이다.
- MA-5f의 uncapped 거절 안전장치는 유지한다.

## 단계 (단계당 한 개념, 약 300줄, Codex 구현 → 별도 Codex 리뷰 → Release 검증 → 로컬 커밋)

| 단계 | 내용 |
| --- | --- |
| CA-1 | D1 진단 보존 + `Run-CutVariety.ps1` |
| CA-2 | D2 선택 통일(P=0 경로 진입, P=1 MASEL 고정, leaf fallback 금지) |
| CA-3a | 로드 때 welded-edge 인접 표 + 절단 때 posed 부호·교차 성분, 진단 로그와 비용 측정만 |
| CA-3b | 교차 성분을 추출 마스크에 더하기(`PatchExtractCS` 입력 확장) |
| CA-4a | 절단 뒤 연결 그래프(원본 잔여 + 결과 조각), 진단만 |
| CA-4b | anchor 규칙으로 A/B_i/독립 분류, 진단만 |
| CA-4c | 독립 조각 준비(굽기·충돌) |
| CA-4d | 게시 통합(mask 1회, P=0 경로) |
| CA-5a | 공통 요청 진입점 |
| CA-5b | 재절단 순서·부분 성공 기록 |
| CA-6 | 남은 cap 실패 보정(D1 근거가 있을 때만) |
| CA-7 | 시험 세트 3종 재실행·문서·기본값 확인 |

## 완료 조건

1. 세로 10건, 다양한 절단 23건, MA 행렬 21칸 모두 크래시 0, MAEXC 0이다.
2. 거절은 "평면이 메시에 닿지 않음"과 진단 주입 칸에서만 나온다.
3. 게시된 결과는 다음을 모두 만족한다.
   - uncapped 0, SKINSTALE 0
   - 성분별로 닫힘
   - 면적 보존(입력 삼각형 면적 = 결과 면적 합, 허용 오차 내), 중복 삼각형 없음
   - 몸체 수가 anchor 규칙과 일치
4. 실패한 요청은 장면을 바꾸지 않는다. 단, D5의 재절단 부분 성공은 기록하고 예외로 둔다.
5. 다음 경우를 각각 한 번 이상 검증한다.
   - UV seam, 다중 section(Xbot)
   - 영점 꼭짓점·변·면이 평면 위에 놓인 경우
   - 연속 절단
   - "닿기만 함"(분리 없음)과 실제 분할의 구분
6. 기존 회귀(패치·break·xbot·recut·rig 검사, 기본 다중 데모)가 PASS이고, D3D12 ERROR 0이다.
7. 단일 본 수평 절단 결과가 CA 이전과 같다. 기존 비교 로그(MA-6 A/B)와 diff 0이어야 한다.
8. 사용자 육안 확인(세로·연속·몸통 절단 각 1건 이상).

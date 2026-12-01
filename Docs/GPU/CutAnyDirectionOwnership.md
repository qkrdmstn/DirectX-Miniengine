상태: 완료 — CA-4c1~4c4 (34e50775, bf544aae, 4442b20a, 0439b552, 2f793d00), 2026-12-01; 독립 성분 A 임시, nested body는 CutAnyDirectionNested.md

# CA-4c 연결 성분 기반 소유권 결정

상위 문서: [CutAnyDirection.md](CutAnyDirection.md) D7(중첩 P)·D6(겹친 shell). 근거: [CutAnyDirectionEvidence.md](CutAnyDirectionEvidence.md) CA-4a·CA-4b·CA-6a 절.

## 목표

`RelabelCapLoops`의 최소 포함 loop 선택과 `DiagnoseCapLoops`의 다수결을, CA-4a 그래프 성분과 CA-4b `AnchorClassify::Classify` 결과로 바꾼다. 정상 loop는 P 여부와 관계없이 양쪽 귀속을 보존한다(비-P loop drop 없음).

## 결정

- 옵션 `-ma-comp-owner 1`(기본 0). `-ma-comp-extract 1`일 때만 켜지고, 아니면 무시하고 한 번 로그를 남긴다. off는 기존 함수·분기·업로드를 그대로 쓰고 새 계산을 하지 않는다.
- on이면 graph·anchor 계산을 `-ma-loop-diag`·Quiet와 무관하게 요청마다 수행해 요청 단위로 보관한다. 진단 로그는 기존처럼 diag일 때만 쓴다.
- 소유권은 `Classify` 결과를 그대로 쓴다. A는 면적 최대 root 성분이고, B는 loop 자식 쪽 성분이다(가장 깊은 P 우선).
- CA-4c 범위의 body 번호는 기존 `m_BodySides`(dedup P)를 넘지 않는다.
  - nested P의 B 성분은 가장 가까운 dedup 조상 P의 body로 보낸다. nested P별 body는 CA-4d/4e에서 연다.
  - 독립 성분은 임시로 A body에 둔다(`indepAsA=` 로그). 독립 조각 게시는 CA-4f이며, 이 임시 규칙으로 D7 완료를 선언하지 않는다.
  - B가 없는 P(`notSeparated`)는 break를 만들지 않는다. 남은 P가 0이면 기존 P=0 경로를 따른다.
- on 분기의 `RelabelCapLoops`·`DiagnoseCapLoops`는 성분→body 표에서 triangle-side·loop-side 표를 만든다. `ClassifyCutBodies`는 CPU 표 업로드 경로를 쓴다.
- graph가 invalid이거나 성분이 ambiguous·unresolved이면 그 요청은 off 경로로 돌아간다(`MAOWN fallback=<이유>`).

## 먼저 확인할 것

CA-4b 재측정에서 CesiumMan 셀 03 dedup이 `B=[] notSeparated=[P3]`, 상체 성분 0(3092삼각형)이 독립이다. loop 기반 규칙에서도 척추 P3의 B가 비는 이유(P3 교점을 감싼 loop, 그 loop의 자식 쪽 성분, 성분 0의 root anchor 여부)를 CA-4c1에서 MAANCH 진단으로 확정하고, 규칙 수정이 필요하면 CA-4c2 순수 함수에 반영한다. 셀 03 목표는 CesiumMan도 A·B_척추·B_양팔이다.

CA-4c1 진단 결과: CesiumMan 셀 03 `MAOWN why P=3 loops=[0:0:3] rootAnchorComps=[0,3]`. P3 loop의 자식 쪽 성분 0(상체)에도 root 지배 삼각형이 있어 root 성분으로 분류되고, 면적이 작아 A가 아니므로 독립이 됐다.

결정(Opus, 2026-12-01): CA-4c2 `ComponentOwnership`에서는 A가 아닌 root anchor 성분이라도 P loop의 자식 쪽이면 그 P의 B로 둔다(가장 깊은 P 우선은 그대로). loop 자식 쪽이 아닌 나머지 root 성분만 독립이다. A 성분은 어떤 loop의 자식 쪽이어도 B가 되지 않는다. CA-4b 리뷰 때의 "root 성분은 B 제외" 규칙은 CesiumMan처럼 root 가중치가 상체까지 퍼진 rig에서 척추를 놓치므로 이 규칙으로 바꾼다. `AnchorClassify::Classify`(진단)는 비교용으로 그대로 두고 MAOWN 표만 새 규칙을 쓴다.

## 단계 (각 약 300줄; Codex 구현 → 별도 Codex 리뷰 → Release 검증 → 로컬 커밋)

| 단계 | 내용 | 검증 |
| --- | --- | --- |
| CA-4c1 | 옵션 파싱, graph·anchor 결과 요청 단위 보관, CesiumMan P3 원인 진단 | off 회귀 8/8, on에서 diag 0/1 MAANCH 동일, P3 원인 기록 |
| CA-4c2 | 순수 함수 `ComponentOwnership` + CPU 테스트 | 겹친 shell, deepest-P, nested→dedup 조상, 비-P loop 양쪽, 독립→A, notSeparated |
| CA-4c3 | on 분기에서 Relabel/Diagnose 대체, CPU 표 분류 | X02/X03 IslandConflict 경로 추적 |
| CA-4c3b | 부분 제거 → Missing 재시도 연결 | 제거 P를 ExcludedParents에 넣어 1회 재시도, 재발 시 Missing (after retry); 전체 제거는 P=0 유지 |
| CA-4c3c | Missing 주입을 소유권 경로에도 적용 | mode 1은 재시도 후 최종 거절, mode 2는 최초 시도만 주입; 정리 검증 로그 유지 |
| CA-4c4 | 통합 검증·문서 동기화 | 아래 완료 조건 |

## 완료 조건

- off: 회귀 8/8, 조건 7(단일 수평 A/B) diff 0, Static 값 동일.
- on(`-cap-loop-local-cross 1 -ma-comp-extract 1 -ma-comp-owner 1`): variety All CRASH 0, 거절 12 이하, 새 거절 종류 없음, D3D12 오류 0.
- 셀 03: Xbot·CesiumMan 모두 척추 B가 있다(게시는 CA-4g 범위라 MAOWN 표 기준).
- X02/X03가 여전히 거절이면 원인(성분·요청·투표 값)을 Evidence에 남기고 CA-4d로 넘어간다.

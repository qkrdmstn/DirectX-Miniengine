상태: 완료 — WO-1 `1c19b38b`, WO-2(이 커밋, 2026-11-30): LB 제거, LW 모드 2 상시 적용·옵션 제거, 순서 독립 LW2 해시로 동등성 확인

# 패치 애니메이션을 개선 방안 2 하나로 정리

## 목표

몸통 쪽 A 조각의 절단 뒤 애니메이션을 개선 방안 2 하나로 고정한다. 개선 방안 2는 남은 본 길이 비율로 가중치를 재분배하는 방식이다([PatchLengthWeights.md](PatchLengthWeights.md) D1~D5).

- 자손 r = 0, 잘린 본 P는 r = r_P, 나머지 r = 1이다.
- w'_k = w_k·r_k / Σ w_j·r_j로 다시 나눈다.
- 원본과 맞닿은 경계 정점과 끝점은 원래 가중치를 유지한다.
- bind는 새 가중치에 맞게 다시 계산한다.

나머지 비교용 방식은 지운다.

조사 메모: Codex 읽기 전용 조사 1건(2026-11-30). 요점은 아래 결정에 반영했다.

## 결정

**D1. 개선 방안 4(LB, `-patch-length-blend`)를 완전히 지운다.**
- 다음 항목을 지운다.
  - 옵션 `PatchLengthBlendEnabled`와 `CheckLengthBlendPalette`
  - `PatchSkinSnapshot::LengthBlendRatio`와 `DetachRecord::LengthRatio`
  - `BuildPatchPalette`의 J/F 혼합 블록
  - `MeshComponent::CheckAnimFollowFrame`의 LB 기대값·로그
  - `MeshComponent::Update`의 진단 호출 조건은 `skinChecks && animFollow && PatchSkin->Snapshot.AnimFollow`로 바꾼다.
  - `ModelViewer::Startup`의 옵션 조기 검사
  - `Request`의 `m_PendingDetach.LengthRatio` 저장, `LengthBlendRatio` 설정, `CheckLengthBlendPalette` 호출, `LB1` 검사
  - `ApplyDetachRecord`의 두 필드 복사. 같은 함수의 Frozen·JointsAtCut·AnimOffset 갱신은 AF에 필요하므로 유지한다.
  - `ReadDetachCheckBytes`의 두 직렬화 항목
- 이유: 사용자가 방안 2만 남기기로 했다. LB는 기본 0이라 기본 동작은 바뀌지 않는다.

**D2. 가중치 선택 옵션과 모드 0·1을 지우고, 모드 2를 항상 적용한다.**
- 다음을 지운다.
  - 가중치 선택 모드 함수
  - 모드 0·1에서 P 비율을 1로 덮어쓰던 분기. 이제 `BuildRemainLengthTable`의 r_P를 그대로 쓴다.
- 다음은 조건 없이 하도록 바꾼다.
  - A의 `m_RemainLengthTables[0]` 저장
  - `SkeletalPatchJob::Submit`의 `PreviousState` 복사
- 적용 범위는 지금 길이 표를 계산하는 경로 그대로다.
  - 일반 절단(단일·다중)의 A(body 0)만 재분배한다.
  - D5 bone-cut, influence, offset-copy 경로에는 새로 적용하지 않는다.
- `LW1` 진단 로그에서는 모드 값만 빼고 P·길이·비율 진단은 남긴다.
- `WriteEndpoint`의 길이 표 없는 경로와 cap `CutTimeNormal` 계산은 B·D5가 쓰므로 유지한다.
- 이유: 방안 1(LW 0, 원본 가중치)과 LW 1(자손만 0)은 비교용이었다.

**D3. `-patch-anim-follow`(AF)는 그대로 둔다.**
- 방안 2는 AF 팔레트 위에서 재분배된 skin을 쓴다. AF 0이면 재분배는 하고 팔레트는 Frozen으로 둔다.

**D4. 비교 장면 옵션(`-skeletal-break-demo-bone-fraction` 등)은 남긴다.**
- 절단 위치를 정하는 옵션이라 방식 정리와 무관하다. 문서의 LW 0/2 비교 명령만 고친다.

## 바뀌는 동작과 위험

- 기본 실행에서 A 조각의 가중치가 바뀐다(이전 기본은 LW 0). 절단 뒤 그루터기가 잘려 나간 자손을 따라 끌려가지 않는다.
- 비용이 늘어난다. 일반 절단마다 다음이 추가된다.
  - 경계 플래그 계산(`BuildPatchBoundaryFlags`의 원본 VB/IB readback, GPU 대기)
  - 표·플래그 업로드
  - 재분배
- 실증하지 못한 경로는 기존 그대로 남는다(CesiumMan에서 발동하지 않음).
  - 합 0 폴백
  - 비가역 행렬 유지
  - 끝점 경계
  - 탄젠트

## 단계

| 단계 | 내용 | 규모 |
| --- | --- | --- |
| WO-1 | D1 LB 완전 제거 + PatchLengthBlend.md 폐기 표기 | 코드 약 210~250줄 |
| WO-2 | D2 옵션 제거·모드 2 상시화 + 순서 독립 LW2 + 문서 동기화(PatchLengthWeights, NdcAnimSwitchRepro, PatchSkinning, PatchStaleFrozenJoints, README, CodeMap) | 미커밋, 구현·검증 결과는 아래 기록 |

각 단계는 Codex가 구현하고, 다른 Codex 실행이 이 문서의 완료 조건으로 리뷰한 뒤 로컬 커밋한다.

## 완료 조건

- 소스와 현재 동작을 설명하는 문서에 제거된 LB·LW 옵션, 모드 함수, 길이 혼합 필드 참조가 남지 않는다. 폐기 표기한 문서와 명시적인 이력 서술은 예외다.
- Release 빌드가 성공한다. CPU 테스트(`SkeletalPatchTests`, `CutPlaneTests`, `LatticeTopologyTests`)가 PASS다.
- 회귀 6종(`-skeletal-patch-checks`, `-skeletal-patch-break-checks`, `-skeletal-break-checks`, `-skeletal-break-xbot`, `-attached-recut-checks 1`, `-rig-bone-cut-checks`)이 PASS다. `-attached-recut-checks 2·4`도 PASS다.
- 옵션 없이 LW 재현 장면을 돌린 결과가 Phase A의 기존 모드 2 결과와 같다.
  - `LW1` 비율 로그는 재분배 적용 여부를 보여 주지 않으므로 기준으로 쓰지 않는다.
  - 기준은 `LW2 reweighted=<count> weightHash=<hash> weightSum=<sum>` 로그다. `BuildPieceSkin`의 기존 최종 skin readback 사본에서 A 조각의 주 레코드 joint·weight 16바이트와 활성 끝점 각각의 joint·weight 16바이트로 정점별 FNV-1a 64비트를 계산하고, 부호 없는 64비트 순환 합으로 합쳐 순서 독립 다중집합 해시를 만든다. 같은 레코드들의 u16 가중치 총합을 65535로 나눈 값도 소수 6자리(1e-6 반올림)로 기록한다. quiet 실행에서는 기록하지 않는다.
  - Phase A는 WO-1 HEAD(`1c19b38b`)에 LW2 진단만 추가한 Release로 기존 모드 2의 단일 절단과 다중 절단을 각각 두 번 실행해 로그 일치를 확인하고, 단일 모드 0은 다른 해시인지 확인한다.
  - Phase B는 D2 적용 뒤 같은 단일·다중 절단을 옵션 없이 실행하고 각각 Phase A의 모드 2 LW2 로그와 일치해야 한다. 픽셀 캡처는 반복 실행에서도 달라지므로 판정에 사용하지 않는다.
- AF 0, 다중 절단, 재절단도 같은 회귀로 확인한다.

## WO-2 구현·검증 기록 (2026-11-30, 미커밋)

- `Request`의 P 비율 덮어쓰기와 선택 모드 함수를 제거했다. A 길이 표 저장과 `SkeletalPatchJob::Submit`의 `PreviousState` 복사는 무조건 수행한다. `LW1`에서 mode만 제거했으며 `WriteEndpoint`의 길이 표 없는 경로·cap `CutTimeNormal`은 수정하지 않았다.
- Phase A 진단은 정점별 FNV-1a의 64비트 순환 합과 u16 가중치 총합으로 수정했다. 아래 표는 순서 독립 LW2의 `reweighted / weightHash / weightSum`이며 모든 실행은 Release, `-debug 1`, 종료 코드 0이다.

| 실행 | LW2 값 | 판정 |
| --- | --- | --- |
| A 단일 모드 2 첫 실행 | 659 / f09c85c383d603f2 / 844.999786 | PASS |
| A 단일 모드 2 반복 | 659 / f09c85c383d603f2 / 844.999786 | PASS: 첫 실행과 일치 |
| A 단일 모드 0 | 0 / 69412c16215c0939 / 845.000076 | PASS: 모드 2와 다름 |
| A 다중 모드 2 첫 실행 | 1316 / 94a4bc5c10ecaee9 / 1927.000046 | PASS |
| A 다중 모드 2 반복 | 1316 / 94a4bc5c10ecaee9 / 1927.000046 | PASS: 첫 실행과 일치 |
| B 단일 무옵션 | 659 / f09c85c383d603f2 / 844.999786 | PASS: A 모드 2와 일치 |
| B 다중 무옵션 | 1316 / 94a4bc5c10ecaee9 / 1927.000046 | PASS: A 모드 2와 일치 |

- 잠금 디렉터리·owner WO-2를 사용한 Release 빌드 PASS: Phase A 확인 빌드 85.75초(경고/오류 0/0), Phase B 175.58초(139/0). 최초 Phase A 빌드도 성공했으나 편집 시도 실패 뒤 수정 반영을 재확인하기 위해 확인 빌드를 별도로 수행했다. msbuild 종료 직후 잠금을 해제했다.
- 회귀 9개 PASS: offset-copy+patch-checks, patch-break(SP7e2 pass=4 fail=0 n/a=2), break(BC-12a), xbot(BC-12b), attached-recut 1·2·4, rig-bone-cut, AF 0+patch-break. 각 실행 종료 코드 0이며 기존 DXGI #80·D3D12 경고는 남는다.
- CPU PASS: `SkeletalPatchTests` 144 checks, `CutPlaneTests passed`, `LatticeTopologyTests` cases=2011 randomized=2000 safe_islands=4941 FAIL=0. 각각 빌드 포함 15.12/2.78/12.14초, 최적화 Release 설정이다. Geometry 소스 변경은 없다.
- GPU: 최종 선택 로그 NVIDIA GeForce MX450. 드라이버 버전은 CIM 조회 권한 거부로 미확인. 픽셀·전 프레임 시각 일치는 이번 판정 범위가 아니다.
- 근거 디렉터리: `C:/Users/Pes/AppData/Local/Temp/claude/80629d7db37982f2/b75d4dcb-cea4-404b-998f-bbbb11fbb4a9/scratchpad/wo/`. `phase-a-multiset-verdicts.txt`, `phase-b-verdicts.txt`, `regression-wo2-summary.txt`, 각 실행의 `SP6-SkeletalPatchChecks.log`·`debug.log`, `cpu/`에 원문을 보관한다. `verification-wo2.txt`에 파일별 증감·모든 LW2 원문·실행별 판정 근거를 모았다.
- 소스와 현재 설명의 제거 대상 참조는 0건이다. 검색에 남은 참조는 폐기한 `PatchLengthBlend.md`와 `PatchLengthWeights.md`의 명시적 병합 검증 이력뿐이다. 커밋하지 않았다. 상태는 사용자 요청에 따라 진행 중으로 유지하며 별도 새 실행 리뷰·사용자 검토는 이 기록의 검증과 구분한다.

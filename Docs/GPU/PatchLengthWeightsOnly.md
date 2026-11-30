상태: 진행 중 — WO-1 완료(LB 제거 커밋), WO-2 미진행. 캡처 픽셀 비교는 같은 설정 반복 실행도 달라 판정 기준에서 제외(2026-11-30)

# 패치 애니메이션을 개선 방안 2 하나로 정리

## 목표

몸통 쪽 A 조각의 절단 뒤 애니메이션을 개선 방안 2 하나로 고정한다. 개선 방안 2는 남은 본 길이 비율로 가중치를 재분배하는 방식이다([PatchLengthWeights.md](PatchLengthWeights.md) D1~D5, 지금의 `-patch-length-weights 2`).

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

**D2. `-patch-length-weights` 옵션과 모드 0·1을 지우고, 모드 2를 항상 적용한다.**
- 다음을 지운다.
  - `PatchLengthWeightsMode`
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
| WO-2 | D2 옵션 제거·모드 2 상시화 + 문서 동기화(PatchLengthWeights, NdcAnimSwitchRepro, PatchSkinning, PatchStaleFrozenJoints, README, CodeMap) | 코드 약 35~65줄 + 문서 |

각 단계는 Codex가 구현하고, 다른 Codex 실행이 이 문서의 완료 조건으로 리뷰한 뒤 로컬 커밋한다.

## 완료 조건

- 소스와 문서에 `patch-length-blend`, `PatchLengthBlendEnabled`, `LengthBlendRatio`, `LengthRatio`(이력), `patch-length-weights`, `PatchLengthWeightsMode` 참조가 남지 않는다. 폐기 표기한 문서의 이력 서술은 예외다.
- Release 빌드가 성공한다. CPU 테스트(`SkeletalPatchTests`, `CutPlaneTests`, `LatticeTopologyTests`)가 PASS다.
- 회귀 6종(`-skeletal-patch-checks`, `-skeletal-patch-break-checks`, `-skeletal-break-checks`, `-skeletal-break-xbot`, `-attached-recut-checks 1`, `-rig-bone-cut-checks`)이 PASS다. `-attached-recut-checks 2·4`도 PASS다.
- 옵션 없이 LW 비교 장면을 돌린 결과가 기존 `-patch-length-weights 2` 결과와 같다.
  - `LW1` 비율 로그는 재분배 적용 여부를 보여 주지 않으므로 기준으로 쓰지 않는다.
  - 기준은 렌더 캡처다. 변경 전 HEAD(`d6611ae7`) Release로 `-patch-length-weights 2` 비교 장면 캡처(`-capture-count 7 -capture-step 20`)를 먼저 저장한다. WO-2 뒤 옵션 없이 같은 설정으로 캡처해 픽셀 차이를 비교한다.
  - 장면은 시간 고정(`-skeletal-break-demo-cut-time`)이므로 같은 프레임 번호끼리 비교한다.
- AF 0, 다중 절단, 재절단도 같은 회귀로 확인한다.

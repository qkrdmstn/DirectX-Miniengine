상태: 완료 (GO-1 `2721c049`, GO-2a `7a8d1209`, GO-2b `691727a0`, GO-2c `a581ed19`, GO-3 `400ec789`, GO-4 측정 기록, 브랜치 `island-gpu-only`, 2026-12-01; 기본값 0 유지, 전환은 사용자 결정)

# 섬 판정 GPU 전용 경로 (CPU oracle 생략) 결정

## 목표
- `-island-gpu 1`은 매 요청 CPU oracle(`LabelPatchIslands`)을 함께 돌려 비교한다. 그래서 GPU를 켜도 CPU 판정 시간이 줄지 않는다([GpuIslandPipeline.md](GpuIslandPipeline.md) G0 측정).
- 정상 요청에서는 CPU oracle 없이 GPU 섬 번호·투표 결과만으로 섬 표를 만드는 옵션을 추가한다.
- off(CPU 경로)와 GPU 전용 경로의 CPU 판정 시간, GPU 섬 단계 시간을 같은 장면에서 잰다.
- 기본값과 기존 `-island-gpu`·`-island-gpu-verify` 동작은 바꾸지 않는다.

## 범위 밖
- G5(cap loop 보정·섬 재라벨·cap 투표의 GPU 이관)는 계속 보류한다. `RelabelCapLoops`·`DiagnoseCapLoops`·ownership 계획은 CPU에 둔다.
- Debug 실행 assertion과 Xbot 다중 P 기존 충돌은 고치지 않는다. 측정·검증에서 기존 결함과 새 실패를 구분해 기록한다.
- 기본값 전환은 측정 뒤 사용자가 따로 결정한다.

## 옵션 조합
| `-island-gpu` | `-island-gpu-verify` | `-island-gpu-only` | GPU dispatch | CPU oracle·비교 | GPU 결과 채택 |
| --- | --- | --- | --- | --- | --- |
| 0 | 0 | 0 | 아니오 | 아니오(CPU 경로) | 아니오 |
| 1 | 0 | 0 | 예 | 예 | 비교 성공 시(기존) |
| x | 1 | x | 예 | 예 | 기존 규칙 |
| 0 | 0 | 1 | 예 | **아니오** | GPU 채택 조건 통과 시 |
| 1 | 0 | 1 | 예 | 예 | 기존 `-island-gpu 1`과 같음 |
- oracle 생략은 기존 두 옵션이 모두 0일 때만이다. 내부 플래그는 "GPU 실행 / CPU 비교 / GPU 채택" 셋과 `m_IslandGpuOnly`로 나눈다.

## 결정과 이유
1. **별도 옵션 `-island-gpu-only 1`을 둔다.** 기존 옵션 의미를 바꾸지 않아 이전 측정과 비교할 수 있다.
2. **추가 readback 없이 기존 세 readback으로 섬 표를 만든다.**
   - `m_StatusReadback`·`m_NumberReadback`·`m_VoteReadback`(같은 추출 fence)을 쓴다.
   - 지금 `DiagnoseIslands`의 mirror는 `patch.Islands`(oracle 결과)를 복사해 시작한다. GPU 전용 경로는 빈 `IslandLabels`에서 시작해 섬 배열은 GPU 섬 수로, 삼각형 표 둘은 실제 patch 삼각형 수로 할당한다.
   - CPU double `Scores`·`JointScores`는 비워 둔다.
3. **GPU 전용 채택 조건은 CPU 비교 성공을 요구하지 않는다.**
   - 기존 비교 경로는 `distanceMatch`·`partitionMatch`·`numberMatch` 승인 조건을 그대로 쓴다.
   - GPU 전용 경로 조건: GPU 실행·`m_VoteSupported`·readback 성공·UF 수렴·overflow 없음·near 없음·표 유효성 통과.
   - 통과하면 `m_ClassifyGpuReady`를 기존과 같은 의미로 세운다.
4. **검사 순서를 고정한다.**
   - Status와 섬 수 범위 → overflow → near → 삼각형별 섬 번호 범위 → Body·SideDefault 범위 → 삼각형 수·표 일관성.
   - 완성된 임시 mirror만 `patch.Islands`·`m_IslandLabels`에 반영한다. 중간에 실패하면 반영하지 않고 CPU로 다시 계산한다.
   - `Status[0]==0`은 UF 수렴만 뜻하므로 vote 성공으로 보지 않는다.
5. **실패와 미지원 요청은 그 요청만 CPU로 계산한다(fallback).**
   - 대상: near, UF 미수렴, overflow, dispatch·버퍼 한도 초과, 준비·Map 실패, `m_VoteSupported == false`(Influence·dynamic root).
   - 이유: 마무리 기준이 "어디를 잘라도 게시"이므로 절단 거부보다 fallback이 맞다. near에서 GPU 정수 결과를 쓰면 CPU double 결과와 body가 달라질 수 있다.
   - 시점: `Poll` 직후 같은 `DiagnoseIslands` 안에서, 다음 `Submit`/`Cancel` 전에 끝낸다. 이때 `m_Input`·`m_IslandJoints/Frames/Nodes`·Submit snapshot이 남아 있어 기존 부호·그룹·`LabelPatchIslands`를 그대로 계산할 수 있다.
   - fallback 횟수와 사유를 로그로 남겨 측정에서 GPU 전용 요청과 구분한다.
6. **ownership 입력 준비는 순서를 지켜 유지한다.**
   - snapshot·부호 준비(`GraphTriangles.Signs/Available/Patch`)는 그대로 둔다.
   - GPU 또는 CPU 섬 표가 확정된 뒤 그 표로 `GraphTriangles.Sides`를 채운다.
   - `Crossings`·`NestedCrossings` 준비는 oracle 생략 여부와 무관하게 유지한다.
7. **GPU 섬 판정과 GPU classify 채택은 별개다.**
   - `ownerReady` 요청은 기존처럼 `forceCpu`로 CPU 표 업로드 경로를 쓴다. 이는 CPU oracle 재실행과 다르다.
   - 그 밖의 요청도 기존 조건(보정 전후 섬 구조 일치, override로 표현 가능, 변경 섬 ≤ 64)을 통과해야 GPU classify를 쓴다.
8. **거리 부호 경계 차이는 검출하지 않는 위험으로 남긴다.**
   - `IslandDistanceCS`(GPU)와 `prepareSigns`(CPU 재스키닝)는 ±1e-5 근처에서 부호가 다를 수 있다. oracle이 없으면 이 차이를 알 수 없다.
   - 이번 범위에서는 fallback 기준을 늘리지 않는다. 대신 GO-4에서 같은 장면을 `-island-gpu 1`(비교 모드)로 돌려 불일치 횟수를 함께 기록한다.
9. **CPU 점수 진단은 점수가 없으면 건너뛴다.**
   - non-quiet MI2 로그의 `island.Scores[0]` 접근과 대표 joint 진단을 점수가 빈 섬에서 생략한다.
   - 섬 수·Body·SideDefault·fallback 사유 로그는 남긴다.
10. **섬 단계 GPU 타이머를 하나 추가한다.**
    - `IslandDistanceCS`부터 `IslandVoteCS` resolve까지를 `CutPerf::Gpu` 한 쌍으로 잰다. 이름은 `Island-gpu`로 하고 `-whole` 접미사를 쓰지 않아 `gpu_sum_ms` 이중 합산을 막는다.
    - `Tools/CutPerf/Run-CutPerf.ps1` CSV와 요약에 `Island-gpu` 열을 추가한다.

## 인터페이스 골격
```cpp
// SkeletalPatchJob::Submit (옵션 해석)
m_IslandCompare = islandGpu != 0 || islandVerify != 0;           // CPU oracle 계산·비교
m_IslandGpu     = m_IslandCompare || islandGpuOnly != 0;         // GPU dispatch
m_ConsumeGpu    = islandGpu != 0 || islandGpuOnly != 0;          // GPU 결과 채택
m_IslandGpuOnly = islandGpuOnly != 0 && !m_IslandCompare;        // oracle 생략

// DiagnoseIslands
//   부호·snapshot 준비 (항상)
//   if (m_IslandGpuOnly && BuildIslandsFromGpu(임시 mirror) 성공) 반영
//   else LabelPatchIslands(...) (+ m_IslandCompare면 기존 비교)
//   확정된 섬 표로 GraphTriangles.Sides, Crossings 준비
```
- 함수 이름은 구현 단계에서 주변 이름에 맞춰 정한다. 새 함수에는 한글 역할 주석을 단다.

## 단계 (시간은 범위 기반 추정)
| 단계 | 내용 | 예상 |
| --- | --- | --- |
| GO-1 | 옵션 `-island-gpu-only`, 내부 플래그 분리. 새 옵션 0이면 동작 불변 | 구현 10~20분 + 리뷰 2~5분 |
| GO-2a | `DiagnoseIslands`에서 부호 준비 / oracle / 비교 / Sides·Crossings 준비를 함수 단위로 분리(동작 불변) | 20~40분 + 리뷰 |
| GO-2b | GPU readback으로 독립 mirror 구성, 검사 순서, 채택 조건, `m_ClassifyGpuReady` | 20~40분 + 리뷰 |
| GO-2c | fallback 사유 로그, MI2 진단 가드 | 15~30분 + 리뷰 |
| GO-3 | `Island-gpu` 타이머, 러너 CSV·요약 열 | 10~20분 + 리뷰 |
| GO-4 | Release 빌드, 검증, 측정, 이 문서에 기록 | 빌드 1~5분, 측정 runner 1회 약 3~4분 × 조합 수 |
- 각 단계는 약 300줄 이내에서 멈추고, 새 Codex 실행으로 구현, 다른 Codex 실행으로 리뷰한다.
- 디스크 여유가 작아 빌드는 Release만 한다. Debug 빌드를 건너뛴 사실은 기록한다.
- Geometry를 건드리지 않으므로 PlaneSlicerTests는 필요 없다. LatticeTopologyTests는 GO-2b 뒤 한 번 돌린다.

## 완료 조건
- 기존 세 조합(off, `-island-gpu 1`, verify)의 동작과 로그가 바뀌지 않는다.
- `-island-gpu-only 1`에서 정상 요청은 `LabelPatchIslands`를 호출하지 않는다(로그로 확인).
- Xbot 1차/2차·CesiumMan 1차/2차에서 gpu-only와 off의 게시 결과(body 수·cap 수·uncapped 거부 여부)가 같다. 다르면 사유를 기록한다.
- `-island-gpu-k 1`로 미수렴을 일으키면 CPU fallback으로 게시되고 사유가 로그에 남는다. ownerReady 요청도 게시된다.
- 같은 장면의 `-island-gpu 1` 비교 모드 불일치 횟수를 기록한다.
- off vs gpu-only의 CPU 판정 시간(LabelPatchIslands 또는 GPU mirror 구성 + RelabelCapLoops)과 `Island-gpu` 시간을 n=3으로 기록한다.

## GO-1 결과

- `SkeletalPatchJob::Submit`에서 `-island-gpu-only`(기본 0)와 네 플래그를 분리했다.
- GO-1에서는 `m_IslandCompare || m_IslandGpuOnly`로 비교용 회수와 `DiagnoseIslands`의 oracle·비교를 유지한다. 새 옵션만 1이면 기존 `-island-gpu 1`과 같은 경로이며 oracle 생략은 GO-2에서 구현한다.
- 검증: Release 빌드 성공(2026-12-01, 샌드박스 밖에서 실행; Codex 샌드박스 안에서는 ThirdParty junction 쓰기 거부로 MSB3073). 디스크 제약으로 Debug 빌드는 생략했다.
- 독립 Codex 리뷰: 런타임 fallback(Poll·DiagnoseIslands)에서 두 플래그가 남는다는 지적 1건. 기존 `m_IslandVerify`도 같은 지점에서 끄지 않았으므로 GO-1은 동작 불변으로 두고 GO-2b에서 처리했다.

## GO-2a 결과
- 부호는 `PrepareIslandSigns`·`PrepareIslandTriangleSigns`, oracle은 `LabelIslandOracle`, 비교는 `CompareIslandDistances`·`CompareIslandGpu`로 분리했다.
- `PrepareIslandCrossings`·`PrepareIslandGraph`·`LogIslandDiagnostics`를 분리하고 `DiagnoseIslands`는 호출 흐름으로 정리했다. 동작·로그·타이머 구간·예외 범위·멤버 갱신 순서는 유지했다.
- 기존 순서 보존을 위해 거리 비교는 부호 타이머 안, 그룹·Crossings는 oracle 전, GraphTriangles.Signs/Available/Patch/Sides는 같은 try 안의 oracle 후·GPU 비교 전으로 유지했다. GPU 전용 mirror·새 fallback 로그는 추가하지 않았다.
- 검증: 원본 블록 대조·`git diff --check` 통과. Release 빌드 성공(샌드박스 밖). 독립 Codex 리뷰 지적 없음.

## GO-2b 결과
- 추가 함수: `BuildIslandsFromGpu`; 세 readback으로 빈 mirror를 구성하며 CPU Scores·JointScores는 비운다.
- 채택 조건: Status·섬 수 → overflow → near → 섬 번호 → Body·SideDefault 범위 → 삼각형 수·표 일관성을 통과한 완성 표만 반영하며, 기존 classify 후속 조건을 유지한다.
- fallback: 준비·한도·Map 실패, 미수렴, near·overflow, vote 미지원과 표 검증 실패는 같은 `DiagnoseIslands` 안에서 `LabelIslandOracle`로 계산하고 한 줄 사유를 남긴다.
- 남은 것: GO-2c 횟수 집계·상세 진단 정리, GO-3 타이머, GO-4 실행 비교·측정과 LatticeTopologyTests; 최소 점수 가드와 adopt 로그는 이번 단계에 포함했다.
- 검증: Release 빌드 성공. Xbot 허벅지 1회(`-cut-perf-quiet 0`)에서 off·gpu-only·`-island-gpu 1` 모두 exit 0, body 수 0/19/52 동일. gpu-only는 `Island GPU-only adopt islands=3`를 남기고 oracle 진단(MI2 island 줄)은 나오지 않았다. 독립 리뷰(Sonnet, Codex 한도 소진): P1·P2 없음.

## GO-2c 결과
- 집계: `BuildIslandsFromGpu`가 매 요청 뒤 `Island GPU-only totals adopt=<n> fallback=<n>` 한 줄과 사유마다 `Island GPU-only reason <name>=<n>` 한 줄씩을 낸다(Printf 256바이트 버퍼 때문에 줄을 나눔). 저장소는 익명 namespace의 `g_IslandGpuOnlyTotals`(프로세스 수명)다. 기존 adopt/fallback 줄은 그대로다.
- 집계는 프로세스 수명 누적이므로 측정은 실행당 1장면 기준으로 읽는다.
- 진단: non-quiet `LogIslandDiagnostics`에서 점수가 빈 섬은 Scores·대표 joint 진단을 건너뛰고 `MI2 island side= tris= body= (gpu-only)` 요약만 남긴다. `MI2 islands=` 줄은 기존 그대로이며 점수가 있는 섬의 출력은 바뀌지 않았다.
- `-island-gpu-k`: 반복 횟수 `m_IslandK`를 줄이면 verify 상태 `status[0]!=0`이 되고 `BuildIslandsFromGpu`가 사유 `not-converged`로 집계·CPU fallback한다(코드 확인만, 수정 없음).
- 검증은 호출자 빌드·실행으로 한다.
- 확인(Claude): Release 빌드 성공. Xbot 허벅지 gpu-only는 `totals adopt=1 fallback=0`, `-island-gpu-k 1`은 `fallback reason=not-converged`·`reason not-converged=1`로 CPU fallback 후 published, 두 실행 모두 body 수 0/19/52·exit 0. 독립 리뷰(Sonnet): P2 Printf 256바이트 초과 위험 → 사유별 한 줄 출력으로 수정.

## GO-3 결과
- `SkeletalPatchJob::Submit`의 GPU 섬 패스(`m_IslandGpu`)에서 `IslandDistanceCS` 설정 직전부터 `m_StatusReadback` 복사 직후까지를 `CutPerf::Gpu "Island-gpu"` 한 쌍으로 잰다. `-whole` 접미사가 없어 러너의 `gpu_sum_ms`(이름이 `-whole`인 항목만 합산)에 더해지지 않으며, `Extract-whole` 안에 중첩된다. 섬 패스가 꺼진 요청은 타이머를 만들지 않는다.
- 러너: 요청별 지표에 `gpu_us_Island-gpu`(마이크로초)를 맨 뒤에 추가했다. 값이 없으면 행이 없다. CPU 쪽 `DiagnoseIslands`는 기존 `cpu_ms_sum_DiagnoseIslands`로 이미 CSV·요약에 나온다.
- 검증은 호출자 빌드·실행으로 한다.
- 확인(Claude): Release 빌드 성공. 러너 `-G0 -N 1 -ExtraArgs "-island-gpu-only 1"`에서 `gpu_us_Island-gpu` 기록(Xbot 1차 1902.6/2차 1856.1 us, CesiumMan 위팔 439.3 us, Xbot 다중 허벅지 1908.6 us). CesiumMan-Spine은 off·gpu-only 모두 uncapped=17로 거절(기존 동작, 회귀 아님)이라 러너가 incomplete로 끝났다. 코드 10줄이라 리뷰는 Claude가 diff로 직접 확인.

## GO-4 결과 (2026-12-01, 이 PC: NVIDIA GeForce MX450, Release)
- 명령: `Run-CutPerf.ps1 -N 3 -Models Xbot,CesiumMan -SkipRender` × ExtraArgs 없음(off) / `-island-gpu-only 1` / `-island-gpu 1`(비교). 세 모드 각 24회 모두 exit 0. Debug 빌드는 디스크 제약으로 생략.
- 게시 결과: Xbot 1차·2차는 세 모드 모두 게시, body 수 0/19/52 동일. CesiumMan은 1차만 게시되고 2차 절단 요청은 세 모드 모두 발생하지 않는다(MASTAT 1건, 기존 장면 동작, 러너는 "cut2 no publish"로 incomplete 표시).
- 비교 모드 불일치: Xbot·CesiumMan 허벅지 모두 `Island GPU vote PASS: mismatch=0`. 미수렴(`-island-gpu-k 1`)은 `not-converged` fallback 후 게시(GO-2c).
- CPU 판정 시간 평균 n=3 (`cut_quiet_gpuOff_full`, ms): `DiagnoseIslands` off → gpu-only — Xbot 1차 1.388 → 0.175, Xbot 2차 0.904 → 0.255, CesiumMan 1차 0.233 → 0.120. gpu-only에서는 `LabelPatchIslands`가 호출되지 않는다(지표 없음). `RelabelCapLoops`는 0.05~0.18 ms로 두 경로 비슷.
- GPU 시간 평균 n=3 (`cut_quiet_gpuOn_full`): `Island-gpu` Xbot 1차 2.70 ms·2차 2.81 ms, CesiumMan 0.71 ms. `gpu_sum_ms` Xbot off 1.77 → gpu-only 6.5~6.7 ms(섬 패스가 들어간 `Extract-whole` 증가분이 `Island-gpu`보다 크다, 원인 미확인), CesiumMan 0.54 → 1.76 ms.
- `TOTAL_request_to_publish`는 같은 모드 안에서도 100~500 ms로 흩어져(프레임 경계·V-Sync) off와 gpu-only 차이를 판단할 수 없다.
- 판단 근거 요약: gpu-only는 요청당 CPU 섬 판정을 약 0.1~1.2 ms 줄이지만, 이 PC에서는 GPU 섬 패스가 0.7~2.8 ms(전체 GPU 합 +1.2~4.9 ms)를 더한다. 기본값(0) 유지·전환 여부는 사용자 결정이다. 다른 PC 측정은 같은 명령으로 반복할 수 있다.

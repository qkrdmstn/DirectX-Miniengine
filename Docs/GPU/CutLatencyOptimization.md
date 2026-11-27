상태: 진행 중 (2026-11-27) — L1~L4 완료 `108977af`(MX450 dframe 4→3, 첫 절단 Xbot 123→67 ms·CesiumMan 140→51 ms, 회귀 6종 PASS); L5 측정 후 되돌림(효과 없음); Debug validation·5060 Ti 재측정 미실시

# 스켈레탈 절단 지연 단축 결정

## 목표
- RTX 5060 Ti에서 스켈레탈 절단 한 번이 요청→게시 약 110 ms, 6프레임(dframe 5)이 걸린다. cutter GPU 자체는 0.12 ms다.
- 지연의 대부분은 CPU 동기 대기, 지연 생성(PSO·버퍼), 프레임 경계를 만드는 검사 순서다. 이 셋을 줄인다.
- 첫 절단과 반복 절단(같은 실행의 second-bone)을 따로 집계해 둘 다 개선한다.
- 절단 결과(기하·스키닝·섬 판정·게시 순서)는 바꾸지 않는다. CPU oracle과 `-island-gpu` 기본값 0도 그대로 둔다.

## 측정 근거 (5060 Ti, 다른 PC)
| 구간 | 값 | 원인 (조사 메모 기준) |
| --- | --- | --- |
| `extract-submitted` CPU | ≈14 ms | `InitializePatch` 등 PSO 최초 생성, 입력 T 기준 최대 용량 버퍼 생성, 초기 업로드 6개마다 `InitializeBuffer→Finish(true)` |
| copy 준비→cut 제출 | +1프레임 | `SkeletalPatchCopy::Update`에서 `m_CutPending` 제출 검사가 추출 `Poll`보다 앞에 있음 |
| 첫 `DiagnoseIslands` | 5.3 ms | quiet에서도 `PatchLog` 인자인 `SafeDiagnosticNodeName`이 먼저 평가되어 첫 호출에 GLB JSON 파싱 (가설) |
| `FinishCutResult` | 28 ms | `BuildPatchSkinVertices` A 9.0·B 2.5 ms(동기 업로드 5개×2, SkinVB 전체 readback) + 미계측 16.7 ms |
| `-island-gpu 1` | 이득 없음 | CPU oracle이 계속 돌고 readback 프레임 수가 같음, 요청 프레임 CPU +7~8 ms |
- 미계측 16.7 ms 후보: `MeshComponent::SetGeometry`(PosedGeometry 생성·mask 정리·collision 재구축), `GeometryRevision::FromGenerated`·`SelectSections`, `m_SkinPatch.reset()`, physics 상태 복사·`QueueBreak`. 코드만으로 확정할 수 없다.
- 프레임 흐름: F0 요청·추출 제출 → F1 추출 회수·copy 준비 → F2 cutter 제출 → F3 cutter 회수·body 분류 제출 → F4 body 회수·skin·`QueueBreak` → F5 break 결과·게시.

## 결정과 이유
1. **계측을 먼저 한다.** 28 ms의 60%가 출처 불명이라, 업로드 묶기 범위를 정하기 전에 `FinishCutResult` 하위 구간에 CPU 타이머를 단다. 동작 변경 없이 측정만 바꾸므로 가장 안전하다.
2. **quiet에서는 섬 상세 로그 루프를 호출자에서 건너뛴다.** `PatchLog` 내부 반환으로는 인자 평가를 막을 수 없다. 결과 생성 계산(`LabelPatchIslands`, 부호·body 판정)은 그대로 두고 이름 조회·대표 joint 탐색만 생략한다.
3. **copy 준비와 cut 제출을 같은 프레임에서 한다.** `m_CutPending` 검사를 추출 회수 뒤로 옮기거나 회수 직후 한 번 더 검사한다. 1프레임(≈16.7 ms)을 줄이는 가장 싼 변경이다. `cutting.IsBusy()` 조건은 유지한다.
4. **PSO·root signature를 시작 시 미리 만든다.** `GpuMeshCutter::Prepare`가 이미 startup에서 하는 방식을 따라, 패치 추출·섬 거리·body 분류/압축·`BuildPatchSkinVertices`용 초기화를 시작 시 호출한다. 첫 절단 비용만 줄인다.
5. **동기 초기 업로드를 Scene 쪽에서 묶는다 (Core 수정 없음).** `SkeletalPatchJob::Submit`과 `BuildPatchSkinVertices`의 작은 업로드를 같은 command context의 `LinearAllocator` 업로드 + `CopyBufferRegion`으로 바꿔, 제출 fence 하나로 합친다. `CommandContext::InitializeBuffer`는 다른 샘플이 쓰므로 건드리지 않는다.
6. **후속(이 문서 범위 밖):** SkinVB bounds GPU 계산으로 전체 readback 제거, 요청별 버퍼 풀, readback 병합, body 회수·break 게시 같은 프레임화. L1 결과를 보고 별도 결정 문서로 다룬다.
- 기각: `-island-gpu 1` 기본화(측정상 이득 없음). Core `InitializeBuffer` 비동기 오버로드(영향 범위가 샘플 전체).

## 인터페이스 골격
```cpp
// CutPerfLog.h: 기존 CPU 타이머 이름만 추가 (새 API 없음)
//   FinishCutResult-select-sections, -set-geometry, -piece-skin-A/B, -skin-reset, -queue-break
//   DiagnoseIslands-name-lookup
// ModelViewer.cpp: 측정용 명령줄 -vsync 0 → Display 의 Timing/VSync(s_EnableVSync) 를 끈다.

// SkeletalPatchCopy.cpp
void SkeletalPatchCopy::Update(...)
{
    // 추출 회수·copy 준비 (기존)
    // m_CutPending && !cutting.IsBusy() 이면 같은 프레임에 cut 제출 (L3)
}
static void PrewarmSkeletalCutPipelines();   // 시작 시 1회, 각 Initialize* 호출 (L4)

// 업로드 묶기 (L5): 작은 정적 버퍼는 초기 데이터 없이 Create 후 같은 context에서 복사
void UploadInto(GraphicsContext& ctx, GpuBuffer& dst, const void* data, size_t bytes);
```
- `UploadInto`는 `ctx.ReserveUploadMemory` + `CopyBufferRegion` + 상태 전환만 한다. 업로드 메모리 수명은 기존 `LinearAllocator` fence 재사용에 맡긴다.

## 단계 목록
시간은 측정값 기준: Codex 리뷰 2~5분(측정). L1 실측: Release 빌드 171초, `Run-CutPerf.ps1 -N 10 -SkipRender` 778초(13분), 회귀 6종 합계 약 30초. 각 단계 구현 후 Codex 리뷰 → 사용자 확인·커밋.

| 단계 | 개념 | 변경 범위 (≈300줄 이내) | 기대 효과 | 시간 |
| --- | --- | --- | --- | --- |
| L1 | 계측 | `FinishCutResult` 하위 6구간·`DiagnoseIslands-name-lookup` 타이머, `-vsync 0` 명령줄, runner가 첫/반복 절단을 나눠 집계 | 효과 0, 16.7 ms 정체 확인 | 구현+리뷰 2~5분 + 빌드·측정(L1에서 측정) |
| L2 | quiet 이름 조회 생략 | `DiagnoseIslands` 상세 로그 루프를 `CutPerf::Quiet()`로 감쌈 | 첫 절단 ≈4~5 ms | 리뷰 2~5분 + 빌드·측정 |
| L3 | 같은 프레임 제출 | `SkeletalPatchCopy::Update` 검사 순서 | 1프레임(≈16.7 ms) | 리뷰 2~5분 + 빌드·측정 + Release 회귀 |
| L4 | PSO 미리 만들기 | 각 `Initialize*`를 startup에서 호출 | 첫 절단 extract CPU 일부 | 리뷰 2~5분 + 빌드·측정 |
| L5 | 업로드 묶기 | `SkeletalPatchJob::Submit`, `BuildPatchSkinVertices` 초기 업로드 | 첫/반복 extract·skin 동기 대기 | 리뷰 2~5분 + 빌드·측정 + Release 회귀 |
- L1 결과로 16.7 ms가 L5 밖(예: `SetGeometry`)에 있으면 L5 범위를 사용자와 다시 정한다.
- L3·L5는 `SkeletalPatchCopy.cpp`, L1은 `ModelViewer.cpp`도 건드린다. ST 세션이 같은 파일을 쓰는 동안 시작하지 않는다.

## 완료 조건
- 측정: 이 PC(MX450)에서 단계마다 Release 빌드 후 `Tools/CutPerf/Run-CutPerf.ps1 -N 10`(quiet GPU timer OFF 설정)을 실행하고, `CutPerfSummary.csv`·raw cut-perf log의 `TOTAL_request_to_publish`, `frames_spanned`(=`published` MARK의 `dframe`), `extract-submitted`·`FinishCutResult` CPU를 이전 단계와 비교해 이 문서에 기록한다.
- 5060 Ti: L3·L5 뒤 `Pack-CutPerf.ps1` 패키지로 사용자가 다른 PC에서 측정한다. vsync ON 1회, `-ExtraArgs "-vsync 0"` 1회.
- 목표 (5060 Ti, 반복 절단): vsync ON `frames_spanned ≤ 4`(≈≤70 ms), vsync OFF `TOTAL_request_to_publish ≤ 50 ms`. 첫 절단은 목표 없이 감소량을 기록한다.
- 정확성: 각 단계 후 기존 Release 회귀(SP7e2·RS·AR4·MI4)가 이전과 같은 PASS/FAIL이고, 절단 결과 checksum·삼각형 수가 착수 전(base)과 같다. D3D12 validation ERROR 0 (Debug 1회, L3·L5).
- `-island-gpu 1`·CPU oracle·verify 동작과 기본값이 바뀌지 않는다.
- 문서: 단계마다 이 `상태:` 줄과 `Docs/README.md` 행을 갱신한다.

## L1 검증 기록 (2026-11-27)
- `FinishCutResult`의 일반 2-body 경로에 하위 CPU 타이머를 추가했다. 기하 선택·교체 순서와 skin 생성·해제·break 제출 순서는 유지한다. 다중 몸체 helper 내부는 변경하지 않았다.
- `DiagnoseIslands` 상세 루프는 quiet에서도 계속 실행하며 이름 조회 포함 시간을 기록한다. L2~L5는 적용하지 않았다.
- `ModelViewer::Startup`의 `-vsync` 정수 옵션을 `Display::SetVSyncEnabled`로 기존 `Timing/VSync`에 연결했다. 생략 시 기본값은 유지한다.
- runner는 실행 내 REQUEST 순서로 기존 cold/warm 라벨을 부여한다. 기존 CSV 열과 CPU 합계·횟수·평균 집계를 유지한다.
- PowerShell 구문 검사 및 합성 로그(요청 ID 7·12)의 요청 순서·전체 시간·프레임 수·새 타이머 7개 합계/횟수/평균 검증 PASS.
- VS Developer PowerShell에서 지정된 Release/Windows MSBuild 명령 성공: 오류 0, 경고 278, 외부 Stopwatch 171.10초(MSBuild 표시 169.58초).
- MX450 Release `Run-CutPerf.ps1 -N 10 -SkipRender`(vsync ON), quiet GPU timer OFF·full, 평균 ms:

| 모델·절단 | TOTAL | dframe | extract 제출 | cut 제출 대기 | FinishCutResult | skin A | skin B | set-geometry | name-lookup |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Xbot 첫 | 123.2 | 4.1 | 17.2 | 10.3 | 35.9 | 26.6 | 6.3 | 2.6 | 19.2 |
| Xbot 반복 | 84.1 | 4.0 | 10.2 | 18.0 | 19.0 | 8.4 | 7.9 | 2.3 | 1.0 |
| CesiumMan 첫 | 139.6 | 4.0 | 37.3 | 16.6 | 36.5 | 26.9 | 6.9 | 2.2 | 2.2 |
| CesiumMan 반복 | 71.3 | 3.8 | 7.2 | 15.5 | 12.8 | 5.3 | 5.6 | 1.5 | 1.1 |
- 판정: `FinishCutResult`는 skin A+B와 set-geometry로 거의 전부 설명된다(select-sections·skin-reset·queue-break 합 0.4 ms 미만). 5060 Ti의 미계측 16.7 ms에 해당하는 것은 **첫 절단 A 조각의 `BuildPieceSkin`**(첫 26.6 vs 반복 8.4 ms; 첫 호출의 root/PSO·경계 플래그 준비로 추정)이다. 따라서 L4 미리 만들기에 `BuildPatchSkinVertices` 초기화를 포함하고, L5 범위(추출·skin 업로드)는 그대로 둔다.
- 이름 조회: Xbot 첫 절단 19.2 ms(반복 1.0 ms)로 예상(4~5 ms)보다 크다. L2 효과는 Xbot 첫 절단에서 가장 크다.
- 이 PC에서는 dframe이 4로, 5060 Ti 측정(5)보다 1 작다. 5060 Ti 재측정으로 확인한다.
- vsync OFF(`-ExtraArgs "-vsync 0"`, Xbot, N=3): 첫 105.1 ms, 반복 62.3 ms. only-target 설정은 vsync OFF에서 두 번째 요청 전에 `-physics-query-exit 480`으로 종료되어 runner가 incomplete로 끝난다(runner 한계; L3 전에 보완 여부 판단).
- 회귀 6종(Release, `-debug 0`): SP6, SP7·SP7e2, BC-12a, BC-12b, AR4, rig-bone-cut 모두 종료 코드 0·최종 PASS. `SP6-SkeletalPatchChecks.log`의 AF/LB 진단 `result=FAIL`(face 0개 inf)·MI4d2 `missing real loop`은 기존 결함 줄이다. 타이머만 추가한 변경이라 base 빌드 대조는 하지 않았다.

## L2 검증 기록 (2026-11-27)
- `DiagnoseIslands` 섬별 상세 로그 루프와 `LogCutResult`의 SP6 이름 조회를 `CutPerf::Quiet()`일 때 건너뛴다. 결과 계산·non-quiet 로그는 그대로(Codex 리뷰 문제 없음). Release 증분 빌드 31.5초.
- MX450 `-N 10`(vsync ON) L1→L2: `DiagnoseIslands` Xbot 첫 19.6→0.4 ms, 반복 1.5→0.4 ms; CesiumMan 첫 2.3→0.1 ms. name-lookup 0.
- TOTAL: Xbot 첫 123.2→112.3, 반복 84.1→70.9; CesiumMan 첫 139.6→87.4(L1에 591 ms 이상치 1회), 반복 71.3→60.2 ms. dframe 변화 없음(4.0~4.1, CesiumMan 반복 3.6). vsync 경계 때문에 TOTAL 변화는 CPU 절감량과 1:1이 아니다.
- 회귀 6종 Release 모두 종료 코드 0.

## L3 검증 기록 (2026-11-27)
- `SkeletalPatchCopy::Update`의 제출 블록을 `submitPendingCut` 람다로 묶어 기존 위치(Busy로 남은 요청 재시도)와 `copy-prepared` 직후에서 호출한다. pending을 먼저 소비해 중복 제출이 없다. cutter 입력은 revision Data·CPU section frames라 같은 프레임 제출에 빠진 입력이 없다(Codex 리뷰 문제 없음). Release 증분 빌드 43초.
- MX450 `-N 10`(vsync ON) L2→L3, dframe: Xbot 첫 4.1→3.1, 반복 4.0→3.0; CesiumMan 첫 4.0→3.0, 반복 3.6→3.0. `cut_submit_wait` Xbot 반복 17.4→6.0, CesiumMan 반복 12.9→2.5 ms.
- TOTAL: Xbot 첫 112.3→98.6, 반복 70.9→73.6; CesiumMan 첫 87.4→84.8, 반복 60.2→51.9 ms. Xbot 반복은 이번 실행에서 다른 CPU 구간이 모두 늘어(extract 9.6→14.0, body 제출 5.8→8.9, finish 15.2→17.8 ms; L3와 무관한 구간) 프레임 감소가 상쇄됐다. 기기 상태 편차로 보고 5060 Ti 재측정으로 확인한다.
- 회귀 6종 Release 모두 종료 코드 0, 진단 FAIL 줄 종류·수(21)는 L1과 같다. 디스크 여유(16 GB) 때문에 Debug validation 실행은 생략했다.

## L4 검증 기록 (2026-11-27)
- `PrewarmSkeletalCutPipelines`를 `ModelViewer::Startup`(device·`Renderer::Initialize`·모델 로드 뒤)에서 한 번 호출한다. 추출·섬 거리/UF/번호/투표·body 분류(CPU/GPU)·압축·`BuildPatchSkinVertices` root/PSO와 생성 표면·cap 렌더 PSO를 만든다. 버퍼·GPU 제출 없음, lazy 경로와 플래그 공유(Codex 리뷰 문제 없음). Release 빌드 92.6초.
- 시작 비용: `Prewarm-skeletal-cut` 30~33 ms (MX450).
- MX450 `-N 10`(vsync ON) L3→L4, 첫 절단: Xbot TOTAL 98.6→67.2, extract 제출 18.1→7.5, body 제출 13.9→7.3, finish 35.4→18.3, skin A 26.4→8.6 ms; CesiumMan TOTAL 84.8→51.4, extract 21.2→6.8, finish 25.3→10.0 ms. 첫 절단이 반복 절단(Xbot 63.5, CesiumMan 50.8 ms)과 거의 같아졌다. dframe 3 유지.
- 판정: L1에서 찾은 첫 A skin 추가 비용은 PSO 최초 생성이었다. 남은 skin 비용(반복 A 6.7 ms)은 업로드 5회·SkinVB readback 대기로 L5 대상이다.
- 회귀 6종 Release 모두 종료 코드 0, 진단 FAIL 줄 21(L1과 같음).

## L5 검증 기록 (2026-11-27, 사용자 결정으로 되돌림 — 코드 미반영)
- `SkeletalPatchJob::Submit` 6개, `BuildPatchSkinVertices` A/B 각 5개 초기 업로드를 `UploadInto`(ReserveUploadMemory+CopyBufferRegion, 소비 context)로 옮겼다. Core 수정 없음, 크기·형식·상태 동일, `BuildPatchSkinVertices-upload-wait` 타이머 제거(Codex 리뷰 문제 없음). Release 빌드 97.4초.
- MX450 `-N 10` L4→L5: TOTAL Xbot 첫 67.2→70.7, 반복 63.5→74.2; CesiumMan 첫 51.4→59.8, 반복 50.8→56.3 ms. dframe 3 유지. skin A+B Xbot 반복 13.4→14.6, CesiumMan 8.0→9.0 ms.
- 판정: 업로드 대기 타이머(L4 Xbot 7.2 ms)는 사라졌지만 skin 전체 시간은 줄지 않았다. 그 타이머 구간의 실제 비용은 GPU 대기가 아니라 같은 구간의 버퍼 생성 등으로 추정한다. 이 PC에서는 L5 효과가 측정되지 않는다(TOTAL 증가는 L3와 같이 무관 구간 편차 포함).
- 회귀 6종 Release 종료 코드 0, 진단 FAIL 줄 21(L1과 같음). D3D12 validation(`-debug 1` DBWIN 캡처)은 미실시.
- 결정: 효과가 측정되지 않아 L5 코드를 되돌렸다. 남은 skin·추출 비용은 요청별 버퍼 생성으로 보이며, 버퍼 풀·SkinVB readback 제거는 결정 6의 후속 결정 문서로 다룬다.

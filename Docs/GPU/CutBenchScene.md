상태: 완료 — CB-1a dda9bca1, CB-1b 489f729b, CB-2a 72e9ba6a, CB-2b be7caf7d, CB-3a faa78a70, CB-3b(이 커밋: 측정 기록, -Resume, 대기 표시)

# 절단 경로 전체 성능 측정 씬 결정

## 목표
- 스켈레탈 절단 요청 하나의 **요청부터 최종 게시(또는 최종 거절)까지 전체 경로**를 잰다. 재시도가 있으면 재시도까지 포함한다.
- 다른 PC에서도 같은 측정을 한다. 직접 빌드한 exe에 명령 인수를 주거나 패키지 스크립트 한 줄로 실행한다.
- 결과는 기기 정보와 함께 텍스트 파일 하나로 남긴다.
- 카메라는 고정한다([[디버깅 씬 카메라 고정]]).

## 현재 상태 (조사·리뷰 요약)
- `-cut-perf-log <파일>`(CutPerfLog.h)은 CPU 구간(`CutPerf::Cpu`), 표식(`CutPerf::Mark`), GPU 구간(`CutPerf::Gpu`)을 메모리에 모은다. 버퍼가 256 KiB를 넘으면 그 자리에서 flush한다. 측정 중 I/O가 0은 아니다.
- 게시까지의 경과는 이미 `MARK stage=published`로 남는다. `Run-CutPerf.ps1`의 `Get-StageMetrics`는 이를 `TOTAL_request_to_publish`로 보고한다.
- 빠진 것은 다음 셋이다. 셋 다 quiet에서는 PatchLog(`WritePatchLogSafely`)와 함께 사라진다.
  - 재시도·거절을 포함한 **최종 종료** 요약
  - 최종 거절 사유
  - 논리 요청 ID
- 재시도는 `Request()`를 다시 부른다. `BeginRequest()`가 perf ID를 올리고 타이머를 초기화한다. quiet에서는 `m_Retry.Index`·`FirstMs` 갱신도 건너뛴다.
- 요청의 공통 종료 지점은 `SkeletalPatchCopy::Update`의 `m_Completed && !m_RequestId` 블록이다. 이 블록은 `m_Retry`를 초기화하기 전에 온다.
  - `FinishRejectedRequest`는 `Scheduled=true`인 중간 Missing 거절에서도 불린다.
  - `m_Completed`는 물리 게시를 기다리는 동안에도 true이다.
- `-island-gpu 1`은 GPU 분류에 검증 작업을 더한다. 게이트가 실패하면 CPU 분류로 폴백한다.
- 엔진에는 창·렌더 해상도 인수가 없다. 둘 다 기본 1920×1080이고 VSync는 기본 켜짐이다.
- `-cut-perf-focus 0`은 자동 초점만 끈다. 마우스 입력으로는 카메라가 여전히 움직인다.
- `Run-CutAnywhere.ps1` 사례 표의 21건에는 다른 성격의 사례가 섞여 있다.
  - 07·08: 한 프로세스에서 세 번 자르는 연속 절단
  - 09·10: Missing 주입과 재시도 시험
  - 11: 거절이 기대 결과
- `Pack-CutPerf.ps1`는 GLB/MINI 5쌍, 텍스처, DLL, `Run-CutPerf.ps1`을 담는다. 패키지 모드는 git 없이 동작하고 README는 `-ExecutionPolicy Bypass`를 쓴다.

## 결정

### 1. 비교 변형은 지금 있는 두 경로다. 실제로 쓴 경로를 함께 기록한다
- `cpu-island`(`-island-gpu 0`)와 `gpu-island`(`-island-gpu 1`)를 비교한다. 새 CPU 전용 백엔드는 만들지 않는다. 측정 씬 범위를 넘기 때문이다.
- 표본마다 실제 분류 경로를 남긴다.
  - `island=cpu|gpu|gpu-fallback`
  - `fallback_reason=`
- gpu-island 표의 비율은 `island=gpu`인 표본만으로 계산한다. 폴백 표본 수는 따로 보고한다.
- GO(GPU 전용 섬 판정)는 병합된 뒤에 세 번째 변형으로 넣는다.

### 2. 한 실행 = 미리 정한 요청 하나. 사례는 별도 목록으로 고정한다
- bench 사례는 기대 결과가 `published`이고 요청이 1회인 사례만 미리 열거한다.
  - CesiumMan: 01 both-thighs, 02 waist, 03 spine-arms, 04 shoulder, 05 knee, 06 hand
  - Xbot: 01, 02, 03
  - 표에 넣기 전에 CB-2b 첫 실행에서 cpu-island 기준으로 게시되는지 확인한다. 게시되지 않으면 목록에서 빼고 그 사실을 문서에 적는다. 관측한 뒤에 몰래 고르지 않는다.
  - CB-2b 확인 결과: CesiumMan 04 shoulder·06 hand는 owner 인수에서 cpu-island도 매번 `rejected "P=0 pending"`이라 뺐다. bench는 7사례이다.
- 연속 절단(07·08), 주입(09·10), 기대 거절(11)은 bench에서 뺀다. 정확성 검증은 계속 CutAnywhere가 맡는다.
- 측정 중 거절은 게시 통계에 섞지 않는다. 사례별 거절 수와 사유만 따로 보고한다.
- 매 반복은 새 프로세스로 띄운다. 이 표본이 재는 것은 "프로세스 첫 사용 비용(PSO·버퍼 생성 포함), OS·드라이버 캐시는 따뜻할 수 있음"이다.
- 사례마다 warm-up 1회를 먼저 돈다. 결과는 보존하되 통계에서는 뺀다.
- 변형 순서는 반복마다 번갈아 바꾼다(cpu→gpu, gpu→cpu).

### 3. exe 쪽: 논리 요청 단위의 `CUTEND` 줄 하나
- `MultiRetryState`에 세 값을 더한다. 셋 다 quiet에서도 갱신한다. 숫자 대입뿐이라 비용이 거의 없다.
  - `LogicalId`: 첫 `Request()`에서만 증가하고 재시도에서는 유지한다.
  - `FirstMs`
  - `FinalReason`: `StoreRejectionReason`이 마지막으로 저장한 사유
- `CUTEND`는 `Update`의 공통 종료 블록에서 `m_Retry` 초기화 직전에 한 번만 찍는다.
  - 다음 재시도가 예약된 상태(`Scheduled`)이거나 물리 게시를 기다리는 중이면 찍지 않는다.
  - 형식: `CUTEND req=<LogicalId> outcome=published|rejected reason="<FinalReason>" attempts=<n> total_ms= first_ms= retry_ms= frames=<요청~종료 프레임 수> island=<경로> fallback_reason=<...> log_flushes=<요청 중 flush 수> camera_moved=<0|1>`
- `CUTEND`는 `-cut-perf-log`가 켜져 있을 때만 `CutPerf::Log`로 남는다. 그래서 quiet에서도 남는다.
- `camera_moved`는 요청 시작과 종료 때 카메라 변환을 비교한 값이다. 1인 표본은 스크립트가 무효로 처리한다.
- 로그 머리에 기기·실행 정보 줄을 1회씩 쓴다.
  - `MACHINE gpu="<DXGI 설명>" umd=<CheckInterfaceSupport(IDXGIDevice)> vram_mb=`
  - `MACHINE cpu="<cpuid 브랜드>" logical=`
  - `MACHINE os=<RtlGetVersion>`
  - `DISPLAY client=<w>x<h> render=<w>x<h> vsync=<0|1> refresh_hz=`
  - `BUILD config= commit= dirty=`
- `BUILD`의 커밋은 빌드 이벤트가 만든 `BuildInfo.h`(생성 파일, git 제외)에서 읽는다. git이 없으면 `unknown`이다.
- commit=unknown이면 PowerShell 프리빌드가 막힌 것이므로 Rebuild한다.
- 해상도 인수는 새로 만들지 않는다. 기본값(1920×1080)을 쓰고 실제 값을 기록한다. 이유: 엔진 공용 코드를 건드리지 않고도 기기 간 차이를 결과 파일에서 확인할 수 있다.

### 4. 계측 정책
- 총지연 표는 `-cut-perf-gpu 0`으로 잰다. GPU timestamp 쿼리·리드백이 지연에 섞이지 않게 하기 위해서다.
- 단계별 GPU 표(clip/boundary/cap/finalize, cutter_gpu)는 `-cut-perf-gpu 1`로 따로 잰다. 반복 수는 같고 표본은 섞지 않는다.
- 두 설정의 총지연 p50 차이를 결과 파일에 "계측 오버헤드"로 적는다.
- 총지연은 프레임 폴링으로 관측한 경과 시간이다. VSync·주사율에 따라 달라지므로 `frames`와 `DISPLAY` 줄을 함께 보고하고, GPU 실행 시간과 구분해서 쓴다.
- `log_flushes>0`인 표본은 표시해서 남긴다.

### 5. 스크립트: `Tools/CutPerf/Run-CutBench.ps1`
- 공유 사례 정의 `Tools/CutPerf/CutCases.ps1`로 옮길 것:
  - `$Unit`, `$Diag`, `$Cells`
  - `Get-PlaneText`, `New-PlaneList`
  - 사례 표
- 이 이동은 동작을 바꾸지 않는다. `Run-CutAnywhere.ps1`이 이 파일을 dot-source한다.
- 매 실행 인수:
  - 사례 인수와 변형 인수
  - `-cut-perf-log <파일> -cut-perf-quiet 1 -cut-perf-focus 0 -cut-perf-gpu 0|1`
  - `-ma-comp-owner 1 -ma-comp-extract 1 -cap-loop-local-cross 1`
  - `-ExtraArgs`로 인수를 덧붙일 수 있다.
- 사례 집합:
  - `-Set bench`: §2 목록
  - `-Set quick`: CesiumMan 01·02와 Xbot 01
- 통계는 사례×변형×구간마다 `n mean p50 p95 max`를 낸다.
- 출력 `CutBenchResult.txt`:
  1. 스키마 `cutbench 1`, 날짜, MACHINE·DISPLAY·BUILD 줄, 인수, 전원 계획
  2. 요약: 사례별 cpu/gpu total p50과 비율. gpu 비율은 `island=gpu` 표본 수 n과 함께 적는다.
  3. 상세: `case variant gpu_timers stage n mean p50 p95 max`
  4. 무효·실패 목록:
     - 시간 초과, 크래시, 0이 아닌 종료 코드
     - `CUTEND` 누락·중복
     - 거절과 사유
     - `camera_moved=1`, 폴백, `log_flushes>0`
- 원시 로그·CSV·warm-up 로그는 출력 폴더에 남긴다.
- 실행 일부가 실패해도 이미 얻은 결과는 쓴다.
- 기본 출력 폴더는 저장소 밖이다(`%TEMP%\CutBench\<시각>`, 패키지에서는 `out\`).
- 종료 코드:

  | 코드 | 뜻 |
  | --- | --- |
  | 0 | 전부 유효 |
  | 1 | 일부 무효·실패(결과 파일은 씀) |
  | 2 | exe·자산 없음 |
  | 3 | 인수 오류 |
  | 4 | 결과 파일 쓰기 실패 |

### 6. 다른 PC에서 실행
- 패키지 루트 기준으로 실행한다: `powershell -ExecutionPolicy Bypass -File .\Run-CutBench.ps1 [-Set quick] [-N 10]`.
  - 패키지 README는 패키지 안 경로만 쓴다.
  - 스크립트는 기존 `bin/work` 감지를 그대로 쓴다.
- 직접 빌드한 경우: 저장소에서 `Tools\CutPerf\Run-CutBench.ps1`을 실행한다.
- exe만 쓰는 경우: `ModelViewer.exe <사례 인수> -cut-perf-log out.txt -cut-perf-quiet 1`을 실행하면 MACHINE·DISPLAY·BUILD·CUTEND 줄이 든 텍스트가 나온다.

## 단계
| 단계 | 내용 | 예상 변경 | 예상 시간 |
| --- | --- | --- | --- |
| CB-1a | `LogicalId`·`FirstMs`·`FinalReason`을 quiet에서도 갱신, 공통 종료 블록의 `CUTEND`(island·flush·frames·camera) | exe ~180줄 | 구현 15분, 리뷰 5분, Release 빌드 1분, CutAnywhere 확인 7분 |
| CB-1b | MACHINE·DISPLAY·BUILD 머리줄, BuildInfo.h 생성 | exe ~150줄 | 구현 15분, 리뷰 5분, 빌드 1분 |
| CB-2a | `CutCases.ps1` 추출(동작 불변) | 스크립트 ~250줄 이동 | 구현 10분, 리뷰 5분, CutAnywhere 전후 비교 7분×2 |
| CB-2b | `Run-CutBench.ps1` 반복·교대·통계·무효 판정·출력·종료 코드 | ~300줄 | 구현 20분, 리뷰 5분, quick 실행(시간은 실측 후 기록) |
| CB-3 | Pack 포함, 패키지 README, 저장소 밖 압축 해제 스모크 테스트, 이 PC `-Set bench -N 10` 측정과 기록 | ~60줄 + 측정 | 측정 시간은 CB-2b의 quick 실측으로 다시 계산 |

## 완료 조건
- CB-2a 전후 `Run-CutAnywhere.ps1`(owner 인수)의 PASS/FAIL/REJ 수와 사례별 결과가 같다.
- quiet 0·1 모두에서 논리 요청마다 `CUTEND`가 정확히 한 줄 나온다.
  - CesiumMan 10(재시도)에서는 `attempts=2`, `req`는 1개, total ≥ first + retry이다.
  - CesiumMan 11(기대 거절)에서는 `outcome=rejected`이고 사유가 HUD 사유와 같다.
- `-cut-perf-log`가 없으면 출력과 동작이 바뀌지 않는다. 회귀 8건이 PASS이다.
- `Run-CutBench.ps1 -Set quick -N 3`이 이 PC에서 종료 코드 0과 `CutBenchResult.txt`를 낸다. 머리에는 GPU·드라이버·CPU·OS·해상도·VSync·커밋이 있다.
- exe 경로를 일부러 틀리게 주면 종료 코드 2이다. 실행 하나를 강제 종료하면 종료 코드 1이 나오고 나머지 결과는 남는다.
- 패키지를 저장소 밖 폴더에 풀어 git 없이 `-Set quick -N 1`이 끝난다.
- 이 PC 측정은 `-Set bench -N 10` 표와 해석 3줄 이내로 이 문서 "측정" 절에 남긴다. gpu 비율에는 `island=gpu` 표본 수를 함께 적는다.

### 완료 조건 점검 (2026-12-02)
- CB-2a 전후 CutAnywhere 비교: 충족(CB-2a 검증).
- `CUTEND` 한 줄 조건(CesiumMan 10·11 포함): 충족(CB-1a 검증).
- `-cut-perf-log`가 없을 때 동작 불변, 회귀 8건: 충족(CB-1a·CB-1b 검증).
- quick N=3 종료 코드 0과 머리줄: 충족(CB-2b 검증).
- 틀린 exe → 2, 실행 하나 강제 종료 → 1: 충족(CB-2b 검증).
- 패키지를 저장소 밖에 풀어 git 없이 quick N=1 실행: 충족.
  - `%TEMP%\CutBenchPkg`에서 PATH의 git을 뺀 채 실행했다.
  - 종료 코드 0, `BUILD commit=faa78a70 dirty=0`이었다.
- 이 PC bench N=10 기록: 충족(아래 "측정" 절).

## 측정
### 이 PC (2026-12-02, `-Set bench -N 10`, %TEMP%\CutBench\bench10)
- 기기: MX450(umd 32.0.15.9186), i5-1135G7(8 논리), Windows 10.0.19045.
- 화면: render 1920×1080, VSync 1, 60 Hz.
- 빌드: `BUILD commit=faa78a70 dirty=0`.
- 결과: 종료 코드 0, 238회 모두 유효.
- 다른 프로세스: 이어 잰 34회에서는 다른 ModelViewer·MSBuild가 0회였다.
  - 재개로 읽은 204회는 첫 실행의 관측 값이 결과 파일에 남지 않는다.
  - 다만 사례 묶음마다 잠금을 잡았으므로 메인 세션 실행과 겹치지 않았다.
- 진행: 메인 세션 CA-7b 검증에 GPU를 양보하려고 Xbot-02 묶음 뒤 멈췄다(10:21~10:28). 이후 `-Resume`으로 Xbot-03만 이어 쟀다.
- 아래 표는 total_ms이다. GPU 타이머는 끈 측정이고, warm-up을 뺀 n=10이다.
- gpu-label 열은 모든 표본이 `gpu-fallback(owner-cpu-classify)`이다. `island=gpu` 표본은 0개라 gpu-only 비율은 없다.

| 사례 | cpu-island p50 / p95 | gpu-label p50 / p95 | gpu/cpu (n, island=gpu) | frames p50 |
| --- | --- | --- | --- | --- |
| CesiumMan-01 both-thighs | 91.9 / 112.0 | 106.2 / 134.8 | 1.16 (10, 0) | 3 |
| CesiumMan-02 waist | 85.3 / 99.0 | 104.7 / 128.9 | 1.23 (10, 0) | 3 |
| CesiumMan-03 spine-arms | 90.0 / 145.9 | 102.8 / 129.6 | 1.14 (10, 0) | 3 |
| CesiumMan-05 knee | 85.7 / 119.6 | 96.9 / 122.5 | 1.13 (10, 0) | 3 |
| Xbot-01 both-thighs | 172.5 / 216.1 | 188.4 / 305.1 | 1.09 (10, 0) | 3 / 4 |
| Xbot-02 waist | 166.5 / 823.6 | 190.6 / 528.1 | 1.15 (10, 0) | 3 |
| Xbot-03 spine-arms | 132.5 / 162.3 | 165.2 / 230.4 | 1.25 (10, 0) | 3 |

해석:
- GPU 셰이더 시간의 합은 1 ms 미만이다. 총지연은 메인 스레드 CPU 처리와 프레임 경계에서 결과를 회수하는 3번의 대기가 정한다.
  - CPU 처리: `Submit`, `ClassifyCutBodies`, `BuildPatchSkinVertices`와 그 동기 업로드 대기.
  - CesiumMan-01을 GPU 타이머 켠 측정으로 나누면 CPU 약 85 ms, 대기 약 20 ms이다.
- gpu-label이 1.09~1.25배 느린 것은 GPU 섬 라벨을 추가로 만드는 비용 때문이다(Extract 0.06→0.3~1.2 ms와 그 회수). 분류는 owner 경로라 여전히 CPU에서 한다.
- Xbot이 CesiumMan의 1.5~2배인 이유는 정점 수에 비례하는 CPU 작업이다. Xbot-02의 p95 824 ms는 단발 지연이다.
  - 계측 오버헤드(g1−g0 p50)는 -2~130 ms로 흔들려 신뢰하기 어렵다.

### 다른 PC 참고 (2026-12-02, `-Set quick -N 1`)
- 기기: RTX 5060 Ti, Ultra 9 285K, Windows 10.0.26200, 59 Hz VSync.
- total p50:
  - CesiumMan-01: cpu-island 82.7 ms, gpu-label 88.3 ms
  - CesiumMan-02: cpu-island 80.5 ms, gpu-label 79.1 ms
  - Xbot-01: cpu-island 89.4 ms, gpu-label 91.9 ms
  - 셋 다 4프레임이다.
- 그 PC의 머리줄은 `BUILD commit=unknown`이었다. 빌드 전 단계가 git을 읽지 못한 것이다. bench N=10 결과는 아직 받지 않았다.

### 운영 메모
- `-Resume`: 같은 `-OutDir`에 CUTEND가 든 raw 로그가 있으면 다시 실행하지 않고 읽는다. 묶음 사이에 멈춘 측정을 이어 갈 때 쓴다.
- 기다리는 동안 이유를 30초마다 출력한다(`waiting: ...`).
  - 다른 PC에서 쉬고 있는 `/nodeReuse` MSBuild가 1초 사이 CPU를 조금 써서 무한 대기한 일이 있었다.
  - 그래서 CPU 증가가 0.1 s를 넘는 MSBuild만 활성으로 센다.

## CB-1a 검증 (2026-12-01, %TEMP%\CB1a-Verify)
- Release 빌드 PASS, 회귀 8/8 PASS.
- 5개 사례 × (quiet 0, quiet 1, quiet 1 + `-island-gpu 1`)에서 논리 요청마다 `CUTEND`가 정확히 한 줄이다(총 21줄).
  - CesiumMan 07(연속 3회): 3줄, 2번째는 `rejected "P=0 pending"`.
  - CesiumMan 10(Missing 재시도): `attempts=2` 한 줄, first_ms는 MASTAT 첫 거절 값과 같다.
  - CesiumMan 11(기대 거절): `rejected "Incoming not OK"`, total_ms가 MASTAT과 같다(0.530).
- 게시 요청의 total_ms는 MASTAT보다 0.4~3 ms 크다. CUTEND는 공통 종료 블록에서 잰다.
- 해석 주의: owner 경로(`-ma-comp-owner 1`)는 `ClassifyCutBodies`에 CPU 분류를 강제한다. 그래서 `-island-gpu 1`이어도 대부분 `island=gpu-fallback fallback_reason=owner-cpu-classify`이다(GPU 섬 라벨 + CPU 분류). 21줄 중 `island=gpu`는 1줄이었다.
  - CB-3 결과표는 이 변형을 "gpu-label"로 부르고, island 값별 표본 수를 함께 적는다.
- 준비 단계 조기 거절은 다음 Update, 다음 요청, Reset 중 먼저 오는 곳에서 `rejected`로 한 줄 남긴다. Reset으로 끊긴 진행 중 요청만 `aborted`이다.

## CB-1b 검증 (2026-12-01)
- Release 빌드 PASS, 회귀 8/8 PASS. 이 PC 머리줄 예:
  - `MACHINE gpu="NVIDIA GeForce MX450" umd=32.0.15.9186 vram_mb=1906`
  - `MACHINE cpu="11th Gen Intel(R) Core(TM) i5-1135G7 @ 2.40GHz" logical=8`, `MACHINE os=10.0.19045`
  - `DISPLAY client=1540x849 render=1920x1080 vsync=1 refresh_hz=60`
  - `BUILD config=Release commit=dda9bca1 dirty=1`
- 창 클라이언트 크기는 화면 크기에 맞춰 줄어든다. 렌더 해상도는 기본 1920×1080이다. 결과 비교 때는 render 값을 기준으로 본다.
- `pch.h`의 `NOGDI` 때문에 주사율 조회(`RefreshHz`)는 `Scene/CutPerfMachine.cpp`에 두었다. 커밋 정보는 `Tools/GenBuildInfo.ps1` 프리빌드가 `$(IntDir)BuildInfo\BuildInfo.h`에 만든다.

## CB-2a 검증 (2026-12-02)
- `Tools/CutPerf/CutCases.ps1`로 `$Unit`·`$Diag`·`$Cells`·`Get-PlaneText`·`New-PlaneList`·`New-CaseTable` 이동. 리뷰 must/should 0.
- 이동 후 CutAnywhere owner 21건이 CA-4f2 기준과 사례별로 같다(PASS 14, FAIL 2, REJ 4, 기대 거절 1).
- CB-2b 메모: 호출자가 `$PSScriptRoot`를 따옴표 경로로 치환할 때 경로의 `'`는 `''`로 이스케이프한다. Pack-CutPerf에 `CutCases.ps1`·`Run-CutBench.ps1` 복사를 추가한다.

## CB-2b 검증 (2026-12-02)
- `Tools/CutPerf/Run-CutBench.ps1`을 작성했다. 리뷰의 must 4건·should 8건을 반영했다.
  - 잠금 토큰으로 소유를 확인한다.
  - 중단되면 자식 프로세스를 종료한다.
  - 실행 중 예외는 무효 기록으로 남긴다.
  - gpu-only 비율 줄을 추가했다.
- 다른 세션과 같은 PC를 쓴다. 그래서 사례 묶음마다 `%TEMP%\claude-modelviewer.lock`을 잡는다.
  - 실행 전후로 다른 ModelViewer와 바쁜 MSBuild 수를 세어 결과 머리에 적는다.
  - 잠금 대기 한도는 `-LockTimeoutSec`(기본 3600)이다. 넘으면 종료 코드 2이다.
- `-ExitFrames` 기본값은 360이다. 요청은 프레임 120에 나가고, 게시는 그 뒤 2~4프레임 안에 된다. 실행 하나는 약 10초이다.
- `-Set bench -N 1`(종료 프레임 300):
  - 7사례가 게시됐다.
  - CesiumMan 04·06은 cpu/gpu 모두 `P=0 pending`으로 거절돼 목록에서 뺐다.
- `-Set quick -N 3`:
  - 종료 코드 0이다. 42회 모두 유효했다.
  - gpu-label은 전부 `gpu-fallback(owner-cpu-classify)`이었다(gpu-only n=0).
- 강제 종료 시험(`-Set quick -N 1` 중 실행 하나를 종료):
  - 종료 코드 1이다.
  - 해당 실행만 `crash/nonzero exit=-1`로 기록되고 나머지 결과는 남았다.
- 없는 exe를 주면 종료 코드 2, `-N 0`이나 없는 `-Set`을 주면 3이다.
- 이 PC의 exe는 CB-1b 작업 중에 빌드해 `BUILD commit=dda9bca1 dirty=1`이다. CB-3 본 측정 전에 Release를 다시 빌드한다.

상태: 진행 중 — CA-1 구현·Release 검증 기록(미커밋, base `909be0ff`, 2026-11-30)

# 어떤 방향의 절단도 게시하기 — CA-1 근거

[설계·단계·완료 조건](CutAnyDirection.md)의 CA-1 상세 기록이다. 후속 단계 완료를 뜻하지 않는다.

## CA-1 구현·검증 (2026-11-30, 미커밋)

- `LogCapDiagnostics`는 `OnCutResult`의 재라벨링·Missing 재시도·uncapped 거절 전에 원본 진단을 SP6 writer로 남긴다. `CuttingSystem::UpdateOne`이 작업별 `Status[6]`·`Status[7]`을 결과로 전달한다.
- `RankBoundaryCS::main`의 진단 pass는 ear clipping 전 leader·bad·좌표를 유지하고, 이후 이미 계산된 leader의 cap 완료 비트만 snapshot에 더한다. active 필드의 bit0은 기존 유효성, bit1은 cap 완료다. 출력 geometry·분류·거절 조건은 바꾸지 않는다.
- 합계: `MALOOP request=N attempt=A known=1 loops=L failedEarSegments=F badBoundaryMask=B openBoundarySegments=O`
- loop: `MALOOP request=N attempt=A loop=L bad=B capCompleted=0|1 segments=S`
- GPU 결과 전 거절은 `known=0 loops=0`과 세 합계 `-1`로 미측정을 표시한다. 기존 MASTAT와 같이 quiet=1이면 진단을 생략한다.
- `Tools/CutPerf/Run-CutVariety.ps1 -Set Vertical|Variety|All -OutDir <저장소 밖>`은 원본 세로 10건/12요청·다양한 절단 23건/31요청을 보존한다. `-Exe`, `-WorkDir`, `-TimeoutSec`를 지원한다.
- 사례별 원시 `.log`, 요청별 `summary.csv`·`summary.md`에 최종 PASS/REJECTED/CRASH와 모든 시도의 MALOOP를 기록한다. 결과 누락·예외·시간 초과·비정상 종료도 CRASH로 표시한다.
- PowerShell 문법, 원본 33사례/43평면의 값·순서 일치, 합성 로그의 재시도 보존·요청별 판정·저장소 내부 출력 거절을 확인했다. 별도 Codex 정적 리뷰에서 지적 사항은 없었다.
- Release 빌드 exit 0: `%TEMP%\CA1-Release-804ee32684d1413f9a737d6889d47118\build.log` (미변경 MiniPhysics Release 라이브러리 재사용, vcpkg 설치 생략). 외부 targets를 `ForceImportBeforeCppTargets`로 적용해 출력·중간·shader·추적 경로를 외부로 지정했다.
- 최초 빌드는 늦은 경로 재정의 때문에 저장소의 기존 Intermediate 추적 파일 일부를 갱신하여 중단했다. 기존 파일은 삭제하지 않았다. 재실행은 외부 경로에서 완료했고 build.lock은 해제했다.
- 단일 본 수평 절단 A(Xbot RightUpLeg)·B(CesiumMan leg_joint_R_1), `-skeletal-multi-cut 0`, 480프레임: 이전/새 exe 모두 exit 0. 시각·ID·주소를 제외한 선택·MI·절단/게시 결과 24/24줄·23/23줄 모두 diff 0이다. 같은 외부 폴더의 `before-A/B.log`, `after-A/B.log`에 보존했다.

- 통합 러너 `-Set All` Release 실측: 33사례/43요청, PASS 23·REJECTED 20·CRASH 0·MAEXC 0. Vertical은 12요청 전부 거절, Variety는 31요청 중 PASS 23·거절 8이다. 거절 해소는 후속 단계 범위다.
- 결과: 같은 외부 폴더의 `All/summary.csv`, `All/summary.md`, 사례별 로그. 51개 MASTAT 시도와 51개 MALOOP 합계가 대응하고, 요약의 MALOOP 누락은 0이다. 설치 GPU: NVIDIA GeForce MX450/32.0.15.9186, Intel Iris Xe/27.20.100.9415. 실행은 원본 러너의 프레임·인자를 유지했다.

## MA 행렬 03 설계 검토 근거

- 수용된 검토 메모의 t=0 계산에서 양팔 교점은 모두 사각형 안이다: Xbot (0.17,1.28,-0.01)/(-0.16,1.28,-0.04), CesiumMan (0.10,0.95,0.11)/(-0.16,0.95,-0.07). 이는 CA-1 실행 검증이나 요청 순간 posed bake를 대체하지 않는다.

# DirectX MiniEngine — GPU Mesh Cutting

## 📑 목차
- [📷 결과 영상](#-결과-영상)
- [🧾 프로젝트 개요](#-프로젝트-개요)
- [📆 개발 인원 및 기간](#-개발-인원-및-기간)
- [🔧 주요 기능](#-주요-기능)
- [💻 사용 기술](#-사용-기술)
- [🔪 구현 내용](#-구현-내용)
- [🏆 성능 결과](#-성능-결과)
- [🚀 빌드와 실행](#-빌드와-실행)
- [💡 프로젝트 회고](#-프로젝트-회고)
- [🔖 발표 자료 및 문서](#-발표-자료-및-문서)
- [📚 참고 자료](#-참고-자료)

<br>

## 📷 결과 영상
<p align="center">
  <img src="Assets/MeshCutting/xbot-spine-arms.gif" width="45%" alt="Xbot의 척추와 양팔을 한 번에 절단">
  <img src="Assets/MeshCutting/cesium-spine-arms.gif" width="45%" alt="걷는 CesiumMan의 척추와 양팔을 한 번에 절단"><br>
  <img src="Assets/MeshCutting/static-tower.gif" width="45%" alt="쌓인 큐브 탑을 기울어진 평면으로 절단">
  <img src="Assets/MeshCutting/bunny-cap.png" width="45%" alt="Bunny 절단 단면과 와이어프레임">
</p>

- 위: 절단 평면 하나로 척추와 양팔을 동시에 자른 스켈레탈 메시 (Xbot, CesiumMan)
- 아래: 큐브 탑을 비스듬히 자른 뒤의 물리 반응, Bunny의 단면과 와이어프레임 (주황색이 새로 채운 단면)

<br>

## 🧾 프로젝트 개요
- 이 프로젝트는 DirectX 12 **MiniEngine** 위에서 **메시를 실시간으로 자르는 기능**을 직접 구현한 프로젝트입니다.
- 정점 데이터를 CPU로 되돌리지 않고 **컴퓨트 셰이더로 GPU 메모리에서 절단**하며, 잘린 **단면(cap)의 삼각분할**도 GPU에서 처리합니다.
- 절단된 조각에는 **Jolt Physics**로 물리를 적용합니다. 스켈레탈 메시는 절단면이 지나는 **관절을 끊고**, 떨어진 부분을 **래그돌**로 전환합니다.
- NDC 2025에서 발표된 스켈레탈 메시 절단 기법과 Unreal Engine의 메시 절단 소스를 분석하고, 이를 **GPU 파이프라인으로 구현**하며 학습하기 위해 진행되었습니다.

<br>

## 📆 개발 인원 및 기간
- 1인 개발
- 2026년 10월 ~ 2026년 11월 (약 6주)

<br>

## 🔧 주요 기능
- **Static 메시 절단:** 유한한 절단 평면으로 메시를 자르고, 잘린 조각을 다시 자를 수 있습니다.
- **단면 병렬 삼각분할:** 경계 루프를 GPU에서 연결하고, 귀 자르기(ear clipping)를 병렬로 처리합니다.
- **절단 조각 물리:** 조각마다 18-DOP 기반 convex hull과 강체를 만들어 낙하와 충돌을 처리합니다.
- **Skeletal 메시 절단:** 절단면 주변의 패치만 추출해 자르고, 원본 메시의 해당 영역은 인덱스 버퍼에서 제외합니다.
- **다중 본 절단:** 평면 하나가 지나는 여러 본(예: 척추와 양팔)을 한 번에 분리합니다.
- **절단 패치 스키닝:** 절단 후에도 패치가 애니메이션과 래그돌을 따라 원본과 이어져 움직입니다.
- **편집 도구:** 객체 선택, 이동·회전·크기 기즈모, 절단 평면 배치, Solid/Wireframe/Vertices 표시를 지원합니다.

<br>

## 💻 사용 기술
### 개발 언어

<img src="https://img.shields.io/badge/c++-00599C?style=for-the-badge&logo=cplusplus&logoColor=white"> <img src="https://img.shields.io/badge/HLSL-5E5E5E?style=for-the-badge">

### 그래픽스 및 라이브러리
<img src="https://img.shields.io/badge/DirectX%2012-107C10?style=for-the-badge"> <img src="https://img.shields.io/badge/MiniEngine-0078D4?style=for-the-badge"> <img src="https://img.shields.io/badge/Jolt%20Physics%205.6.0-D35400?style=for-the-badge">

### 구현 기법
- Compute Shader 기반 삼각형 절단
- Spatial Hashing (경계 끝점 연결)
- Pointer Jumping (루프 순서 계산)
- Parallel Ear Clipping
- Prefix Sum / Scan (후보 선택, 패치 추출)
- Connected Component Labeling (메시 아일랜드 판정)
- Linear Blend Skinning (절단 패치 스키닝)
- Ragdoll / Constraint Break

<br>

## 🔪 구현 내용

### Static 절단 파이프라인
삼각형은 인접 정보 없이 각자 자르고, 새로 생긴 경계의 끝점만 위치로 이어 붙입니다.

| 순서 | 셰이더 | 하는 일 |
| --- | --- | --- |
| 1 | `ClipTrianglesCS` | 삼각형을 평면으로 자르고, 교차점 2개로 절단 선분을 만든다 |
| 2 | `BoundaryKeysCS` | 선분 끝점을 평면 위 2D 좌표의 공간 해시에 넣는다 |
| 3 | `LinkBoundaryCS` | 주변 9셀에서 같은 위치의 끝점을 찾아 선분을 연결한다 |
| 4 | `RankBoundaryCS` | Pointer jumping으로 루프의 대표와 순서를 구한다 |
| 5 | `CapEarsCS` | 루프를 병렬 귀 자르기로 채운다 |
| 6 | `FinalizeCutCS` | 성공한 루프의 단면을 최종 결과로 출력한다 |
| 7 | `CutBoundsCS` | 선택과 충돌에 쓸 조각의 18-DOP 경계를 구한다 |

셰이더는 [MiniEngine/MeshCutting/Shaders](MiniEngine/MeshCutting/Shaders)에 있습니다.

### 단면 삼각분할의 병렬화 (`CapEarsCS`)
이웃한 귀를 동시에 자르면 결과가 깨지므로, 라운드마다 서로 이웃하지 않는 귀만 골라 함께 자릅니다.

1. **볼록 후보 표시:** 각 경계 정점이 볼록인지 0/1로 표시합니다.
2. **Exclusive Scan:** 표시를 누적합해 후보마다 순번을 매깁니다.
3. **교대 선택:** 홀수 순번 또는 짝수 순번 후보만 골라 이웃한 후보가 함께 선택되지 않게 합니다.
4. **InTriangle 검사:** 귀 삼각형 안에 다른 경계 점이 있는지 확인합니다. 검사할 점은 라운드마다 목록으로 압축합니다.
5. **동시 제거:** 통과한 귀를 한 번에 제거하고 다음 라운드로 넘어갑니다.

### Skeletal 절단 과정
1. **관절 선택:** 절단 평면의 사각형 안을 지나는 본을 찾고, 끊을 관절을 정합니다.
2. **패치 추출:** 절단에 영향을 받는 삼각형만 현재 포즈 기준으로 GPU에서 복사합니다.
3. **패치 절단:** 추출한 패치를 Static 절단 파이프라인으로 자르고 단면을 채웁니다.
4. **소유권 판정:** 연결된 조각마다 어느 몸체에 속하는지 정합니다.
5. **관절 해제와 게시:** 관절 constraint를 끊고, 원본 영역을 숨긴 뒤 패치 조각을 각 몸체에 붙입니다.
6. **패치 스키닝:** 끊어진 쪽 본의 영향은 절단 시점으로 고정하고 나머지 본은 계속 따라가게 해, 경계가 벌어지거나 늘어나지 않게 합니다.

절단면이 본을 지나지 않거나 단면을 닫지 못한 요청은 장면을 바꾸지 않고 거절합니다.
어느 위치와 방향으로 잘라도 결과가 나오도록 확장하는 작업은 향후 과제로 남아 있습니다.

<br>

## 🏆 성능 결과

### Static 절단 GPU 시간
RTX 5060 Ti, Release 빌드, Bunny(30,338 삼각형)를 y=0 평면으로 자른 중앙값입니다.

| 단계 | 전체 GPU | 단면(cap) |
| --- | ---: | ---: |
| 교대 선택 방식 적용 | 1.71 ms | 1.01 ms |
| InTriangle 검사 목록 압축 | 1.12 ms | 0.51 ms |
| 현재 기본값 (cap 스레드 그룹 512) | **0.66 ms** | **0.35 ms** |

- 정점 1,953개짜리 경계 루프가 생기는 Armadillo(345,944 삼각형) 절단은 루프 캐시 상한을 늘려 전체 GPU 시간을 **68.90 ms → 4.92 ms**로 줄였습니다.
- 각 단계는 서로 다른 시점에 측정했습니다. 조건과 원본 기록은 [CutPerformanceComparison.md](Docs/GPU/CutPerformanceComparison.md), [CapActiveTestList.md](Docs/GPU/CapActiveTestList.md), [CapSlotVram.md](Docs/GPU/CapSlotVram.md)에 있습니다.

### Skeletal 절단 지연 시간
MX450 + i5-1135G7, Release 빌드, 10회 측정에서 절단 요청부터 조각 게시까지 걸린 전체 시간의 중앙값입니다.

| 절단 위치 | CesiumMan | Xbot |
| --- | ---: | ---: |
| 양 허벅지 | 91.9 ms | 172.5 ms |
| 허리 | 85.3 ms | 166.5 ms |
| 척추와 양팔 | 90.0 ms | 132.5 ms |

- 이 중 GPU 셰이더 시간의 합은 1 ms 미만입니다. 대부분은 CPU 처리와 GPU 결과를 기다리는 프레임 지연이며, 앞으로 줄여야 할 부분입니다.
- 측정 조건은 [CutBenchScene.md](Docs/GPU/CutBenchScene.md)에 있습니다.

<br>

## 🚀 빌드와 실행
Visual Studio Developer PowerShell(C++ 도구, Windows SDK, v143 toolset)에서 저장소 루트 기준으로 실행합니다.

```powershell
msbuild MiniEngine/ModelViewer/ModelViewer.slnx /restore /m /p:Configuration=Release /p:Platform=Windows
```

```powershell
Set-Location MiniEngine/ModelViewer
../Build/x64/Release/Output/ModelViewer/ModelViewer.exe
```

- Visual Studio에서는 `ModelViewer.slnx`를 열고 ModelViewer를 시작 프로젝트로 지정한 뒤 **F5**로 실행합니다.
- 모델 하나만 열려면 `-model Models/bunny.glb`처럼 지정합니다.
- 결과 영상과 같은 절단 시연은 저장소 루트에서 아래처럼 실행합니다. 사례 목록은 [GoodCutDemo](Tools/GoodCutDemo/README.md)에 있습니다.

```powershell
./Tools/GoodCutDemo/Run-GoodCutDemo.ps1 -Case xbot-spine-arms
```

- Static 절단 벤치마크는 아래 스크립트로 실행합니다.

```powershell
powershell -ExecutionPolicy Bypass -File Tools/RunCutBenchmark.ps1
```

### 조작

| 입력 | 동작 |
| --- | --- |
| 왼쪽 클릭 | 객체 또는 조각 선택 |
| `Q` / `W` / `E` / `R` | 보기 / 이동 / 회전 / 크기 기즈모 |
| `L` | World / Local 축 전환 |
| `V` | Solid → Wireframe → Vertices 표시 모드 순환 |
| `C` | 현재 절단 평면으로 자르기 |
| `P` | 물리 실행 / 일시정지 |
| `H` | 충돌 hull과 바닥 표시 |
| `Delete` | 선택한 대상 삭제 |
| `Ctrl+Z` | 마지막 드래그 취소 |
| 오른쪽 버튼 + 마우스 / `WASD` `QE` | 카메라 회전 / 이동 |

### 저장소 구조

| 경로 | 내용 |
| --- | --- |
| [MiniEngine/MeshCutting](MiniEngine/MeshCutting) | 절단 평면 기하, GPU 절단 작업, 컴퓨트 셰이더, 테스트 |
| [MiniEngine/ModelViewer](MiniEngine/ModelViewer) | 데모 앱. 장면, 기즈모, 스켈레탈 절단, 물리 시스템 연결(`Scene/`) |
| [MiniEngine/Physics](MiniEngine/Physics) | Jolt 연결, 물리 world, 관절 해제 |
| [Docs](Docs) | 설계, 구현, 측정 문서 |
| [Tools](Tools) | Jolt 빌드, 절단 시연, 벤치마크 스크립트 |

<br>

## 💡 프로젝트 회고
- 귀 자르기는 한 번에 하나씩 자르는 순차 알고리즘입니다. **Scan으로 순번을 매기고 이웃하지 않는 후보만 고르는 방식**으로 바꾸면서, 순차 알고리즘에서 서로 독립인 작업을 찾아 GPU로 옮기는 과정을 경험했습니다.
- 패치 추출에서는 스레드 하나가 누적합을 계산하는 구간이 Xbot 기준 전체 추출 시간의 94%를 차지했습니다. 이를 **병렬 Scan**으로 바꿔 해당 구간을 약 4.4 ms에서 0.04 ms로 줄였고, 추측보다 **구간별 측정이 먼저**라는 점을 확인했습니다.
- 절단 조각을 본에 강체로 붙였을 때는 CesiumMan 팔 절단에서 원본과의 경계가 약 28 cm까지 벌어졌습니다. 조각도 **원본과 같은 가중치로 스키닝**하고 끊어진 본의 영향만 고정해 이 문제를 해결했습니다.
- 셰이더가 1 ms 안에 끝나도 사용자가 느끼는 지연은 CPU 처리와 결과 회수가 결정했습니다. 실시간 기능은 **GPU 시간만이 아니라 요청부터 화면에 나오기까지 전체 경로**로 평가해야 한다는 것을 배웠습니다.

<br>

## 🔖 발표 자료 및 문서
- 발표 자료 (Canva): [🔗 3주차](https://canva.link/ycxk54ec6bttauh) · [🔗 4주차](https://canva.link/s9wl6s8f998jn9c) · [🔗 5주차](https://canva.link/sud2w71bgb2q4da) · [🔗 6주차](https://canva.link/ianimje8swrt1ru) · [🔗 7주차](https://canva.link/dl2r1dqbzwsdyvy)
- [🔗 설계·구현·측정 문서 목차](Docs/README.md)
- [🔗 코드 지도](Docs/Current/CodeMap.md)

<br>

## 📚 참고 자료

### Skeletal Mesh Cutting
- [NDC 2025 발표 영상 (YouTube)](https://www.youtube.com/watch?v=I5bSUJ9-9ns)
- [저 메시의 목을 쳐라! 넥슨 팀 컴플루언스 전수현 프로그래머의 절단신공 - 게임조선](https://www.gamechosun.co.kr/webzine/article/view.php?no=214816)
- [NDC 2025 기법 정리](Docs/NDC/NDC25Reference.md)

### Parallel Triangulation
- [Eder, Held, Palfrader (2018)](https://doi.org/10.1016/j.comgeo.2018.01.004)
- [단면 병렬화 문헌 정리](Docs/GPU/참고자료.md)

### Engine & Physics
- [Unreal Engine 메시 절단·관절 해제 소스 비교](Docs/Unreal/UnrealSourceComparison.md)
- [Jolt Physics](https://github.com/jrouwe/JoltPhysics)
- [Microsoft DirectX-Graphics-Samples (MiniEngine)](https://github.com/microsoft/DirectX-Graphics-Samples)

<br>

이 저장소는 Microsoft DirectX-Graphics-Samples의 MiniEngine을 기반으로 하며, 원본 샘플과 라이선스를 그대로 유지합니다. 라이선스는 [LICENSE](LICENSE)를 따릅니다.

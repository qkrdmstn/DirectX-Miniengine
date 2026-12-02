# 좋은 절단 시연 (`-good-cut-demo`)

현재 기본 경로에서 게시(절단 성공)가 확인된 절단 사례를 발표·녹화용으로 재생하는 씬입니다.
사례 이름을 주면 모델을 불러오고, 카메라를 고정한 뒤 지연 시간만큼 기다렸다가 평면 목록대로 자동 절단합니다.
사례 정의는 `MiniEngine/ModelViewer/Scene/GoodCutCases.h`, 적용은 `ModelViewer.cpp`의 `ApplyGoodCutDemo`에 있습니다.

## 1) 빌드

저장소 루트에서 VS Developer PowerShell로 실행합니다.

```powershell
msbuild MiniEngine/ModelViewer/ModelViewer.slnx /restore /m /p:Configuration=Release /p:Platform=Windows
```

실행 파일: `MiniEngine\Build\x64\Release\Output\ModelViewer\ModelViewer.exe`

## 2) 사례 실행

권장 발표 순서입니다. 작업 폴더는 스크립트가 `MiniEngine\ModelViewer`로 맞춥니다.

```powershell
.\Tools\GoodCutDemo\Run-GoodCutDemo.ps1 -Case xbot-spine-arms
.\Tools\GoodCutDemo\Run-GoodCutDemo.ps1 -Case xbot-seq-legs-arm
.\Tools\GoodCutDemo\Run-GoodCutDemo.ps1 -Case xbot-thighs
.\Tools\GoodCutDemo\Run-GoodCutDemo.ps1 -Case cesium-spine-arms
.\Tools\GoodCutDemo\Run-GoodCutDemo.ps1 -Case cesium-thighs
```

옵션: `-Delay <초>`(기본 2, 시작 대기와 연속 절단 사이 간격), `-ExitFrame <프레임>`(0이면 계속 열림), `-Exe <경로>`, `-ListCases`.

| 사례 | 모델 | 자르는 곳 |
| --- | --- | --- |
| `xbot-thighs` | Xbot | 양쪽 허벅지 |
| `xbot-waist` | Xbot | 허리 |
| `xbot-spine-arms` | Xbot | 척추와 양팔 |
| `xbot-shoulder` | Xbot | 어깨(수직에 가까운 평면) |
| `xbot-knee` | Xbot | 무릎 |
| `xbot-hand` | Xbot | 손 |
| `xbot-seq-legs-arm` | Xbot | 연속 절단: 다리 두 번 후 팔 |
| `xbot-seq-arm-legs` | Xbot | 연속 절단: 팔 후 다리 두 번 |
| `cesium-thighs` | CesiumMan | 허벅지 |
| `cesium-waist` | CesiumMan | 허리 |
| `cesium-spine-arms` | CesiumMan | 척추와 양팔 |
| `cesium-knee` | CesiumMan | 무릎 |

## 3) 녹화 팁

- `-capture`와는 함께 쓸 수 없으므로 OBS나 Xbox Game Bar(`Win+Alt+R`) 같은 화면 녹화기를 씁니다.
- 창이 뜬 뒤 첫 절단까지 지연(기본 2초)이 있으니 녹화를 먼저 시작해도 됩니다.
- 카메라는 시작 시 고정되지만 마우스·키보드로는 움직일 수 있으므로 녹화 중에는 입력을 건드리지 않습니다.
- 자동 종료는 기본으로 꺼져 있습니다. 직접 닫거나 `-ExitFrame`을 줍니다.
- 무인 연속 재생: `.\Tools\GoodCutDemo\Run-GoodCutDemo.ps1 -Case all -ExitFrame 1200` (all은 기본 1200프레임 뒤 각 사례가 스스로 닫힘).

## 4) 스크립트 없이 직접 실행

```powershell
Set-Location MiniEngine\ModelViewer
..\Build\x64\Release\Output\ModelViewer\ModelViewer.exe -good-cut-demo xbot-spine-arms -skeletal-break-demo-delay 2
```

`-physics-query-exit <프레임>`을 덧붙이면 그 프레임에서 자동 종료합니다.

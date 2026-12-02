# 좋은 절단 시연(-good-cut-demo)을 사례별로 실행한다. 예: .\Run-GoodCutDemo.ps1 -Case xbot-spine-arms
param(
    [string]$Case,
    [double]$Delay = 2,
    [int]$ExitFrame = -1,
    [string]$Exe,
    [switch]$ListCases
)
$ErrorActionPreference = 'Stop'

# 사용 가능한 사례 이름 목록
$cases = @('xbot-thighs','xbot-waist','xbot-spine-arms','xbot-shoulder','xbot-knee','xbot-hand',
           'xbot-seq-legs-arm','xbot-seq-arm-legs','cesium-thighs','cesium-waist','cesium-spine-arms','cesium-knee')
if ($ListCases) { $cases; return }
if (-not $Case) { throw "-Case <이름|all>이 필요합니다. 목록은 -ListCases로 확인하세요." }
if ($Case -ne 'all' -and $cases -notcontains $Case) { throw "알 수 없는 사례: $Case" }

# 스크립트 위치에서 저장소 루트를 찾는다($PSScriptRoot가 비면 호출 경로로 대체)
$here = $PSScriptRoot
if (-not $here) { $here = Split-Path -Parent $MyInvocation.MyCommand.Path }
$root = (Resolve-Path (Join-Path $here '..\..')).Path
if (-not $Exe) { $Exe = Join-Path $root 'MiniEngine\Build\x64\Release\Output\ModelViewer\ModelViewer.exe' }
if (-not (Test-Path $Exe)) { throw "실행 파일이 없습니다: $Exe (먼저 Release 빌드)" }

# 에셋을 상대 경로로 읽으므로 작업 폴더를 ModelViewer로 맞춘다
Set-Location (Join-Path $root 'MiniEngine\ModelViewer')

# all이면 사례마다 스스로 닫히도록 기본 종료 프레임을 1200으로 둔다
$targets = if ($Case -eq 'all') { $cases } else { @($Case) }
if ($ExitFrame -lt 0) { $ExitFrame = if ($Case -eq 'all') { 1200 } else { 0 } }

# 사례를 차례로 실행하고 종료 코드를 출력한다
foreach ($name in $targets) {
    $argList = @('-good-cut-demo', $name, '-skeletal-break-demo-delay', $Delay.ToString([cultureinfo]::InvariantCulture))
    if ($ExitFrame -gt 0) { $argList += @('-physics-query-exit', $ExitFrame) }
    Write-Host "[$name] 실행: $Exe $($argList -join ' ')"
    $p = Start-Process -FilePath $Exe -ArgumentList $argList -WorkingDirectory (Get-Location).Path -PassThru -Wait
    Write-Host "[$name] 종료 코드: $($p.ExitCode)"
}

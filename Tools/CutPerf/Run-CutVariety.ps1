# CA-1: 외부 세로 10건·다양한 절단 23건(31요청)을 순차 재현한다.
[CmdletBinding()]
param(
    [ValidateSet('Vertical', 'Variety', 'All')][string]$Set = 'All',
    [string]$Exe = (Join-Path $PSScriptRoot '..\..\MiniEngine\Build\x64\Release\Output\ModelViewer\ModelViewer.exe'),
    [string]$WorkDir = (Join-Path $PSScriptRoot '..\..\MiniEngine\ModelViewer'),
    [Parameter(Mandatory = $true)][ValidateNotNullOrEmpty()][string]$OutDir,
    [ValidateRange(1, 2147483)][int]$TimeoutSec = 300,
    # ModelViewer에 덧붙일 인수이다. -ExtraArgs '-ma-comp-extract','0' 또는 -ExtraArgs "-ma-comp-extract 0"처럼 쓴다. 기본값은 켜짐이며 끄려면 명시한 0이 필요하다.
    [string[]]$ExtraArgs = @()
)

$ErrorActionPreference = 'Stop'
# 요소 하나에 공백이 있으면 한 문자열로 준 것으로 보고 공백 기준으로 나눈다.
if (@($ExtraArgs).Count -eq 1 -and $ExtraArgs[0] -match '\s') {
    $ExtraArgs = @($ExtraArgs[0].Trim() -split '\s+' | Where-Object { $_ })
}
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..')).TrimEnd('\')
$patchLog = Join-Path $env:TEMP 'SP6-SkeletalPatchChecks.log'
$inv = [Globalization.CultureInfo]::InvariantCulture

# 미터 단위 평면을 기존 Xbot x0.01 모델 단위의 목록 항목으로 바꾼다.
function P([string]$m, [double[]]$c, [string]$n, [double]$hw, [double]$hh = $hw) {
    # 중심과 두 반폭만 환산하고 법선은 원래 값을 보존한다.
    $u = if ($m -eq 'Xbot') { 0.01 } else { 1.0 }
    $cs = ($c | ForEach-Object { ($_ * $u).ToString('R', $inv) }) -join ','
    return "$cs/$n/$(($hw * $u).ToString('R', $inv))/$(($hh * $u).ToString('R', $inv))"
}
# 원본 시험 평면과 순서를 보존한다. 세로 10건은 12요청이다.
$vertical = @(
    @{ id='Cesium-V1-left-side';  m='CesiumMan'; demo=2; l=(P 'CesiumMan' @(0.09,0.6,0.05) '1,0,0' 0.8 0.8) }
    @{ id='Cesium-V2-right-side'; m='CesiumMan'; demo=2; l=(P 'CesiumMan' @(-0.13,0.6,0.05) '1,0,0' 0.8 0.8) }
    @{ id='Cesium-V3-left-then-right'; m='CesiumMan'; demo=2; l=((P 'CesiumMan' @(0.09,0.6,0.05) '1,0,0' 0.8 0.8) + ';' + (P 'CesiumMan' @(-0.13,0.6,0.05) '1,0,0' 0.8 0.8)) }
    @{ id='Cesium-V4-coronal';    m='CesiumMan'; demo=2; l=(P 'CesiumMan' @(-0.02,0.6,0.05) '0,0,1' 0.8 0.8) }
    @{ id='Cesium-V5-thigh-lengthwise'; m='CesiumMan'; demo=2; l=(P 'CesiumMan' @(0.05,0.4,0.0) '1,0,0' 0.12 0.12) }
    @{ id='Xbot-V1-left-side';    m='Xbot'; demo=1; l=(P 'Xbot' @(0.14,0.9,0.0) '1,0,0' 1.0 1.0) }
    @{ id='Xbot-V2-right-side';   m='Xbot'; demo=1; l=(P 'Xbot' @(-0.12,0.9,0.0) '1,0,0' 1.0 1.0) }
    @{ id='Xbot-V3-left-then-right'; m='Xbot'; demo=1; l=((P 'Xbot' @(0.14,0.9,0.0) '1,0,0' 1.0 1.0) + ';' + (P 'Xbot' @(-0.12,0.9,0.0) '1,0,0' 1.0 1.0)) }
    @{ id='Xbot-V4-coronal';      m='Xbot'; demo=1; l=(P 'Xbot' @(0.0,0.9,0.0) '0,0,1' 1.0 1.0) }
    @{ id='Xbot-V5-thigh-lengthwise'; m='Xbot'; demo=1; l=(P 'Xbot' @(0.115,0.5,0.0) '1,0,0' 0.12 0.12) }
)
$T20z = '0,0.9397,0.3420'; $T45z = '0,0.7071,0.7071'; $T20x = '0.3420,0.9397,0'; $T45x = '0.7071,0.7071,0'; $H = '0,1,0'
$C = 'CesiumMan'; $X = 'Xbot'
$variety = @(
    # CesiumMan: 기울기, 새 위치, 연속, 재절단
    @{ id='C01-thighs-tilt20z'; m=$C; l=(P $C @(-0.02,0.47,0.03) $T20z 0.4) }
    @{ id='C02-thighs-tilt45z'; m=$C; l=(P $C @(-0.02,0.47,0.03) $T45z 0.4) }
    @{ id='C03-thighs-tilt20x'; m=$C; l=(P $C @(-0.02,0.47,0.03) $T20x 0.4) }
    @{ id='C04-waist-tilt20z';  m=$C; l=(P $C @(-0.02,0.80,0.03) $T20z 0.4) }
    @{ id='C05-chest';          m=$C; l=(P $C @(-0.02,0.88,0.05) $H 0.4) }
    @{ id='C06-neck';           m=$C; l=(P $C @(-0.02,1.05,0.07) $H 0.15) }
    @{ id='C07-forearm';        m=$C; l=(P $C @(0.132,0.83,0.21) $H 0.12) }
    @{ id='C08-shin';           m=$C; l=(P $C @(0.054,0.20,-0.10) $H 0.12) }
    @{ id='C09-knee-tilt45x';   m=$C; l=(P $C @(0.054,0.34,-0.103) $T45x 0.12) }
    @{ id='C10-knee-then-thigh'; m=$C; l=((P $C @(0.054,0.34,-0.103) $H 0.12) + ';' + (P $C @(0.05,0.47,-0.04) $H 0.12)) }
    @{ id='C11-thigh-then-recut-same'; m=$C; l=((P $C @(-0.095,0.47,0.07) $H 0.12) + ';' + (P $C @(-0.095,0.47,0.07) $H 0.12)) }
    @{ id='C12-forearm-thighs-shin'; m=$C; l=((P $C @(0.132,0.83,0.21) $H 0.12) + ';' + (P $C @(-0.02,0.47,0.03) $H 0.4) + ';' + (P $C @(0.054,0.20,-0.10) $H 0.12)) }
    # Xbot: 같은 종류
    @{ id='X01-thighs-tilt20z'; m=$X; l=(P $X @(0,0.64,0.05) $T20z 0.4) }
    @{ id='X02-thighs-tilt45z'; m=$X; l=(P $X @(0,0.64,0.05) $T45z 0.4) }
    @{ id='X03-thighs-tilt20x'; m=$X; l=(P $X @(0,0.64,0.05) $T20x 0.4) }
    @{ id='X04-waist-tilt20z';  m=$X; l=(P $X @(0.01,1.185,0) $T20z 0.4) }
    @{ id='X05-chest';          m=$X; l=(P $X @(0.0,1.23,0) $H 0.4) }
    @{ id='X06-neck';           m=$X; l=(P $X @(0.0,1.55,0) $H 0.15) }
    @{ id='X07-shin';           m=$X; l=(P $X @(0.123,0.30,0.05) $H 0.12) }
    @{ id='X08-knee-tilt45x';   m=$X; l=(P $X @(0.123,0.58,0.1) $T45x 0.12) }
    @{ id='X09-knee-then-thigh'; m=$X; l=((P $X @(0.123,0.58,0.1) $H 0.12) + ';' + (P $X @(0.115,0.64,0.085) $H 0.12)) }
    @{ id='X10-thigh-then-recut-same'; m=$X; l=((P $X @(-0.085,0.64,0.01) $H 0.12) + ';' + (P $X @(-0.085,0.64,0.01) $H 0.12)) }
    @{ id='X11-hand-thighs-shin'; m=$X; l=((P $X @(-0.21,0.80,0.01) $H 0.12) + ';' + (P $X @(0,0.64,0.05) $H 0.4) + ';' + (P $X @(0.123,0.30,0.05) $H 0.12)) }
)
# 출력 경로와 조상에 저장소 경로나 우회 연결이 없는지 검사한다.
function Assert-OutsideRepo([string]$Path) {
    # 정규화된 경로의 각 조상을 검사하여 경계와 junction 우회를 차단한다.
    $node = [IO.Path]::GetFullPath($Path)
    while ($node) {
        if ($node.TrimEnd('\') -ieq $repo) { throw "OutDir must be outside the repo: $Path" }
        if (Test-Path -LiteralPath $node) {
            $item = Get-Item -LiteralPath $node -Force
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "OutDir ancestors must not be reparse points: $node"
            }
        }
        $node = [IO.Path]::GetDirectoryName($node)
    }
}

# Windows 명령행에서 공백과 따옴표를 보존한다.
function ConvertTo-NativeArgument([string]$Value) {
    # 따옴표 앞과 인자 끝의 역슬래시를 Windows 인자 규칙에 맞게 이스케이프한다.
    $escaped = [regex]::Replace($Value, '(\\*)"', '$1$1\"')
    $escaped = [regex]::Replace($escaped, '(\\+)$', '$1$1')
    return '"' + $escaped + '"'
}

# 로그의 현재 끝을 바이트 단위로 기록한다.
function Get-LogOffset {
    # 첫 실행처럼 로그가 없으면 처음부터 수집한다.
    if (Test-Path -LiteralPath $patchLog) { return (Get-Item -LiteralPath $patchLog).Length }
    return [long]0
}

# 이번 실행 이후 추가된 원시 로그만 사례별 파일로 복사한다.
function Copy-NewLog([long]$Offset, [string]$Destination) {
    # 작성 중인 공유 로그도 읽을 수 있게 열고 새 구간을 복사한다.
    $output = [IO.File]::Create($Destination)
    try {
        if (-not (Test-Path -LiteralPath $patchLog)) { return }
        $inputLog = [IO.File]::Open($patchLog, 'Open', 'Read', 'ReadWrite')
        try {
            if ($inputLog.Length -lt $Offset) { $Offset = 0 }
            [void]$inputLog.Seek($Offset, 'Begin')
            $inputLog.CopyTo($output)
        } finally { $inputLog.Dispose() }
    } finally { $output.Dispose() }
}

# MASTAT와 MALOOP의 따옴표 값을 포함한 key=value를 읽는다.
function Read-Fields([string]$Line) {
    # 정규식 결과를 동일한 키의 해시테이블로 모은다.
    $h = @{}
    foreach ($m in [regex]::Matches($Line, '(\w+)=("[^"]*"|\S+)')) { $h[$m.Groups[1].Value] = $m.Groups[2].Value.Trim('"') }
    return $h
}

# 사례 하나를 숨김 실행하고 공유 로그의 새 구간만 보존한다.
function Invoke-Case([hashtable]$Case) {
    # 원본 세트의 프레임 수와 기본 다중 절단 설정을 유지한다.
    $demo = if ($Case.m -eq 'Xbot') { 1 } else { 2 }
    $frames = if ($Case.id -match '-V[1-5]-') { 900 } else { 1200 }
    $argsList = @('-skeletal-break-demo', "$demo", '-skeletal-break-demo-delay', '2', '-cut-perf-quiet', '0', '-ma-loop-diag', '1',
        '-physics-query-exit', "$frames", '-skeletal-break-demo-cut-time', '0', '-ma-plane-list', $Case.l) + @($ExtraArgs)
    $arguments = ($argsList | ForEach-Object { ConvertTo-NativeArgument $_ }) -join ' '
    $offset = Get-LogOffset
    $p = $null
    $run = @{ exit = $null; error = ''; timeout = $false }
    try {
        $p = Start-Process -FilePath $Exe -ArgumentList $arguments -WorkingDirectory $WorkDir -WindowStyle Hidden -PassThru
        $null = $p.Handle
        if (-not $p.WaitForExit($TimeoutSec * 1000)) {
            $run.timeout = $true
            try { $p.Kill() } catch { if (-not $p.HasExited) { throw } }
            $p.WaitForExit()
        }
        $run.exit = $p.ExitCode
    } catch { $run.error = $_.Exception.Message } finally {
        # 비정상 종료도 원시 로그와 종료 상태를 보존한다.
        if ($p) { $p.Dispose() }
        Copy-NewLog $offset (Join-Path $OutDir "$($Case.id).log")
    }
    return $run
}

# 요청별 마지막 MASTAT와 모든 시도의 MALOOP를 묶어 판정한다.
function Read-Case([hashtable]$Case, [hashtable]$Run) {
    # 최종 상태만 덮어쓰고 loop 진단은 재시도 전후 모두 보존한다.
    $stats = @{}; $loops = @{}; $attempts = @{}; $summaries = @{}; $loopCounts = @{}; $maexc = 0; $seq = ''
    foreach ($line in [IO.File]::ReadLines((Join-Path $OutDir "$($Case.id).log"))) {
        if ($line -match '\bMASTAT\b') {
            $s = Read-Fields $line
            $stats[[int]$s.request] = $s
            $attempts["$($s.request):$($s.attempt)"] = $s
        }
        elseif ($line -match '\bMALOOP\b') {
            $s = Read-Fields $line
            $key = "$($s.request):$($s.attempt)"
            if ($s.ContainsKey('loop')) { $loopCounts[$key] = 1 + $loopCounts[$key] }
            else { $summaries[$key] = $s }
            $loops[[int]$s.request] += @(
                if ($s.ContainsKey('loop')) { "a$($s.attempt):L$($s.loop) bad=$($s.bad) cap=$($s.capCompleted) seg=$($s.segments)" }
                else { "a$($s.attempt):known=$($s.known) loops=$($s.loops) failedEarSegments=$($s.failedEarSegments) badBoundaryMask=$($s.badBoundaryMask) openBoundarySegments=$($s.openBoundarySegments)" }
            )
        }
        elseif ($line -match '\bMAEXC\b') { $maexc++ }
        elseif ($line -match '\bMASEQ\b') { $seq = ($line -replace '^.*MASEQ\s*', '').Trim() }
    }

    # 모든 MASTAT 시도에 요약이 있고 측정된 loop 개수도 일치하는지 확인한다.
    $missing = @{}
    foreach ($key in $attempts.Keys) {
        $summary = $summaries[$key]
        if (-not $summary -or ($summary.known -eq '1' -and [int]$summary.loops -ne [int]$loopCounts[$key])) {
            $request = [int]$attempts[$key].request
            $missing[$request] += @("attempt=$($attempts[$key].attempt) summary/loop count missing or mismatched")
        }
    }

    # 결과 누락·예외·비정상 종료는 CRASH로 표시하고 정상 거절과 구분한다.
    $count = $Case.l.Split(';').Count
    $crashed = $Run.timeout -or $Run.error -or $null -eq $Run.exit -or $Run.exit -notin @(0, 1) -or $maexc -gt 0
    for ($r = 1; $r -le $count; $r++) {
        $s = $stats[$r]
        $class = if ($crashed -or -not $s) { 'CRASH' } elseif ($missing.ContainsKey($r)) { 'DIAG-MISSING' }
            elseif ($s.outcome -eq 'published') { 'PASS' }
            elseif ($s.outcome -eq 'rejected') { 'REJECTED' } else { 'CRASH' }
        [pscustomobject][ordered]@{
            id = $Case.id; model = $Case.m; request = $r; class = $class; exit = $Run.exit; timeout = $Run.timeout
            outcome = $s.outcome; reason = $s.reason; attempt = $s.attempt; uncapped = $s.uncapped
            MALOOP = ($loops[$r] -join '; '); maexc = $maexc; maseq = $seq; error = $Run.error
            diagnostic = ($missing[$r] -join '; ')
        }
    }
}

# 출력 경로를 검증한 뒤 세트를 고르고 공유 로그에 겹치지 않게 순차 실행한다.
$OutDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir)
Assert-OutsideRepo $OutDir
$Exe = (Resolve-Path -LiteralPath $Exe).ProviderPath
$WorkDir = (Resolve-Path -LiteralPath $WorkDir).ProviderPath
New-Item -ItemType Directory -Path $OutDir -Force | Out-Null
$cases = @(if ($Set -ne 'Variety') { $vertical }; if ($Set -ne 'Vertical') { $variety })
$rows = @(foreach ($case in $cases) { $run = Invoke-Case $case; Read-Case $case $run })

# CSV와 사례·요청별 Markdown에 모든 시도의 loop 상태를 함께 보존한다.
$rows | Export-Csv -LiteralPath (Join-Path $OutDir 'summary.csv') -NoTypeInformation -Encoding UTF8
$md = @("ExtraArgs: $(@($ExtraArgs) -join ' ')", '', '| case | request | class | reason | MALOOP (all attempts) |', '|---|---|---|---|---|')
foreach ($r in $rows) {
    $cells = @($r.id, $r.request, $r.class, $r.reason, $r.MALOOP) | ForEach-Object { "$_" -replace '\|', '\|' }
    $md += '| ' + ($cells -join ' | ') + ' |'
}
$totals = "cases=$($cases.Count) requests=$($rows.Count) PASS=$(@($rows | Where-Object class -eq PASS).Count) REJECTED=$(@($rows | Where-Object class -eq REJECTED).Count) CRASH=$(@($rows | Where-Object class -eq CRASH).Count) DIAG-MISSING=$(@($rows | Where-Object class -eq DIAG-MISSING).Count)"
$md += ''; $md += $totals
Set-Content -LiteralPath (Join-Path $OutDir 'summary.md') -Value $md -Encoding UTF8
Write-Host $totals

# 요약을 저장한 뒤 실행 또는 진단 실패를 호출자에게 전달한다.
if (@($rows | Where-Object { $_.class -in @('CRASH', 'DIAG-MISSING') }).Count) { exit 1 }
exit 0

# MA-5d: 임의 위치 다중 본 절단 행렬 실행기. 사례마다 ModelViewer를 실행해 MASTAT/MASEQ 로그로 판정한다.
[CmdletBinding()]
param(
    [string]$Exe = (Join-Path $PSScriptRoot '..\..\MiniEngine\Build\x64\Release\Output\ModelViewer\ModelViewer.exe'),
    [string]$WorkDir = (Join-Path $PSScriptRoot '..\..\MiniEngine\ModelViewer'),
    [Parameter(Mandatory = $true)][ValidateNotNullOrEmpty()][string]$OutDir,
    [string[]]$Cases = @(),
    [ValidateRange(1, 2147483)][int]$TimeoutSec = 300,
    # ModelViewer에 덧붙일 인수이다. -ExtraArgs "-ma-loop-diag 1"처럼 한 문자열로 줘도 된다.
    [string[]]$ExtraArgs = @()
)

$ErrorActionPreference = 'Stop'
# 요소 하나에 공백이 있으면 한 문자열로 준 것으로 보고 공백 기준으로 나눈다.
if (@($ExtraArgs).Count -eq 1 -and $ExtraArgs[0] -match '\s') {
    $ExtraArgs = @($ExtraArgs[0].Trim() -split '\s+' | Where-Object { $_ })
}
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..')).TrimEnd('\')
$patchLog = Join-Path $env:TEMP 'SP6-SkeletalPatchChecks.log'

# 보정 방법: 각 GLB의 노드·애니메이션 0번 클립을 t=0에서 평가해 모델 공간 관절 위치를 구했다(CesiumMan은 Z_UP·Armature
# 행렬 적용). 절단 시각은 -skeletal-break-demo-cut-time 0(보류 중 애니메이션 정지, 시작 직후 pose)로 고정한다.
# 각 평면은 관절 사이 중간에 두고 MASEL final={P..}로 의도한 본이 선택되는지 확인한 값이다.
# 평면 항목은 center / normal / halfWidth / halfHeight 이며 S=작은 평면(0.12), L=큰 평면(0.4)이다.
# 표의 길이는 미터이고, 엔진이 읽은 Xbot 모델 공간은 Armature 0.01 배율이 적용돼 있어(월드 평면 y 기울기 177.3 확인) $Unit으로 환산한다.
$Unit = @{ Xbot = 0.01; CesiumMan = 1.0 }
$Diag = '0.7071067811865475,0.7071067811865475,0'
$Cells = @{
    Xbot = @{
        'both-thighs' = @('0,0.64,0.05', '0,1,0', '0.4', '0.3')
        'waist'       = @('0.01,1.185,0', '0,1,0', '0.4', '0.4')
        'spine-arms'  = @('0,1.28,-0.02', '0,1,0', '0.4', '0.4')
        'shoulder'    = @('0.105,1.43,-0.027', $Diag, '0.12', '0.12')
        'knee'        = @('0.123,0.58,0.1', '0,1,0', '0.12', '0.12')
        'hand'        = @('-0.21,0.80,0.01', '0,1,0', '0.12', '0.12')
        'r-thigh'     = @('-0.085,0.64,0.01', '0,1,0', '0.12', '0.12')
        'l-thigh'     = @('0.115,0.64,0.085', '0,1,0', '0.12', '0.12')
        'upper-arm'   = @('0.17,1.28,-0.014', '0,1,0', '0.12', '0.12')
    }
    CesiumMan = @{
        'both-thighs' = @('-0.02,0.47,0.03', '0,1,0', '0.4', '0.3')
        'waist'       = @('-0.02,0.80,0.03', '0,1,0', '0.4', '0.4')
        'spine-arms'  = @('-0.02,0.95,0.07', '0,1,0', '0.4', '0.4')
        'shoulder'    = @('0.106,0.945,0.112', $Diag, '0.12', '0.12')
        'knee'        = @('0.054,0.34,-0.103', '0,1,0', '0.12', '0.12')
        'hand'        = @('0.156,0.71,0.306', '0,1,0', '0.12', '0.12')
        'r-thigh'     = @('-0.095,0.47,0.07', '0,1,0', '0.12', '0.12')
        'l-thigh'     = @('0.05,0.47,-0.04', '0,1,0', '0.12', '0.12')
        'upper-arm'   = @('0.108,0.95,0.11', '0,1,0', '0.12', '0.12')
        'rigroot'     = @('0,0.8,0', '-1,0,0', '0.4', '0.4')
    }
}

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

# 표의 평면을 모델 단위로 환산해 center, normal, halfWidth, halfHeight 문자열 4개로 돌려준다.
function Get-PlaneText([string]$Model, [string]$Name) {
    # 중심과 반크기에만 단위 배율을 곱하고 법선은 그대로 둔다.
    $inv = [Globalization.CultureInfo]::InvariantCulture
    $p = $Cells[$Model][$Name]
    $u = $Unit[$Model]
    $center = (($p[0] -split ',') | ForEach-Object { ([double]::Parse($_, $inv) * $u).ToString('R', $inv) }) -join ','
    $hw = ([double]::Parse($p[2], $inv) * $u).ToString('R', $inv)
    $hh = ([double]::Parse($p[3], $inv) * $u).ToString('R', $inv)
    return @($center, $p[1], $hw, $hh)
}

# 평면 이름 목록으로 -ma-plane-list 문자열을 만든다.
function New-PlaneList([string]$Model, [string[]]$Names) {
    # 항목은 cx,cy,cz/nx,ny,nz/halfWidth/halfHeight 형식이고 ';'로 잇는다.
    return (($Names | ForEach-Object { (Get-PlaneText $Model $_) -join '/' }) -join ';')
}

# 모델별 8개 행렬 칸과 주입 2칸(과 CesiumMan RigRoot 칸)의 사례 표를 만든다.
function New-CaseTable {
    # 칸 정의는 이름과 평면 이름 목록(1개면 단일 평면, 여러 개면 연속 목록)과 추가 인자로 구성한다.
    $defs = @(
        @{ n = '01-both-thighs'; planes = @('both-thighs') }
        @{ n = '02-waist'; planes = @('waist') }
        @{ n = '03-spine-arms'; planes = @('spine-arms') }
        @{ n = '04-shoulder'; planes = @('shoulder') }
        @{ n = '05-knee'; planes = @('knee') }
        @{ n = '06-hand'; planes = @('hand') }
        @{ n = '07-seq-thigh-thigh-arm'; planes = @('r-thigh', 'l-thigh', 'upper-arm') }
        @{ n = '08-seq-arm-thigh-thigh'; planes = @('upper-arm', 'l-thigh', 'r-thigh') }
        @{ n = '09-inject-missing1'; planes = @('both-thighs'); extra = @('-skeletal-union-checks', '1', '-skeletal-multi-missing', '1'); inject = 1 }
        @{ n = '10-inject-missing2'; planes = @('both-thighs'); extra = @('-skeletal-union-checks', '1', '-skeletal-multi-missing', '2'); inject = 2 }
        @{ n = '11-rigroot'; planes = @('rigroot'); model = 'CesiumMan'; expectReject = $true }
    )
    foreach ($model in @('Xbot', 'CesiumMan')) {
        foreach ($d in $defs) {
            if ($d.model -and $d.model -ne $model) { continue }
            @{ id = "$model-$($d.n)"; model = $model; demo = $(if ($model -eq 'Xbot') { 1 } else { 2 })
                planes = $d.planes; extra = @($d.extra | Where-Object { $_ }); inject = [int]$d.inject; expectReject = [bool]$d.expectReject }
        }
    }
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

# 사례 하나를 숨김 실행하고 제한 시간 초과 시 프로세스를 종료한다.
function Invoke-Run([hashtable]$Case) {
    # 공통 인자 뒤에 단일 평면 또는 연속 목록 인자를 붙인다. 연속 3회 절단을 위해 900프레임을 쓴다.
    $argsList = @('-skeletal-break-demo', "$($Case.demo)", '-skeletal-break-demo-delay', '2', '-skeletal-multi-cut', '1',
        '-cut-perf-quiet', '0', '-physics-query-exit', '900', '-skeletal-break-demo-cut-time', '0') + @($Case.extra | Where-Object { $_ }) + @($ExtraArgs)
    if ($Case.planes.Count -gt 1) {
        $argsList += @('-ma-plane-list', (New-PlaneList $Case.model $Case.planes))
    } else {
        $p = Get-PlaneText $Case.model $Case.planes[0]
        $argsList += @('-ma-plane-center', $p[0], '-ma-plane-normal', $p[1], '-ma-plane-half-width', $p[2], '-ma-plane-half-height', $p[3])
    }

    # 로그 시작 위치를 실행 직전에 고정하고 자식 프로세스 핸들을 보존한다.
    $arguments = ($argsList | ForEach-Object { ConvertTo-NativeArgument $_ }) -join ' '
    $offset = Get-LogOffset
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $process = $null
    $run = @{ exit = $null; timeout = $false; launchError = ''; copyError = ''; wall = 0 }
    try {
        $process = Start-Process -FilePath $Exe -ArgumentList $arguments -WorkingDirectory $WorkDir -WindowStyle Hidden -PassThru
        $null = $process.Handle
        if (-not $process.WaitForExit($TimeoutSec * 1000)) {
            $run.timeout = $true
            try { $process.Kill() } catch { if (-not $process.HasExited) { throw } }
            $process.WaitForExit()
        }
        $run.exit = $process.ExitCode
    } catch {
        $run.launchError = $_.Exception.Message
    } finally {
        # 사례별 로그와 경과 시간을 보존한 뒤 프로세스 핸들을 해제한다.
        $watch.Stop()
        $run.wall = [math]::Round($watch.Elapsed.TotalSeconds, 3)
        if ($process) { $process.Dispose() }
        try { Copy-NewLog $offset (Join-Path $OutDir "$($Case.id).log") } catch { $run.copyError = $_.Exception.Message }
    }
    return $run
}

# MASTAT 한 줄의 key=value 쌍(따옴표 값 포함)을 해시테이블로 바꾼다.
function ConvertFrom-StatLine([string]$Line) {
    # 따옴표로 묶인 reason은 따옴표를 벗겨 보관한다.
    $h = @{}
    foreach ($m in [regex]::Matches($Line, '(\w+)=("[^"]*"|\S+)')) { $h[$m.Groups[1].Value] = $m.Groups[2].Value.Trim('"') }
    return $h
}

# 로그에서 요청별 최종 MASTAT, MAEXC 개수, MASEQ 줄을 모은다.
function Read-CutLog([string]$Path) {
    # 같은 request의 MASTAT는 뒤의 것이 앞의 것(attempt=0)을 덮어쓰는 최종 결과다.
    $res = @{ stats = [ordered]@{}; maexc = 0; maseq = ''; text = '' }
    foreach ($line in [IO.File]::ReadLines($Path)) {
        if ($line -match '\bMASTAT\b') { $s = ConvertFrom-StatLine $line; if ($s.request) { $res.stats[[string]$s.request] = $s } }
        elseif ($line -match '\bMAEXC\b') { $res.maexc++ }
        elseif ($line -match '\bMASEQ\b') { $res.maseq = ($line -replace '^.*MASEQ\s*', '').Trim() }
        if ($line -match 'SP7b rejected: incoming=2\b') { $res.text += $line + "`n" }
    }
    return $res
}

# 문자열이나 토큰 배열을 나누고 엔진의 옵션/값 순회 규칙으로 지정 옵션의 마지막 값을 구한다.
function Get-LastOptionValue([string[]]$Arguments, [string]$Option) {
    # 공백으로 토큰을 나누고 빈 입력은 빈 토큰 목록으로 처리한다.
    $tokens = @(($Arguments -join ' ') -split '\s+' | Where-Object { $_ })
    $lastValue = $null

    # GatherArgs처럼 '-'로 시작하는 토큰은 다음 토큰을 값으로 소비하며 뒤의 값으로 덮어쓴다.
    for ($i = 0; $i -lt $tokens.Count; $i++) {
        if ($tokens[$i].StartsWith('-') -and $i + 1 -lt $tokens.Count) {
            if ($tokens[$i] -ceq $Option) { $lastValue = $tokens[$i + 1] }
            $i++
        }
    }

    # 옵션이 없으면 null을 반환하여 명시한 값과 구분한다.
    return $lastValue
}

# 사례의 종료 코드와 로그로 판정하고 CesiumMan 주입 2는 유효 owner 옵션에 따라 기대값을 고른다.
function Get-CaseClass([hashtable]$Case, [hashtable]$Run, [hashtable]$Log) {
    # 비정상 종료와 시간 초과는 최우선으로 CRASH이다.
    $expected = $Case.planes.Count
    if ($Run.timeout -or $Run.launchError -or $null -eq $Run.exit -or ($Run.exit -ne 0 -and $Run.exit -ne 1)) { return 'CRASH' }

    # 알려진 RigRoot 거절 칸은 종료 코드 1과 incoming=2 거절 줄이 있으면 기대 거절이다.
    if ($Case.expectReject -and $Run.exit -eq 1 -and $Log.text) { return 'EXPECTED-REJECT' }

    # 로그 복사 실패, 예외, 요청 결과 누락, 연속 목록 미완료는 FAIL이다.
    if ($Run.copyError -or $Log.maexc -gt 0 -or $Log.stats.Count -lt $expected) { return 'FAIL' }
    if ($expected -gt 1 -and $Log.maseq -notmatch "^done n=$expected(\s|$)") { return 'FAIL' }

    # 피부 오염과 게시된 채 종료 코드 1은 FAIL이다.
    foreach ($s in $Log.stats.Values) {
        if ([long]$s.SKINSTALE -gt 0 -and $s.skin_checked -eq '1') { return 'FAIL' }
        if ($Run.exit -eq 1 -and $s.outcome -eq 'published') { return 'FAIL' }
    }

    # 실패 주입 칸은 주입이 실제로 적용되었는지 마지막 MASTAT로 확인한다.
    $final = @($Log.stats.Values)[-1]
    if ($Case.inject -eq 1 -and -not ($final.attempt -eq '1' -and $final.outcome -eq 'rejected' -and $final.reason -match 'Missing')) { return 'FAIL' }
    if ($Case.inject -eq 2) {
        # owner와 extract가 모두 켜진 CesiumMan 10은 Xbot과 같은 재시도 게시를 기대하며 옵션이 없으면 기본값 1이다.
        $ownerValue = Get-LastOptionValue $ExtraArgs '-ma-comp-owner'
        $extractValue = Get-LastOptionValue $ExtraArgs '-ma-comp-extract'
        $ownerEffective = ($null -eq $ownerValue -or $ownerValue -eq '1') -and
            ($null -eq $extractValue -or $extractValue -eq '1')
        if ($Case.model -eq 'CesiumMan' -and -not $ownerEffective) {
            if (-not ($final.attempt -eq '1' -and $final.outcome -eq 'rejected' -and $final.reason -match '^uncapped [1-9][0-9]*$')) { return 'FAIL' }
        } elseif (-not ($final.attempt -eq '1' -and $final.outcome -eq 'published')) { return 'FAIL' }
    }

    # 일반 칸과 주입 칸의 열린 경계 거절은 사유 열을 유지한 별도 합계로 집계한다.
    if (@($Log.stats.Values | Where-Object { $_.outcome -eq 'rejected' -and $_.reason -match '^uncapped [1-9][0-9]*$' }).Count) { return 'REJECTED' }

    # 주입 칸이 아닌데 최종 거절이 있으면 PASS가 아니라 REJECTED로 구분한다.
    if (-not $Case.inject -and @($Log.stats.Values | Where-Object { $_.outcome -eq 'rejected' }).Count) { return 'REJECTED' }
    return 'PASS'
}

# 실제 출력 전에 저장소 밖 경로와 실행 입력을 검증한다.
$OutDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir)
Assert-OutsideRepo $OutDir
$Exe = (Resolve-Path -LiteralPath $Exe).ProviderPath
$WorkDir = (Resolve-Path -LiteralPath $WorkDir).ProviderPath
$caseTable = @(New-CaseTable)
foreach ($id in $Cases) { if ($caseTable.id -notcontains $id) { throw "Unknown case: $id (e.g. Xbot-01-both-thighs)" } }
$selected = @($caseTable | Where-Object { -not $Cases.Count -or $Cases -contains $_.id })
New-Item -ItemType Directory -Path $OutDir -Force | Out-Null

# 사례를 순차 실행하여 공유 patch 로그와 GPU 작업이 겹치지 않게 하고 요청별 행을 만든다.
$rows = @(
    foreach ($case in $selected) {
        $run = Invoke-Run $case
        $log = Read-CutLog (Join-Path $OutDir "$($case.id).log")
        $class = Get-CaseClass $case $run $log
        $keys = @($log.stats.Keys)
        if (-not $keys.Count) { $keys = @('') }
        foreach ($k in $keys) {
            $s = if ($k) { $log.stats[$k] } else { @{} }
            [pscustomobject][ordered]@{ id = $case.id; model = $case.model; cell = ($case.id -replace '^[^-]+-', ''); exit = $(if ($run.timeout) { '' } else { $run.exit }); timeout = [int]$run.timeout
                class = $class; request = $k; outcome = $s.outcome; reason = $s.reason; attempt = $s.attempt
                uncapped = $s.uncapped; SKINSTALE = $s.SKINSTALE; skin_checked = $s.skin_checked
                first_ms = $s.first_ms; retry_ms = $s.retry_ms; total_ms = $s.total_ms; maexc = $log.maexc; maseq = $log.maseq }
        }
    }
)

# CSV와 사람이 읽는 Markdown 요약을 쓴다.
$rows | Export-Csv -LiteralPath (Join-Path $OutDir 'summary.csv') -NoTypeInformation -Encoding UTF8
$md = @('| id | exit | timeout | class | req | outcome | reason | attempt | uncapped | SKINSTALE | checked | total_ms | MAEXC | MASEQ |', '|---|---|---|---|---|---|---|---|---|---|---|---|---|---|')
foreach ($r in $rows) {
    # 표 칸 안의 '|'는 이스케이프한다.
    $cells = @($r.id, $r.exit, $r.timeout, $r.class, $r.request, $r.outcome, $r.reason, $r.attempt, $r.uncapped,
        $r.SKINSTALE, $r.skin_checked, $r.total_ms, $r.maexc, $r.maseq) | ForEach-Object { "$_" -replace '\|', '\|' }
    $md += '| ' + ($cells -join ' | ') + ' |'
}
Set-Content -LiteralPath (Join-Path $OutDir 'summary.md') -Value $md -Encoding UTF8

# 합계를 출력한다. CRASH, SKINSTALE 요청 수, uncapped가 남은 사례 목록을 보여 준다.
$byCase = $rows | Group-Object id
$classCount = @{}
foreach ($g in $byCase) { $classCount[$g.Group[0].class] = 1 + [int]$classCount[$g.Group[0].class] }
$stale = @($rows | Where-Object { $_.SKINSTALE -and [long]$_.SKINSTALE -gt 0 -and $_.skin_checked -eq '1' }).Count
$unchecked = @($rows | Where-Object { $_.outcome -eq 'published' -and $_.skin_checked -ne '1' }).Count
$open = @($rows | Where-Object { $_.uncapped -and [long]$_.uncapped -gt 0 } | ForEach-Object { "$($_.id)#$($_.request)" })
Write-Host ("cases={0} PASS={1} FAIL={2} CRASH={3} EXPECTED-REJECT={4} REJECTED={5} SKINSTALE>0(checked) requests={6} published-unchecked={7} uncapped>0=[{8}]" -f `
    $byCase.Count, [int]$classCount['PASS'], [int]$classCount['FAIL'], [int]$classCount['CRASH'], [int]$classCount['EXPECTED-REJECT'],
    [int]$classCount['REJECTED'], $stale, $unchecked, ($open -join ','))

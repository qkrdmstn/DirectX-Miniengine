# CB-2b: 절단 경로 전체 성능 측정 실행기. 사례x변형x반복마다 ModelViewer를 순차 실행하고 CUTEND 로그로 통계를 낸다.
[CmdletBinding()]
param(
    [string]$Set = 'bench',
    [int]$N = 10,
    [int]$GpuN = -1,
    [string]$OutDir = '',
    [string]$ExePath = '',
    [string]$WorkDir = '',
    [string]$ExtraArgs = '',
    [int]$TimeoutSec = 120,
    [int]$ExitFrames = 360,
    [int]$LockTimeoutSec = 3600,
    [switch]$Resume
)

$ErrorActionPreference = 'Stop'
$here = if ($PSScriptRoot) {
    $PSScriptRoot
} elseif ($MyInvocation.MyCommand.Path) {
    Split-Path -Parent $MyInvocation.MyCommand.Path
} else {
    (Get-Location).Path
}
$inv = [Globalization.CultureInfo]::InvariantCulture
$script:LockPath = Join-Path $env:TEMP 'claude-modelviewer.lock'
$script:lockToken = $null

# 공통 사례 정의(평면 표, 단위 환산, 사례 표 생성기)를 읽어 온다.
. (Join-Path $here 'CutCases.ps1')

# 측정 사례 목록이다. CesiumMan 04 shoulder·06 hand는 owner 경로에서 cpu-island도 "P=0 pending"으로 거절되어 뺐다(CB-2b 확인).
$BenchCases = @('CesiumMan-01-both-thighs', 'CesiumMan-02-waist', 'CesiumMan-03-spine-arms',
    'CesiumMan-05-knee', 'Xbot-01-both-thighs', 'Xbot-02-waist', 'Xbot-03-spine-arms')
$QuickCases = @('CesiumMan-01-both-thighs', 'CesiumMan-02-waist', 'Xbot-01-both-thighs')
$Variants = @(@{ name = 'cpu-island'; arg = @('-island-gpu', '0') }, @{ name = 'gpu-label'; arg = @('-island-gpu', '1') })

# 출력 경로와 조상에 저장소 경로나 우회 연결이 없는지 검사한다.
function Assert-OutsideRepo([string]$Path, [string]$Repo) {
    # 정규화된 경로의 각 조상을 검사하여 경계와 junction 우회를 차단한다.
    $node = [IO.Path]::GetFullPath($Path)
    while ($node) {
        if ($node.TrimEnd('\') -ieq $Repo) { throw "OutDir must be outside the repo: $Path" }
        if (Test-Path -LiteralPath $node) {
            $item = Get-Item -LiteralPath $node -Force
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "OutDir ancestors must not be reparse points: $node" }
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

# 문자열을 InvariantCulture로 해석해 실수로 돌려준다. 실패하면 NaN이다.
function ConvertTo-Number([string]$Text) {
    # 해석 실패는 예외 대신 NaN으로 바꾼다.
    $v = 0.0
    if ([double]::TryParse($Text, [Globalization.NumberStyles]::Float, $inv, [ref]$v)) { return $v }
    return [double]::NaN
}

# 한 줄의 key=value 쌍(따옴표 값 포함)을 해시테이블로 바꾼다.
function ConvertFrom-StatLine([string]$Line) {
    # 따옴표로 묶인 값은 따옴표를 벗겨 보관한다.
    $h = @{}
    foreach ($m in [regex]::Matches($Line, '(\w+)=("[^"]*"|\S+)')) { $h[$m.Groups[1].Value] = $m.Groups[2].Value.Trim('"') }
    return $h
}

# 사례와 변형과 타이머 설정으로 ModelViewer 인수 목록을 만든다.
function New-RunArguments([hashtable]$Case, [hashtable]$Variant, [int]$Gpu, [string]$RawFile) {
    # 사례 공통 인수와 단일 평면 인수를 구성한다.
    $p = Get-PlaneText $Case.model $Case.planes[0]
    $list = @('-skeletal-break-demo', "$($Case.demo)", '-skeletal-break-demo-delay', '2', '-skeletal-multi-cut', '1',
        '-skeletal-break-demo-cut-time', '0', '-physics-query-exit', "$ExitFrames",
        '-ma-plane-center', $p[0], '-ma-plane-normal', $p[1], '-ma-plane-half-width', $p[2], '-ma-plane-half-height', $p[3])

    # 측정 로그 인수와 변형 인수와 사용자 추가 인수를 뒤에 붙인다.
    $list += @('-cut-perf-log', $RawFile, '-cut-perf-quiet', '1', '-cut-perf-focus', '0', '-cut-perf-gpu', "$Gpu",
        '-ma-comp-owner', '1', '-ma-comp-extract', '1', '-cap-loop-local-cross', '1') + $Variant.arg
    $list += @($ExtraArgs.Trim() -split '\s+' | Where-Object { $_ })
    return $list
}

# 다른 세션의 ModelViewer와 1초간 CPU를 0.1초 넘게 쓴 MSBuild(유휴 재사용 노드 제외) 수를 센다(자기 자식 PID는 제외).
function Get-OtherCount([int]$OwnPid = 0) {
    # ModelViewer는 자기 자식을 뺀 개수를 센다.
    $mv = @(Get-Process -Name ModelViewer -ErrorAction SilentlyContinue | Where-Object { $_.Id -ne $OwnPid }).Count

    # MSBuild는 1초 사이 CPU 시간이 늘어난 것만 활성으로 본다.
    $a = @{}
    Get-Process -Name MSBuild -ErrorAction SilentlyContinue | ForEach-Object { $a[$_.Id] = $_.CPU }
    Start-Sleep -Milliseconds 1000
    $busy = @(Get-Process -Name MSBuild -ErrorAction SilentlyContinue | Where-Object { $a.ContainsKey($_.Id) -and ($_.CPU - $a[$_.Id]) -gt 0.1 }).Count

    # 대기 안내 메시지용으로 두 개수를 따로 보관한다.
    $script:otherMv = $mv
    $script:otherBusy = $busy
    return $mv + $busy
}

# 잠금 파일 내용에서 소유자 pid를 읽는다. 없거나 읽지 못하면 0이다.
function Get-LockOwnerPid {
    # 파일이 없으면 0을 돌려준다.
    if (-not (Test-Path -LiteralPath $script:LockPath)) { return 0 }

    # 첫 pid= 값을 정수로 읽는다.
    try {
        $text = [IO.File]::ReadAllText($script:LockPath)
        if ($text -match 'pid=(\d+)') { return [int]$Matches[1] }
    } catch { }
    return 0
}

# 잠금 파일이 없고 다른 ModelViewer/MSBuild가 없을 때까지 기다린 뒤 잠금을 원자적으로 만든다.
# 제한 시간을 넘기면 남의 잠금은 지우지 않고 소유자 pid를 알린 뒤 종료 코드 2로 끝낸다.
function Enter-BenchLock {
    # 이번 잠금의 토큰과 대기 시계를 준비한다.
    $lock = $script:LockPath
    $token = [guid]::NewGuid().ToString('N')
    $warned = $false
    $wait = [Diagnostics.Stopwatch]::StartNew()
    $lastNotice = -30.0

    while ($true) {
        if (Test-Path -LiteralPath $lock) {
            # 오래된 잠금(60분 초과)은 보고만 하고 계속 기다린다.
            $ageMin = ((Get-Date) - (Get-Item -LiteralPath $lock).LastWriteTime).TotalMinutes
            if (-not $warned -and $ageMin -gt 60) {
                Write-Host "WARN: stale lock older than 60 min (not deleting): $lock"
                $warned = $true
            }
        } elseif ((Get-OtherCount) -eq 0) {
            # CreateNew로 잠금 파일을 만든다. 경쟁에 지거나 접근이 거부되면 다시 기다린다.
            $fs = $null
            try {
                $fs = [IO.File]::Open($lock, 'CreateNew', 'Write', 'None')
            } catch [IO.IOException] {
                $fs = $null
            } catch [UnauthorizedAccessException] {
                $fs = $null
            }

            # 만든 파일에 pid, 토큰, 시각을 쓴다. 쓰기에 실패하면 내 파일을 지우고 다시 던진다.
            if ($fs) {
                try {
                    $bytes = [Text.Encoding]::ASCII.GetBytes("pid=$PID tok=$token time=$(Get-Date -Format s)")
                    $fs.Write($bytes, 0, $bytes.Length)
                } catch {
                    $fs.Dispose()
                    Remove-Item -LiteralPath $lock -Force -ErrorAction SilentlyContinue
                    throw
                } finally {
                    $fs.Dispose()
                }

                # 토큰을 보관하고 대기 시간을 누적한 뒤 돌아간다.
                $script:lockToken = $token
                $script:lockWait += [math]::Round($wait.Elapsed.TotalSeconds, 1)
                return
            }
        }

        # 제한 시간을 넘기면 소유자를 알리고 종료 코드 2로 끝낸다.
        if ($wait.Elapsed.TotalSeconds -gt $LockTimeoutSec) {
            $ownerPid = Get-LockOwnerPid
            if ($ownerPid -gt 0) {
                $alive = [bool](Get-Process -Id $ownerPid -ErrorAction SilentlyContinue)
                Write-Host "ERROR: lock wait exceeded ${LockTimeoutSec}s; lock owner pid=$ownerPid alive=$alive ($lock)"
            } else {
                Write-Host "ERROR: lock wait exceeded ${LockTimeoutSec}s; no lock owner (other ModelViewer/MSBuild still running)"
            }
            Write-Host 'exit code 2'
            exit 2
        }

        # 대기 이유를 처음 한 번, 이후 30초마다 알린다.
        if (($wait.Elapsed.TotalSeconds - $lastNotice) -ge 30) {
            $lastNotice = $wait.Elapsed.TotalSeconds
            if (Test-Path -LiteralPath $lock) {
                Write-Host "waiting: lock file held by pid=$(Get-LockOwnerPid) ($lock)"
            } else {
                Write-Host "waiting: other ModelViewer=$($script:otherMv) busy MSBuild=$($script:otherBusy)"
            }
        }

        # 5초 쉬고 다시 확인한다.
        Start-Sleep -Seconds 5
    }
}

# 내가 만든 잠금 파일만 지운다. 토큰이 다르거나 없으면 아무것도 하지 않는다.
function Exit-BenchLock {
    # 내 토큰이 없으면 잠금을 잡은 적이 없으므로 끝낸다.
    if (-not $script:lockToken) { return }

    # 파일 내용에 내 토큰이 있을 때만 지운다.
    $lock = $script:LockPath
    try {
        if (Test-Path -LiteralPath $lock) {
            $text = [IO.File]::ReadAllText($lock)
            if ($text -match "tok=$($script:lockToken)") { Remove-Item -LiteralPath $lock -Force }
        }
    } catch { }
    $script:lockToken = $null
}

# 프로세스 하나를 숨김 실행하고 제한 시간 초과 시 종료한다. 종료 코드와 소요 시간을 돌려준다.
function Invoke-Run([string[]]$ArgsList) {
    # 인수를 하나의 명령행으로 합치고 시계를 시작한다.
    $arguments = ($ArgsList | ForEach-Object { ConvertTo-NativeArgument $_ }) -join ' '
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $process = $null
    $run = @{ exit = $null; timeout = $false; launchError = ''; wall = 0.0; others = 0 }

    # 실행 후 시간 초과면 강제 종료하고 종료 코드를 읽는다. 실행 직전과 직후에 다른 프로세스를 한 번씩만 표본한다.
    try {
        $before = Get-OtherCount
        $process = Start-Process -FilePath $script:Exe -ArgumentList $arguments -WorkingDirectory $script:Work -WindowStyle Hidden -PassThru
        $null = $process.Handle
        if (-not $process.WaitForExit($TimeoutSec * 1000)) {
            $run.timeout = $true
            try { $process.Kill() } catch { if (-not $process.HasExited) { throw } }
            $process.WaitForExit()
        }
        $run.exit = $process.ExitCode
        $run.others = [math]::Max($before, (Get-OtherCount $process.Id))
    } catch {
        $run.launchError = $_.Exception.Message
    } finally {
        # 경과 시간을 기록하고 아직 살아 있는 자식은 종료한 뒤 핸들을 해제한다.
        $watch.Stop()
        $run.wall = [math]::Round($watch.Elapsed.TotalSeconds, 2)
        if ($process -and -not $process.HasExited) {
            try { $process.Kill() } catch { }
        }
        if ($process) { $process.Dispose() }
    }
    return $run
}

# 원시 로그에서 머리 줄, CUTEND, CUTTER 합계, GPU -whole 합계를 읽어 실행 기록에 채운다.
function Read-RawLog([string]$Path, [hashtable]$Rec) {
    # 결과 칸을 비워 둔다.
    $Rec.cutend = @()
    $Rec.cutter = @{}
    $Rec.gpu = @{}
    $Rec.header = @()

    # 파일이 없으면 빈 결과로 둔다.
    if (-not (Test-Path -LiteralPath $Path)) { return }

    # 줄 종류별로 값을 모은다. CUTEND, CUTTER, GPU를 먼저 보고 머리 줄은 마지막에 본다. CUTTER는 여러 줄이면 합산한다.
    foreach ($line in [IO.File]::ReadLines($Path)) {
        if ($line -match '\bCUTEND\b') {
            $Rec.cutend += , (ConvertFrom-StatLine $line)
        } elseif ($line -match '\bCUTTER\b') {
            $f = ConvertFrom-StatLine $line
            foreach ($k in 'gpu_ms', 'clip', 'boundary', 'cap', 'finalize') {
                if ($f.ContainsKey($k)) { $Rec.cutter[$k] = [double]$Rec.cutter[$k] + (ConvertTo-Number $f[$k]) }
            }
        } elseif ($line -match '\bGPU\b' -and $line -match 'name=(\S+)') {
            $name = $Matches[1].Trim('"')
            $f = ConvertFrom-StatLine $line
            if ($name -like '*-whole' -and $f.ContainsKey('us')) { $Rec.gpu[$name] = [double]$Rec.gpu[$name] + (ConvertTo-Number $f.us) }
        } elseif ($line -cmatch '^(MACHINE|DISPLAY|BUILD)\s') {
            $Rec.header += $line.Trim()
        }
    }
}

# 실행 기록의 유효 여부와 사유와 표시 항목을 정한다.
function Set-Validity([hashtable]$Rec) {
    # 판정 칸을 초기화한다.
    $Rec.valid = $false
    $Rec.reason = ''
    $Rec.flags = @()

    # 프로세스 수준 실패를 먼저 본다.
    $r = $Rec.run
    if ($r.launchError) {
        $Rec.reason = "launch error: $($r.launchError)"
        return
    }
    if ($r.timeout) {
        $Rec.reason = 'timeout'
        return
    }
    if ($null -eq $r.exit -or ($r.exit -ne 0 -and $r.exit -ne 1)) {
        $Rec.reason = "crash/nonzero exit=$($r.exit)"
        return
    }

    # CUTEND 개수와 결과를 본다.
    if ($Rec.cutend.Count -eq 0) {
        $Rec.reason = 'missing CUTEND'
        return
    }
    if ($Rec.cutend.Count -gt 1) {
        $Rec.reason = "duplicate CUTEND x$($Rec.cutend.Count)"
        return
    }
    $e = $Rec.cutend[0]
    $Rec.end = $e
    if ($e.outcome -ne 'published') {
        $Rec.reason = "rejected: $($e.reason)"
        return
    }
    if ($e.camera_moved -ne '0') {
        $Rec.reason = "camera_moved=$($e.camera_moved)"
        return
    }
    if ($r.exit -ne 0) {
        $Rec.reason = "published but exit=$($r.exit)"
        return
    }

    # 유효 표본이고 폴백과 flush는 표시만 한다.
    $Rec.valid = $true
    if ((ConvertTo-Number $e.log_flushes) -gt 0) { $Rec.flags += "log_flushes=$($e.log_flushes)" }
    if ($e.island -eq 'gpu-fallback') { $Rec.flags += "island=gpu-fallback($($e.fallback_reason))" }
}

# 값 목록의 n, 평균, p50, p95, 최대를 구한다(최근접 순위 백분위).
function Get-Stat([double[]]$Values) {
    # 정렬하고 순위 인덱스로 백분위를 고른다.
    $s = @($Values | Sort-Object)
    $n = $s.Count
    $i50 = [math]::Max(0, [math]::Ceiling(0.5 * $n) - 1)
    $i95 = [math]::Max(0, [math]::Ceiling(0.95 * $n) - 1)
    return @{ n = $n; mean = ($s | Measure-Object -Average).Average; p50 = $s[$i50]; p95 = $s[$i95]; max = $s[$n - 1] }
}

# 유효 표본 하나의 단계별 값 해시테이블을 만든다.
function Get-StageValues([hashtable]$Rec) {
    # 두 타이머 설정 공통 단계를 담는다.
    $e = $Rec.end
    $v = @{ total_ms = (ConvertTo-Number $e.total_ms); first_ms = (ConvertTo-Number $e.first_ms); frames = (ConvertTo-Number $e.frames) }

    # GPU 타이머를 켠 실행은 CUTTER와 GPU 합계를 더한다.
    if ($Rec.gpuTimers -eq 1) {
        foreach ($k in $Rec.cutter.Keys) { $v[$(if ($k -eq 'gpu_ms') { 'cutter_gpu_ms' } else { "cutter_$k" })] = $Rec.cutter[$k] }
        foreach ($k in $Rec.gpu.Keys) { $v["gpu_us_$k"] = $Rec.gpu[$k] }
    }
    return $v
}

# 실수 값을 소수 셋째 자리까지 InvariantCulture 문자열로 만든다.
function Format-Num($x) {
    # NaN과 null은 '-'로 표시한다.
    if ($null -eq $x -or ($x -is [double] -and [double]::IsNaN($x))) { return '-' }
    return ([double]$x).ToString('0.###', $inv)
}

# island 값(폴백 사유 포함)별 표본 수를 한 줄 문자열로 만든다.
function Get-IslandCounts([object[]]$Recs) {
    # island와 fallback_reason 조합으로 묶어 센다.
    if (-not $Recs.Count) { return 'none' }
    $groups = $Recs | Group-Object { if ($_.end.island -eq 'gpu-fallback') { "gpu-fallback($($_.end.fallback_reason))" } else { $_.end.island } }
    return (($groups | ForEach-Object { "$($_.Name)=$($_.Count)" }) -join ' ')
}

# 유효 표본 목록에서 NaN이 아닌 total_ms 값만 모아 돌려준다.
function Get-TotalValues([object[]]$Recs) {
    # 값을 숫자로 바꿔 NaN은 건너뛴다.
    $vals = New-Object System.Collections.Generic.List[double]
    foreach ($r in $Recs) {
        $x = ConvertTo-Number $r.end.total_ms
        if (-not [double]::IsNaN($x)) { $vals.Add($x) }
    }
    return $vals.ToArray()
}

# 인수를 검사해 잘못되면 메시지를 내고 종료 코드 3으로 끝낸다.
function Test-Arguments {
    # 값 범위를 수동으로 검사한다.
    $bad = @()
    if ($Set -notin 'quick', 'bench') { $bad += "-Set must be quick or bench (got '$Set')" }
    if ($N -lt 1) { $bad += "-N must be >= 1 (got $N)" }
    if ($GpuN -ne -1 -and $GpuN -lt 1) { $bad += "-GpuN must be >= 1 (got $GpuN)" }
    if ($TimeoutSec -lt 1) { $bad += "-TimeoutSec must be >= 1 (got $TimeoutSec)" }
    if ($ExitFrames -lt 1) { $bad += "-ExitFrames must be >= 1 (got $ExitFrames)" }
    if ($LockTimeoutSec -lt 1) { $bad += "-LockTimeoutSec must be >= 1 (got $LockTimeoutSec)" }
    if ($Resume -and -not $OutDir) { $bad += '-Resume requires -OutDir' }

    # 오류가 있으면 모두 출력하고 종료한다.
    if ($bad.Count) {
        $bad | ForEach-Object { Write-Host "ERROR: $_" }
        Write-Host 'exit code 3'
        exit 3
    }
}

# 패키지 또는 저장소 레이아웃에 맞춰 exe와 작업 폴더와 출력 폴더를 정하고 없으면 종료 코드 2로 끝낸다.
function Resolve-Paths {
    # 패키지(bin\ModelViewer.exe)인지 저장소 빌드인지 판별한다.
    $repo = [IO.Path]::GetFullPath((Join-Path $here '..\..')).TrimEnd('\')
    $packaged = Test-Path -LiteralPath (Join-Path $here 'bin\ModelViewer.exe')
    $stamp = Get-Date -Format 'yyyyMMdd-HHmmss'

    # 지정하지 않은 exe와 작업 폴더와 출력 폴더는 레이아웃별 기본값을 쓴다.
    if (-not $ExePath) {
        $script:ExePath = if ($packaged) { Join-Path $here 'bin\ModelViewer.exe' } else { Join-Path $repo 'MiniEngine\Build\x64\Release\Output\ModelViewer\ModelViewer.exe' }
    }
    if (-not $WorkDir) {
        $script:WorkDir = if ($packaged) { Join-Path $here 'work' } else { Join-Path $repo 'MiniEngine\ModelViewer' }
    }
    if (-not $OutDir) {
        $script:OutDir = if ($packaged) { Join-Path $here "out\$stamp" } else { Join-Path $env:TEMP "CutBench\$stamp" }
    }

    # exe와 작업 폴더와 모델 자산이 없으면 종료 코드 2이다.
    $missing = @()
    if (-not (Test-Path -LiteralPath $script:ExePath -PathType Leaf)) { $missing += "exe not found: $($script:ExePath)" }
    if (-not (Test-Path -LiteralPath $script:WorkDir -PathType Container)) {
        $missing += "work dir not found: $($script:WorkDir)"
    } else {
        foreach ($m in 'Xbot.glb', 'CesiumMan.glb') {
            if (-not (Test-Path -LiteralPath (Join-Path $script:WorkDir "Models\$m"))) { $missing += "asset not found: Models\$m" }
        }
    }
    if ($missing.Count) {
        $missing | ForEach-Object { Write-Host "ERROR: $_" }
        Write-Host 'exit code 2'
        exit 2
    }

    # 실제 exe와 작업 폴더 경로를 확정한다.
    $script:Exe = (Resolve-Path -LiteralPath $script:ExePath).ProviderPath
    $script:Work = (Resolve-Path -LiteralPath $script:WorkDir).ProviderPath

    # 저장소 모드에서는 출력 폴더가 저장소 밖이어야 한다.
    $script:OutDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($script:OutDir)
    if (-not $packaged) {
        try {
            Assert-OutsideRepo $script:OutDir $repo
        } catch {
            Write-Host "ERROR: $($_.Exception.Message)"
            Write-Host 'exit code 3'
            exit 3
        }
    }
}

# 원시 로그가 이미 있고 CUTEND 줄이 있으면 재개 시 다시 실행하지 않아도 되는 표본이다.
function Test-ResumableRaw([string]$Path) {
    # 파일이 없으면 다시 실행해야 한다.
    if (-not (Test-Path -LiteralPath $Path)) { return $false }

    # CUTEND 줄이 하나라도 있으면 끝까지 기록된 로그로 본다.
    foreach ($line in [IO.File]::ReadLines($Path)) {
        if ($line -match '\bCUTEND\b') { return $true }
    }
    return $false
}

# 실행하지 못한 표본을 무효 기록으로 만든다(예기치 않은 스크립트 오류용).
function New-ErrorRecord([hashtable]$Case, [hashtable]$Variant, [int]$Gpu, [int]$Rep, [string]$File, [string]$Message) {
    # 비어 있는 실행 결과와 판정 칸을 가진 기록을 돌려준다.
    $run = @{ exit = $null; timeout = $false; launchError = ''; wall = 0.0; others = 0 }
    return @{ case = $Case.id; variant = $Variant.name; gpuTimers = $Gpu; rep = $Rep; file = $File; run = $run
        valid = $false; reason = "script error: $Message"; flags = @(); cutend = @(); cutter = @{}; gpu = @{}; header = @() }
}

# ---- 본문: 인수 검사, 경로 결정, 순차 실행 ----
Test-Arguments
if ($GpuN -eq -1) { $GpuN = [int][math]::Ceiling($N / 2.0) }
Resolve-Paths

# 출력 폴더를 만든다. 실패하면 종료 코드 4이다.
$rawDir = Join-Path $OutDir 'raw'
try {
    New-Item -ItemType Directory -Path $rawDir -Force | Out-Null
} catch {
    Write-Host "ERROR: cannot create output dir: $($_.Exception.Message)"
    Write-Host 'exit code 4'
    exit 4
}

# 사례 목록을 사례 표에서 찾고 없는 사례 번호가 있으면 종료 코드 3으로 끝낸다.
$ids = if ($Set -eq 'quick') { $QuickCases } else { $BenchCases }
$table = @(New-CaseTable)
$cases = @($ids | ForEach-Object {
    $id = $_
    $table | Where-Object { $_.id -eq $id } | Select-Object -First 1
})
$knownIds = @($table | ForEach-Object { $_.id })
$unknown = @($ids | Where-Object { $_ -notin $knownIds })
if ($unknown.Count) {
    $unknown | ForEach-Object { Write-Host "ERROR: unknown case id: $_" }
    Write-Host 'exit code 3'
    exit 3
}

# 사례, 타이머 설정, 반복 순서대로 실행한다. 반복마다 변형 순서를 교대한다.
$recs = New-Object System.Collections.Generic.List[hashtable]
$header = @()
$script:lockWait = 0
foreach ($case in $cases) {
    # 사례 하나의 실행 묶음 동안 잠금을 잡고 끝나면 반드시 푼다.
    try {
        $locked = $false
        foreach ($g in 0, 1) {
            $reps = if ($g -eq 0) { $N } else { $GpuN }
            for ($rep = 0; $rep -le $reps; $rep++) {
                $order = if ($rep % 2 -eq 0) { @(0, 1) } else { @(1, 0) }
                foreach ($vi in $order) {
                    $variant = $Variants[$vi]
                    $file = "$($case.id)_$($variant.name)_g${g}_r$rep.txt"
                    $rawPath = Join-Path $rawDir $file

                    # 한 표본을 실행하고 로그를 읽어 유효성을 판정한다. 예기치 않은 오류는 무효 기록으로 남기고 계속한다.
                    try {
                        # 재개 모드에서 끝난 로그는 실행하지 않고 읽기만 한다. 아니면 첫 실행 전에 잠금을 잡고 옛 로그를 지운다.
                        $resumed = [bool]($Resume -and (Test-ResumableRaw $rawPath))
                        if ($resumed) {
                            $run = @{ exit = 0; timeout = $false; launchError = ''; wall = 0.0; others = 0 }
                        } else {
                            if (-not $locked) {
                                Enter-BenchLock
                                $locked = $true
                            }
                            if (Test-Path -LiteralPath $rawPath) { Remove-Item -LiteralPath $rawPath -Force }
                            $run = Invoke-Run (New-RunArguments $case $variant $g $rawPath)
                        }
                        $rec = @{ case = $case.id; variant = $variant.name; gpuTimers = $g; rep = $rep; file = $file; run = $run; resumed = [int]$resumed }
                        Read-RawLog $rawPath $rec
                        Set-Validity $rec
                    } catch {
                        $rec = New-ErrorRecord $case $variant $g $rep $file $_.Exception.Message
                    }

                    # 첫 머리 줄을 보관하고 기록을 쌓고 진행 줄을 출력한다.
                    if (-not $header.Count -and $rec.header.Count) { $header = $rec.header }
                    $recs.Add($rec)
                    Write-Host ("{0} valid={1} wall={2}s {3}" -f $file, $rec.valid, $rec.run.wall, $rec.reason)
                }
            }
        }
    } finally {
        Exit-BenchLock
    }
}

# 워밍업(rep 0)을 뺀 유효 표본의 단계별 값을 사례x변형x타이머x단계 키로 모은다. NaN 값은 건너뛴다.
$store = @{}
foreach ($rec in ($recs | Where-Object { $_.valid -and $_.rep -gt 0 })) {
    $vals = Get-StageValues $rec
    foreach ($stage in $vals.Keys) {
        $x = [double]$vals[$stage]
        if ([double]::IsNaN($x)) { continue }
        $key = "$($rec.case)|$($rec.variant)|$($rec.gpuTimers)|$stage"
        if (-not $store.ContainsKey($key)) { $store[$key] = New-Object System.Collections.Generic.List[double] }
        $store[$key].Add($x)
    }
}

# 전원 계획을 읽는다. 실패하면 n/a이다.
$power = 'n/a'
try {
    $pp = & powercfg /getactivescheme
    if ($LASTEXITCODE -eq 0 -and $pp) { $power = ($pp -join ' ').Trim() }
} catch {
    $power = 'n/a'
}

# 예시 명령에 지정된 선택 인수를 덧붙인다.
$cmd = "powershell -ExecutionPolicy Bypass -File .\Run-CutBench.ps1 -Set $Set -N $N -GpuN $GpuN -ExitFrames $ExitFrames"
if ($PSBoundParameters.ContainsKey('TimeoutSec')) { $cmd += " -TimeoutSec $TimeoutSec" }
if ($OutDir) { $cmd += " -OutDir '$OutDir'" }
if ($PSBoundParameters.ContainsKey('ExePath')) { $cmd += " -ExePath '$ExePath'" }
if ($PSBoundParameters.ContainsKey('WorkDir')) { $cmd += " -WorkDir '$WorkDir'" }
if ($ExtraArgs) { $cmd += " -ExtraArgs '$ExtraArgs'" }
if ($Resume) { $cmd += ' -Resume' }

# 머리 부분: 스키마, 날짜, 기기 줄, 인수, 예시 명령, 전원 계획을 쓴다.
$out = New-Object System.Collections.Generic.List[string]
$out.Add('cutbench 1')
$out.Add("date: $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')")
if ($header.Count) {
    $header | ForEach-Object { $out.Add($_) }
} else {
    $out.Add('MACHINE/DISPLAY/BUILD: n/a (no log header found)')
}
$out.Add("set=$Set N=$N GpuN=$GpuN ExitFrames=$ExitFrames TimeoutSec=$TimeoutSec ExtraArgs='$ExtraArgs'")
$out.Add("command: $cmd")
$out.Add("resumed runs: $(@($recs | Where-Object { $_.resumed -eq 1 }).Count)")
$out.Add('note: warm-up runs (rep 0) are excluded from statistics, but a failed warm-up still counts as a failure (exit code 1).')
$out.Add("power plan: $power")
$out.Add("other ModelViewer/MSBuild observed during runs: $(@($recs | Where-Object { $_.run.others -gt 0 }).Count) of $($recs.Count) runs; lock wait total: $($script:lockWait) s")
$out.Add('')

# 요약: 사례별 total p50, 비율, island 값 개수, gpu 전용 비율, 계측 오버헤드를 쓴다. gpu-label은 owner 경로에서 대부분 island=gpu-fallback(owner-cpu-classify)이 정상이다.
$out.Add('== summary (total_ms p50, g0 = GPU timers off) ==')
$out.Add('# gpu-label under owner mostly shows island=gpu-fallback fallback_reason=owner-cpu-classify by design (GPU island label + CPU classify).')
$out.Add('# gpu-label p50 covers all valid samples; gpu-only p50/ratio uses island=gpu samples only (decision 1 of CutBenchScene.md).')
foreach ($case in $cases) {
    # 변형과 타이머 설정별 total p50을 모은다.
    $p = @{}
    foreach ($vn in 'cpu-island', 'gpu-label') {
        foreach ($g in 0, 1) {
            $k = "$($case.id)|$vn|$g|total_ms"
            $p["$vn$g"] = if ($store.ContainsKey($k)) { (Get-Stat $store[$k].ToArray()).p50 } else { $null }
        }
    }

    # gpu-label 전체 유효 표본 기준 p50과 비율과 island 분포를 쓴다.
    $gl = @($recs | Where-Object { $_.valid -and $_.rep -gt 0 -and $_.gpuTimers -eq 0 -and $_.case -eq $case.id -and $_.variant -eq 'gpu-label' })
    $ratio = if ($null -ne $p['cpu-island0'] -and $null -ne $p['gpu-label0'] -and $p['cpu-island0'] -ne 0) { Format-Num ($p['gpu-label0'] / $p['cpu-island0']) } else { '-' }
    $out.Add("$($case.id): cpu-island=$(Format-Num $p['cpu-island0']) gpu-label(all valid, n=$($gl.Count))=$(Format-Num $p['gpu-label0']) ratio(gpu/cpu)=$ratio")
    $out.Add("  gpu-label island: $(Get-IslandCounts $gl)")

    # island=gpu 표본만으로 gpu 전용 p50과 비율을 쓴다.
    $go = @($gl | Where-Object { $_.end.island -eq 'gpu' })
    $goVals = @(Get-TotalValues $go)
    if ($goVals.Count) {
        $goP50 = (Get-Stat $goVals).p50
        $goRatio = if ($null -ne $p['cpu-island0'] -and $p['cpu-island0'] -ne 0) { Format-Num ($goP50 / $p['cpu-island0']) } else { '-' }
        $out.Add("  gpu-only p50=$(Format-Num $goP50) n=$($goVals.Count) ratio(gpu-only/cpu)=$goRatio")
    } else {
        $out.Add('  gpu-only n=0')
    }

    # 변형별 계측 오버헤드를 쓴다.
    foreach ($vn in 'cpu-island', 'gpu-label') {
        $ov = if ($null -ne $p["${vn}0"] -and $null -ne $p["${vn}1"]) { Format-Num ($p["${vn}1"] - $p["${vn}0"]) } else { '-' }
        $out.Add("  instrumentation overhead ${vn} (g1 p50 - g0 p50): $ov ms")
    }
}

# 변형별 전체 island 분포를 쓴다.
foreach ($vn in 'cpu-island', 'gpu-label') {
    $all = @($recs | Where-Object { $_.valid -and $_.rep -gt 0 -and $_.variant -eq $vn })
    $out.Add("island overall ${vn}: $(Get-IslandCounts $all)")
}
$out.Add('')

# 상세 표: 사례x변형x타이머x단계별 통계를 쓴다.
$out.Add('== detail ==')
$out.Add('case variant gpu_timers stage n mean p50 p95 max')
foreach ($key in ($store.Keys | Sort-Object)) {
    $c, $vn, $g, $stage = $key -split '\|'
    $s = Get-Stat $store[$key].ToArray()
    $out.Add("$c $vn $g $stage $($s.n) $(Format-Num $s.mean) $(Format-Num $s.p50) $(Format-Num $s.p95) $(Format-Num $s.max)")
}
$out.Add('')

# 무효·실패 목록과 표시 목록을 쓴다(워밍업 포함, 파일명과 사유).
$bad = @($recs | Where-Object { -not $_.valid })
$flagged = @($recs | Where-Object { $_.valid -and $_.flags.Count })
$out.Add("== invalid/failure ($($bad.Count)) ==")
foreach ($b in $bad) { $out.Add("$($b.file): $($b.reason)") }
$out.Add('')
$out.Add("== flagged ($($flagged.Count)) ==")
foreach ($f in $flagged) { $out.Add("$($f.file): $($f.flags -join ', ')") }

# 실행별 CSV와 결과 파일을 쓴다. 결과 파일 쓰기가 실패하면 종료 코드 4이다.
$resultPath = Join-Path $OutDir 'CutBenchResult.txt'
try {
    $csv = $recs | ForEach-Object {
        $e = $_.end
        [pscustomobject][ordered]@{ case = $_.case; variant = $_.variant; gpu_timers = $_.gpuTimers; rep = $_.rep; warmup = [int]($_.rep -eq 0)
            valid = [int]$_.valid; reason = $_.reason; exit = $_.run.exit; timeout = [int]$_.run.timeout; others = $_.run.others; wall_s = $_.run.wall; resumed = [int]($_.resumed -eq 1)
            total_ms = $e.total_ms; first_ms = $e.first_ms; frames = $e.frames; island = $e.island; fallback_reason = $e.fallback_reason
            log_flushes = $e.log_flushes; camera_moved = $e.camera_moved; file = $_.file }
    }
    $csv | Export-Csv -LiteralPath (Join-Path $OutDir 'runs.csv') -NoTypeInformation -Encoding UTF8
    [IO.File]::WriteAllText($resultPath, ($out -join "`r`n") + "`r`n", (New-Object Text.UTF8Encoding($true)))
} catch {
    Write-Host "ERROR: cannot write result: $($_.Exception.Message)"
    Write-Host 'exit code 4'
    exit 4
}

# 결과 경로와 종료 코드를 출력한다.
$code = if ($bad.Count) { 1 } else { 0 }
Write-Host "result: $resultPath"
Write-Host "exit code $code"
exit $code

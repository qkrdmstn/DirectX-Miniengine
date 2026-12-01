# 절단 사례 공통 정의: 평면 표, 단위 환산, 사례 표 생성기. Run-CutAnywhere.ps1 등이 dot-source로 읽으며 정의 외 부작용은 없다.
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

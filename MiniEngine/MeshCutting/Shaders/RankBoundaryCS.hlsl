#include "CutCommon.hlsli"

RWByteAddressBuffer LoopSources : register(u6);

cbuffer Pass : register(b1) {
    uint Commit;
};

// 루프마다 대표 선분을 하나 지정해서 루프 ID로 설정 + 각 정점에 기록된 bad를 루프 전체 정점에 전달
// -> 읽기/쓰기 dispatch를 분리한 pointer jumping 알고리즘으로 상태를 전파
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    // 실제 기록된 선분 범위만 처리한다.
    uint i = id.x;
    uint segmentCount = min(Meta.Load(4), MaxSegments);
    if (i >= segmentCount)
        return;
    
    // 같은 루프 안의 두 선분이 서로 교차하면 대표 선분의 bad에 4를 켠다.
    if (Commit == 4)
    {
        // Link가 이미 거절한 대형 경계는 이중 순회하지 않는다.
        if (segmentCount > 4096)
            return;

        // 살아 있는 선분과 같은 leader의 선분만 교차 검사한다.
        if (Ring.Load(i * 128 + 108) == 0)
            return;
        uint leader = Ring.Load(i * 128 + 48);
        float2 a = Point2(i), b = asfloat(Ring.Load2(i * 128 + 32));
        for (uint j = 0; j < segmentCount; j++)
        {
            if (j == i || Ring.Load(j * 128 + 108) == 0 || Ring.Load(j * 128 + 48) != leader)
                continue;
            // 끝점 접촉을 제외하고 같은 leader의 proper 교차만 판정한다.
            float2 c = Point2(j), d = asfloat(Ring.Load2(j * 128 + 32));
            if (any(max(a, b) < min(c, d) - Epsilon) || any(max(c, d) < min(a, b) - Epsilon))
                continue;
            if (min(min(length(a - c), length(a - d)), min(length(b - c), length(b - d))) <= Epsilon)
                continue;
            float x = Cross2(b - a, c - a), y = Cross2(b - a, d - a), z = Cross2(d - c, a - c), w = Cross2(d - c, b - c);
            float eps = Epsilon * max(length(b - a), length(d - c));
            bool proper = ((x > eps && y < -eps) || (x < -eps && y > eps)) && ((z > eps && w < -eps) || (z < -eps && w > eps));
            if (proper)
            {
                uint previous;
                Ring.InterlockedOr(leader * 128 + 52, 4, previous);
                return;
            }
        }
        return;
    }

    // 대표 선분에 모인 교차 비트를 루프의 모든 선분에 전달한다.
    if (Commit == 5)
    {
        if (Ring.Load(i * 128 + 108) == 0)
            return;
        uint leader = Ring.Load(i * 128 + 48);
        // 대표의 bad는 Commit 4에서 확정했으므로 읽기 전용으로 유지한다.
        if (i == leader)
            return;
        Ring.Store(i * 128 + 52, Ring.Load(i * 128 + 52) | (Ring.Load(leader * 128 + 52) & 4));
        return;
    }

    // 귀 클리핑 뒤 완료 비트를 진단 active의 상위 비트에 보존한다.
    if (Commit == 3)
    {
        uint active = LoopSources.Load(i * 32 + 8);
        uint leader = LoopSources.Load(i * 32 + 4);
        uint completed = active != 0 && leader < segmentCount ? Ring.Load(leader * 128 + 84) : 0;
        LoopSources.Store(i * 32 + 8, active | ((completed & 1) << 1));
        return;
    }

    // 귀 클리핑 전에 출처와 경계 형상을 고정한다.
    if (Commit == 2)
    {
        LoopSources.Store3(i * 32 + 4, uint3(Ring.Load(i * 128 + 48),
            Ring.Load(i * 128 + 108), Ring.Load(i * 128 + 52)));
        LoopSources.Store4(i * 32 + 16, Ring.Load4(i * 128 + 24));
        return;
    }

    uint a = i * 128; // 내 선분 슬롯의 시작 주소
    
    // Rings 구조:
    // +48 / +52 / +56 : 대표 / bad / 점프 포인터
    // +96 / +100 / +104 : 대표 / bad / 점프 포인터의 임시 공간
    
    // 대표 선분, bad 값, 다음의 다음 점프 포인터 값을 계산해서 임시 버퍼에 저장
    if (Commit == 0)
    {
        uint j = Ring.Load(a + 56) * 128; // 내 점프 포인터가 가리키는 선분의 슬롯 주소
        Ring.Store(a + 96, min(Ring.Load(a + 48), Ring.Load(j + 48))); // 대표 선분은 루프 내의 선분 번호가 가장 작은 선분
        Ring.Store(a + 100, Ring.Load(a + 52) | Ring.Load(j + 52)); // bad 값을 or 연산으로 전파
        Ring.Store(a + 104, Ring.Load(j + 56)); // 다음의 점프 포인터 값도 계산
    }
    // 임시 버퍼의 값을 실제 칸으로 옮기기
    else
    {
        Ring.Store(a + 48, Ring.Load(a + 96)); // 대표 선분
        Ring.Store(a + 52, Ring.Load(a + 100)); // bad
        Ring.Store(a + 56, Ring.Load(a + 104)); // 점프 포인터
    }
}

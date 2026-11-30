// VS Developer PowerShell, repository root; Release CPU tests, outputs outside repository:
// cl /nologo /utf-8 /std:c++17 /EHsc /O2 /fp:fast /W4 /Fo:$env:TEMP/ /Fe:$env:TEMP/WeldedEdgeTopologyTests.exe
//    MiniEngine/MeshCutting/tests/WeldedEdgeTopologyTests.cpp MiniEngine/Model/WeldedEdgeTopology.cpp
#include "../../Model/WeldedEdgeTopology.h"
#include <algorithm>
#include <cstdio>
#include <limits>
#include <stdexcept>

// Release에서도 검증 실패를 예외로 보고한다.
static void Require(bool condition)
{
    // 실패 시 종료 코드로 전달할 예외를 발생시킨다.
    if (!condition) throw std::runtime_error("weld topology check failed");
}

// seam과 section 경계, 정확한 비트 비교 및 안정된 번호를 검증한다.
static void CheckWelding()
{
    // 중복 정점의 간선만 연결하고 점 하나의 접촉은 연결하지 않는다.
    const std::vector<std::array<float, 3>> positions =
        { {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {-0.0f, 0, 0}, {1, 0, 0}, {0, -1, 0},
          {2, 0, 0}, {2, 1, 0} };
    const auto seam = BuildWeldedEdgeTopology({ positions }, { {0, 1, 2, 4, 3, 5, 0, 6, 7} });
    Require(seam.WeldVerts == 6 && seam.WeldIds[0][0] == seam.WeldIds[0][3]);
    Require(seam.Neighbors[0] == 1 && seam.Neighbors[3] == 0 && seam.BoundaryEdges == 7);
    Require(EnumerateWeldedTriangleNeighbors(seam, 0) == std::vector<uint32_t>{1});
    Require(EnumerateWeldedTriangleNeighbors(seam, 2).empty());

    // 빈 section도 시작 번호를 유지하며 section 사이의 동일 간선을 연결한다.
    const auto sections = BuildWeldedEdgeTopology(
        { {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, {}, {{1, 0, 0}, {0, 0, 0}, {0, -1, 0}} },
        { {0, 1, 2}, {}, {0, 1, 2} });
    Require(sections.SectionFirstTriangle == std::vector<uint32_t>({0, 1, 1, 2}));
    Require(sections.Neighbors[0] == 1 && sections.Neighbors[3] == 0);
    Require(sections.WeldIds[2] == std::vector<uint32_t>({1, 0, 3}));
    const auto repeat = BuildWeldedEdgeTopology({ positions }, { {0, 1, 2, 4, 3, 5, 0, 6, 7} });
    Require(seam.WeldIds == repeat.WeldIds && seam.Neighbors == repeat.Neighbors);
    Require(seam.RetainedBytes >= sizeof(seam) + seam.Neighbors.size() * sizeof(uint32_t));
    Require(seam.PeakBytesEstimate > seam.RetainedBytes);
    Require(seam.PeakBytesEstimate == repeat.PeakBytesEstimate);

    // 간선이 없는 입력에서도 용접 map의 동시 생존 메모리가 보유량에 추가된다.
    const auto verticesOnly = BuildWeldedEdgeTopology({ positions }, { {} });
    Require(verticesOnly.PeakBytesEstimate >= verticesOnly.RetainedBytes +
        verticesOnly.WeldVerts * (sizeof(std::array<uint32_t, 3>) + sizeof(uint32_t) + 3 * sizeof(void*)));

    // 한 비트만 다른 위치는 tolerance 없이 별도 정점으로 남긴다.
    auto near = positions;
    near[4][0] = 1.00000011920928955078125f;
    const auto separate = BuildWeldedEdgeTopology({ near }, { {0, 1, 2, 4, 3, 5} });
    Require(separate.WeldVerts == 7 && EnumerateWeldedTriangleNeighbors(separate, 0).empty());
}

// 비다양체 전체 순회와 퇴화·비유한 입력의 제외를 검증한다.
static void CheckExceptions()
{
    // 하나의 간선을 공유하는 세 삼각형에서 모두 나머지 두 incident로 이동한다.
    const std::vector<std::array<float, 3>> positions =
        { {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1} };
    const auto nonManifold = BuildWeldedEdgeTopology({ positions }, { {0, 1, 2, 1, 0, 3, 0, 1, 4} });
    Require(nonManifold.NonManifoldEdges == 1 && nonManifold.BoundaryEdges == 6);
    Require(nonManifold.Exceptions.size() == 1 && nonManifold.ExceptionSlots.size() == 3);
    Require(nonManifold.Exceptions[0].WeldIds == std::array<uint32_t, 2>{0, 1});
    Require(nonManifold.Exceptions[0].Triangles == std::vector<uint32_t>({0, 1, 2}));
    for (uint32_t t = 0; t < 3; ++t)
    {
        Require(nonManifold.Neighbors[t * 3] == WeldedEdgeTopology::NonManifold);
        std::vector<uint32_t> expected;
        for (uint32_t n = 0; n < 3; ++n) if (n != t) expected.push_back(n);
        Require(EnumerateWeldedTriangleNeighbors(nonManifold, t) == expected);
    }

    // 같은 정점의 간선은 제외하고 반복된 비영 간선으로 자기 이웃을 만들지 않는다.
    const auto degenerate = BuildWeldedEdgeTopology({ positions }, { {0, 0, 1, 2, 2, 3} });
    Require(degenerate.DegenerateEdges == 2 && degenerate.BoundaryEdges == 2);
    Require(EnumerateWeldedTriangleNeighbors(degenerate, 0).empty());

    // 비유한 정점 개수는 64비트로 세고 해당 정점을 쓰는 삼각형은 연결에서 제외한다.
    static_assert(sizeof(decltype(WeldedEdgeTopology::NonFiniteVertices)) >= 8, "64-bit non-finite count");
    auto invalid = positions;
    invalid[0][0] = std::numeric_limits<float>::infinity();
    invalid[1][0] = std::numeric_limits<float>::quiet_NaN();
    const auto rejected = BuildWeldedEdgeTopology({ invalid }, { {0, 1, 2} });
    Require(rejected.NonFiniteVertices == 2 && rejected.WeldVerts == 3 && rejected.BoundaryEdges == 0);
    Require(EnumerateWeldedTriangleNeighbors(rejected, 0).empty());

    // 빈 입력과 잘못된 section·인덱스 목록도 명시된 계약대로 처리한다.
    Require(BuildWeldedEdgeTopology({}, {}).SectionFirstTriangle == std::vector<uint32_t>{0});
    uint32_t failures = 0;
    try { BuildWeldedEdgeTopology({ positions }, {}); }
    catch (const std::invalid_argument&) { ++failures; }
    try { BuildWeldedEdgeTopology({ positions }, { {0, 1} }); }
    catch (const std::invalid_argument&) { ++failures; }
    try { BuildWeldedEdgeTopology({ positions }, { {0, 1, 99} }); }
    catch (const std::out_of_range&) { ++failures; }
    try { EnumerateWeldedTriangleNeighbors(nonManifold, 3); }
    catch (const std::out_of_range&) { ++failures; }
    Require(failures == 4);
}

// 동일·역순 삼각형과 반복 용접 간선의 중복 없는 incident 및 이웃 열거를 검증한다.
static void CheckRepeatedTriangles()
{
    // 세 간선을 모두 공유해도 다른 삼각형은 방향과 무관하게 한 번만 열거한다.
    const std::vector<std::array<float, 3>> positions =
        { {0, 0, 0}, {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, -1, 0} };
    for (const auto& duplicate : { std::vector<uint32_t>{0, 2, 3, 0, 2, 3},
                                  std::vector<uint32_t>{0, 2, 3, 3, 2, 0} })
    {
        const auto topology = BuildWeldedEdgeTopology({ positions }, { duplicate });
        Require(topology.NonManifoldEdges == 0 && topology.BoundaryEdges == 0);
        Require(topology.Exceptions.empty() && topology.ExceptionSlots.empty());
        Require(EnumerateWeldedTriangleNeighbors(topology, 0) == std::vector<uint32_t>{1});
        Require(EnumerateWeldedTriangleNeighbors(topology, 1) == std::vector<uint32_t>{0});
    }

    // 서로 다른 인덱스가 A로 용접되는 삼각형의 AB·BA 슬롯은 하나의 incident다.
    const auto repeated = BuildWeldedEdgeTopology({ positions }, { {0, 1, 2, 2, 0, 3} });
    Require(repeated.WeldIds[0][0] == repeated.WeldIds[0][1]);
    Require(repeated.DegenerateEdges == 1 && repeated.BoundaryEdges == 2);
    Require(repeated.NonManifoldEdges == 0 && repeated.Exceptions.empty() && repeated.ExceptionSlots.empty());
    Require(repeated.Neighbors[0] == WeldedEdgeTopology::Boundary);
    Require(repeated.Neighbors[1] == 1 && repeated.Neighbors[2] == 1 && repeated.Neighbors[3] == 0);
    Require(EnumerateWeldedTriangleNeighbors(repeated, 0) == std::vector<uint32_t>{1});
    Require(EnumerateWeldedTriangleNeighbors(repeated, 1) == std::vector<uint32_t>{0});

    // 세 번째 삼각형을 더하면 반복 슬롯 모두 같은 예외를 찾아 나머지 incident를 열거한다.
    const auto third = BuildWeldedEdgeTopology({ positions }, { {0, 1, 2, 2, 0, 3, 0, 2, 4} });
    Require(third.DegenerateEdges == 1 && third.BoundaryEdges == 4 && third.NonManifoldEdges == 1);
    Require(third.Exceptions.size() == 1);
    Require(third.Exceptions[0].WeldIds == std::array<uint32_t, 2>{0, 1});
    Require(third.Exceptions[0].Triangles == std::vector<uint32_t>({0, 1, 2}));
    Require(third.ExceptionSlots == std::vector<std::array<uint32_t, 2>>({{1, 0}, {2, 0}, {3, 0}, {6, 0}}));
    for (uint32_t slot : {1u, 2u, 3u, 6u})
        Require(third.Neighbors[slot] == WeldedEdgeTopology::NonManifold);
    for (uint32_t t = 0; t < 3; ++t)
    {
        std::vector<uint32_t> expected;
        for (uint32_t n = 0; n < 3; ++n) if (n != t) expected.push_back(n);
        Require(EnumerateWeldedTriangleNeighbors(third, t) == expected);
    }
}

// 여러 비다양체 간선의 슬롯 정렬 후 조회와 재빌드 시 예외 순서의 결정성을 검증한다.
static void CheckExceptionOrdering()
{
    // 중앙 삼각형의 세 간선에 각각 두 삼각형을 붙여 간선 순서와 슬롯 순서를 다르게 만든다.
    const std::vector<std::array<float, 3>> positions =
        { {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 2},
          {0, 0, 3}, {0, 0, 4}, {0, 0, 5}, {0, 0, 6} };
    const std::vector<uint32_t> indices = {0, 1, 2, 0, 1, 3, 1, 0, 4,
        1, 2, 5, 2, 1, 6, 2, 0, 7, 0, 2, 8};
    const auto topology = BuildWeldedEdgeTopology({ positions }, { indices });
    Require(topology.NonManifoldEdges == 3 && topology.BoundaryEdges == 12);
    Require(topology.Exceptions.size() == 3);
    const std::vector<std::array<uint32_t, 2>> keys = {{0, 1}, {0, 2}, {1, 2}};
    const std::vector<std::vector<uint32_t>> incidents = {{0, 1, 2}, {0, 5, 6}, {0, 3, 4}};
    for (size_t e = 0; e < keys.size(); ++e)
    {
        Require(topology.Exceptions[e].WeldIds == keys[e]);
        Require(topology.Exceptions[e].Triangles == incidents[e]);
    }

    // 정렬된 슬롯 표가 원래 예외 번호를 유지하며 각 슬롯의 실제 간선을 가리킨다.
    Require(topology.ExceptionSlots == std::vector<std::array<uint32_t, 2>>(
        {{0, 0}, {1, 2}, {2, 1}, {3, 0}, {6, 0}, {9, 2}, {12, 2}, {15, 1}, {18, 1}}));
    for (const auto& entry : topology.ExceptionSlots)
    {
        Require(topology.Neighbors[entry[0]] == WeldedEdgeTopology::NonManifold);
        const size_t first = (entry[0] / 3) * 3, edge = entry[0] % 3;
        std::array<uint32_t, 2> key = {topology.WeldIds[0][indices[first + edge]],
            topology.WeldIds[0][indices[first + (edge + 1) % 3]]};
        std::sort(key.begin(), key.end());
        Require(topology.Exceptions[entry[1]].WeldIds == key);
    }
    Require(EnumerateWeldedTriangleNeighbors(topology, 0) == std::vector<uint32_t>({1, 2, 3, 4, 5, 6}));
    for (uint32_t t = 1; t < 7; ++t)
        Require(EnumerateWeldedTriangleNeighbors(topology, t) == std::vector<uint32_t>({0, t % 2 ? t + 1 : t - 1}));

    // 같은 입력을 재빌드하면 예외 키·incident·정렬 슬롯과 이웃 표가 모두 같은 순서를 유지한다.
    const auto rebuilt = BuildWeldedEdgeTopology({ positions }, { indices });
    Require(topology.Exceptions.size() == rebuilt.Exceptions.size());
    for (size_t e = 0; e < topology.Exceptions.size(); ++e)
    {
        Require(topology.Exceptions[e].WeldIds == rebuilt.Exceptions[e].WeldIds);
        Require(topology.Exceptions[e].Triangles == rebuilt.Exceptions[e].Triangles);
    }
    Require(topology.ExceptionSlots == rebuilt.ExceptionSlots && topology.Neighbors == rebuilt.Neighbors);
    Require(topology.PeakBytesEstimate > topology.RetainedBytes &&
        topology.PeakBytesEstimate == rebuilt.PeakBytesEstimate);
}

// 모든 검증 결과를 프로세스 종료 코드로 반환한다.
int main()
{
    // 정상 경로와 예외 간선을 검증하고 실패 원인을 출력한다.
    try
    {
        CheckWelding();
        CheckExceptions();
        CheckRepeatedTriangles();
        CheckExceptionOrdering();
    }
    catch (const std::exception& error)
    {
        // 검사 실패 원인을 출력하고 실패 종료 코드를 돌려준다.
        std::printf("FAIL: %s\n", error.what());
        return 1;
    }

    // 모든 검증이 성공했음을 출력하고 정상 종료 코드를 반환한다.
    std::puts("WeldedEdgeTopologyTests PASS");
    return 0;
}

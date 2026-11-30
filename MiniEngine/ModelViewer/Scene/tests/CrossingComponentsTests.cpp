// Developer Command Prompt, repository root (all outputs outside the repository):
// mkdir %TEMP%\CA3a2
// cl /nologo /EHsc /std:c++14 /utf-8 /W4 /Od /Zi /Fd:%TEMP%\CA3a2\debug.pdb /Fo:%TEMP%\CA3a2\ /Fe:%TEMP%\CA3a2\CrossingComponentsTests.exe MiniEngine\ModelViewer\Scene\tests\CrossingComponentsTests.cpp MiniEngine\ModelViewer\Scene\CrossingComponents.cpp MiniEngine\Model\WeldedEdgeTopology.cpp
// %TEMP%\CA3a2\CrossingComponentsTests.exe
#include "../CrossingComponents.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace CrossingComponents;
static int Checks = 0;

// 실패한 검사 이름을 출력하고 검증을 중단한다.
static void Check(bool condition, const char* message)
{
    // 성공한 검사 수도 최종 출력에 포함한다.
    ++Checks;
    if (!condition)
    {
        std::printf("FAIL: %s\n", message);
        std::exit(1);
    }
}

// 모든 부호 조합과 epsilon 및 면적 경계를 확인한다.
static void TestClassification()
{
    // 세 자리 삼진 조합을 전부 순회하여 꼭짓점 순서도 검사한다.
    for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b)
            for (int c = -1; c <= 1; ++c)
            {
                const int positive = (a > 0) + (b > 0) + (c > 0);
                const int negative = (a < 0) + (b < 0) + (c < 0);
                const int zero = (a == 0) + (b == 0) + (c == 0);
                const auto expected = positive && negative ? TriangleClass::StrictSplit : zero == 3 ? TriangleClass::Coplanar :
                    zero == 2 ? (positive ? TriangleClass::OnPlanePositive : TriangleClass::OnPlaneNegative) :
                    zero == 1 ? TriangleClass::VertexTouch : TriangleClass::OneSide;
                Check(ClassifyCrossingTriangle(float(a), float(b), float(c)) == expected, "all 27 sign categories");
                Check(IsCrossing(expected) == (positive && negative || zero == 2), "crossing category");
            }

    // 경계 바로 안팎의 float 값과 퇴화 우선순위를 확인한다.
    const float eps = 1e-5f, outside = std::nextafter(eps, 1.0f);
    Check(ClassifyCrossingTriangle(-eps, eps, 1) == TriangleClass::OnPlanePositive, "epsilon inclusive");
    Check(ClassifyCrossingTriangle(-outside, outside, 0) == TriangleClass::StrictSplit, "epsilon outside");
    Check(ClassifyCrossingTriangle(-std::nextafter(eps, 0.0f), eps, -1) == TriangleClass::OnPlaneNegative, "epsilon inside");
    Check(ClassifyCrossingTriangle(-1, 1, 0, 1e-24f) == TriangleClass::Degenerate, "area boundary");
    Check(ClassifyCrossingTriangle(-1, 1, 0, std::nextafter(1e-24f, 1.0f)) == TriangleClass::StrictSplit, "area above boundary");
    Check(ClassifyCrossingTriangle(0, 0, 0, 0) == TriangleClass::Degenerate, "degenerate before coplanar");
}

// 선분 방향과 공유 변 산술 순서 및 kind 소유권을 확인한다.
static void TestSegments()
{
    // 삼각형 순회에서 양수 영역으로 들어가고 나오는 방향을 검사한다.
    const std::array<Position, 3> p = { Position{ -2, 0, 0 }, Position{ 2, 0, 0 }, Position{ 0, 0, 2 } };
    auto segment = BuildCrossingSegment(p, { -2, 2, 0 });
    Check(segment.Class == TriangleClass::StrictSplit, "vertex split class");
    Check(segment.Enter == Position{ 0, 0, 0 } && segment.Exit == p[2], "enter exit direction");
    segment = BuildCrossingSegment(p, { 0, 0, 2 });
    Check(segment.Class == TriangleClass::OnPlanePositive && segment.Enter == p[1] && segment.Exit == p[0], "kind 2 edge direction");
    segment = BuildCrossingSegment(p, { 0, 0, -2 });
    Check(segment.Class == TriangleClass::OnPlaneNegative && segment.Enter == p[1] && segment.Exit == p[0], "kind 4 edge direction");
    Check(BuildCrossingSegment({ p[0], p[0], p[1] }, { -1, 1, 1 }).Class == TriangleClass::Degenerate, "geometric degeneracy");

    // 역방향 공유 변과 X 또는 XY가 같은 변도 같은 위치를 산출해야 한다.
    for (int axis = 0; axis < 3; ++axis)
    {
        Position a = { 0, 0, 0 }, b = { 0, 0, 0 }, c = { 3, 4, 5 };
        a[axis] = 7.13f;
        b[axis] = -2.71f;
        const auto forward = BuildCrossingSegment({ a, b, c }, { -0.37f, 0.91f, -1 });
        const auto reverse = BuildCrossingSegment({ b, a, c }, { 0.91f, -0.37f, -1 });
        const float t = 0.91f / (0.91f + 0.37f);
        Position expected;
        for (size_t k = 0; k < 3; ++k) expected[k] = b[k] + (a[k] - b[k]) * t;
        Check(forward.Enter == reverse.Exit && forward.Enter == expected, "lexicographic intersection order");
    }

    // Resolve는 양쪽 하나씩인 경우의 kind 2만 남긴다.
    Check(IsBoundaryOwner(TriangleClass::StrictSplit, 0, 0), "strict owner");
    Check(IsBoundaryOwner(TriangleClass::OnPlanePositive, 1, 1), "kind 2 owner");
    Check(!IsBoundaryOwner(TriangleClass::OnPlaneNegative, 1, 1), "kind 4 not owner");
    Check(!IsBoundaryOwner(TriangleClass::OnPlanePositive, 1, 0), "unpaired edge");
    Check(!IsBoundaryOwner(TriangleClass::OnPlanePositive, 2, 1), "duplicate positive edge");
    Check(!IsBoundaryOwner(TriangleClass::OnPlanePositive, 1, 2), "duplicate negative edge");
}

// 사각형 통과와 끝점 포함 진단의 차이를 확인한다.
static void TestRectangle()
{
    // 두 끝점이 밖에 있어도 구간이 사각형을 통과하면 겹친다.
    Check(SegmentOverlapsRect({ -2, 0 }, { 2, 0 }, 1, 1, 0), "outside pass through");
    Check(!BothEndpointsInsideRect({ -2, 0 }, { 2, 0 }, 1, 1, 0), "outside endpoints diagnostic");
    Check(SegmentOverlapsRect({ -2, 2 }, { 2, -2 }, 1, 1, 0), "diagonal pass through");
    Check(!SegmentOverlapsRect({ -2, 2 }, { 2, 2 }, 1, 1, 0), "parallel outside");
    Check(SegmentOverlapsRect({ -2, 0 }, { 0, 2 }, 1, 1, 0), "corner closed contact");
    Check(BothEndpointsInsideRect({ -1, -1 }, { 1, 1 }, 1, 1, 0), "closed endpoints");
    Check(SegmentOverlapsRect({ 1.25f, -2 }, { 1.25f, 2 }, 1, 1, 0.25f), "expanded boundary");
    Check(!SegmentOverlapsRect({ 1.25f, -2 }, { 1.25f, 2 }, 1, 1, 0.24f), "outside expansion");
    Check(SegmentOverlapsRect({ 0, 0 }, { 0, 0 }, 0, 0, 0), "zero size point");
    Check(!SegmentOverlapsRect({ std::numeric_limits<float>::quiet_NaN(), 0 }, { 0, 0 }, 1, 1, 0), "nonfinite rect input");
}

// 모든 influence와 모든 꼭짓점의 OR 및 state 비트를 확인한다.
static void TestWeights()
{
    // 선택 influence 위치를 네 슬롯 모두로 이동한다.
    const std::vector<std::array<uint32_t, 3>> triangles = { { 0, 1, 2 }, { 0, 1, 2 }, { 0, 1, 2 }, { 0, 1, 2 } };
    for (size_t vertex = 0; vertex < 3; ++vertex)
        for (size_t influence = 0; influence < 4; ++influence)
        {
            std::vector<SkinVertex> vertices(3);
            vertices[vertex].Joints[influence] = 1;
            vertices[vertex].Weights[influence] = 0.001f;
            Check(BuildWeightSelectedTriangles(vertices, triangles, 2, { 0, 9 }, { 0, 0x80000000u, 0x80000001u, 7 }) ==
                std::vector<uint8_t>({ 1, 0, 0, 1 }), "weight OR and removed mask");
            Check(BuildWeightSelectedTriangles(vertices, triangles, 1, { 0, 9 })[0] == 0, "invalid palette index");
            Check(BuildWeightSelectedTriangles(vertices, triangles, 2, { 0 })[0] == 0, "short mask");
            vertices[vertex].Weights[influence] = 0;
            Check(BuildWeightSelectedTriangles(vertices, triangles, 2, { 0, 9 })[0] == 0, "zero weight");
            vertices[vertex].Weights[influence] = -1;
            Check(BuildWeightSelectedTriangles(vertices, triangles, 2, { 0, 9 })[0] == 0, "negative weight");
        }

    // 잘못된 인덱스와 누락 state는 안전하게 제외한다.
    Check(BuildWeightSelectedTriangles({}, { { 0, 1, 2 } }, 2, { 1, 1 })[0] == 0, "invalid vertex indices");
    Check(BuildWeightSelectedTriangles(std::vector<SkinVertex>(3), triangles, 2, { 1, 1 }, { 0 })[1] == 0, "short state");
}

// 실제 용접 builder로 seam과 비다양체 성분 및 선택 조건을 확인한다.
static void TestComponents()
{
    // 첫 세 삼각형은 section 간 같은 변을 공유하고 마지막 것은 꼭짓점만 공유한다.
    const std::vector<std::vector<Position>> positions = {
        { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 } },
        { { 1, 0, 0 }, { 0, 0, 0 }, { 1, -1, 0 } },
        { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 0, 1 } },
        { { 0, 1, 0 }, { 2, 2, 0 }, { 3, 2, 0 } } };
    const std::vector<std::vector<uint32_t>> indices(4, { 0, 1, 2 });
    const auto topology = BuildWeldedEdgeTopology(positions, indices);
    Check(topology.NonManifoldEdges != 0, "actual nonmanifold topology");
    std::vector<TriangleInput> input(4);
    for (auto& tri : input) tri.Class = TriangleClass::StrictSplit;
    input[0].InRect = true;
    input[1].WeightSelected = true;
    auto components = BuildCrossingComponents(topology, input);
    Check(components.size() == 2, "vertex-only contact disconnected");
    Check(components[0].Triangles == std::vector<uint32_t>({ 0, 1, 2 }), "seam sections and nonmanifold BFS order");
    Check(components[0].TriangleCount == 3 && components[0].AddTris == 2, "component AddTris");
    Check(components[0].AnyInRect && components[0].AnyWeightOverlap && components[0].Selected, "selection a and b");
    Check(!components[1].Selected && components[1].AddTris == 1, "unselected component");

    // 두 선택 조건은 각각 독립적으로 성분 전체를 선택한다.
    input[1].WeightSelected = false;
    components = BuildCrossingComponents(topology, input);
    Check(components[0].Selected && !components[0].AnyWeightOverlap && components[0].AddTris == 3, "selection a only");
    input[0].InRect = false;
    input[2].WeightSelected = true;
    components = BuildCrossingComponents(topology, input);
    Check(components[0].Selected && !components[0].AnyInRect && components[0].AnyWeightOverlap, "selection b only");

    // 제거와 사용 불가는 성분의 방문 및 집계 대상에서 빠진다.
    input[1].State = 0x80000007u;
    input[2].Available = false;
    components = BuildCrossingComponents(topology, input);
    Check(components[0].Triangles == std::vector<uint32_t>({ 0 }) && components[0].AddTris == 1, "removed unavailable excluded");
    input[0].Class = TriangleClass::VertexTouch;
    Check(BuildCrossingComponents(topology, input).size() == 1, "isolated touch excluded");
    input[0].Class = TriangleClass::Coplanar;
    Check(BuildCrossingComponents(topology, input).size() == 1, "coplanar excluded");
    input[0].Class = TriangleClass::Degenerate;
    Check(BuildCrossingComponents(topology, input).size() == 1, "degenerate excluded");

    // 일반 이웃 경로에서도 사용 불가인 중간 삼각형은 연결을 전달하지 않는다.
    const auto manifold = BuildWeldedEdgeTopology({ positions[0], positions[1] }, { indices[0], indices[1] });
    input.assign(2, TriangleInput{});
    input[0].Class = TriangleClass::OnPlanePositive;
    input[1].Class = TriangleClass::OnPlaneNegative;
    components = BuildCrossingComponents(manifold, input);
    Check(components.size() == 1 && components[0].TriangleCount == 2, "kind 2 and 4 component candidates");
    input[1].Available = false;
    Check(BuildCrossingComponents(manifold, input)[0].TriangleCount == 1, "manifold unavailable");
    input.resize(1);
    Check(BuildCrossingComponents(manifold, input)[0].TriangleCount == 1, "missing input unavailable");
    Check(BuildCrossingComponents({}, {}).empty(), "empty topology");
}

// 임계 길이 양옆과 GPU 출력 여부에 독립적인 성분 선택을 검증한다.
static void TestEmission()
{
    // 인접 float 길이의 kind 1, 2, 4를 모두 기하 교차로 유지한다.
    const float eps = 1e-5f;
    for (float length : { std::nextafter(eps, 0.0f), eps, std::nextafter(eps, 1.0f) })
        for (int kind : { 1, 2, 4 })
        {
            const std::array<Position, 3> p = { Position{ 0, 0, 0 }, Position{ length, 0, 0 }, Position{ 0, 1, 0 } };
            const std::array<float, 3> d = kind == 1 ? std::array<float, 3>{ 0, 0.5f, -0.5f } :
                std::array<float, 3>{ 0, 0, kind == 2 ? 1.0f : -1.0f };
            auto geometry = p;
            if (kind == 1)
            {
                geometry[1] = Position{ 0, 1, 0 };
                geometry[2] = Position{ length * 2, -1, 0 };
            }
            const auto segment = BuildCrossingSegment(geometry, d);
            Check(IsCrossing(segment.Class), "short segment remains crossing");
            Check(segment.GpuEmitted == (length > eps), "projected length threshold");
            Check(SegmentOverlapsRect({ segment.Enter[0], segment.Enter[2] },
                { segment.Exit[0], segment.Exit[2] }, 1, 1, 0), "geometric short segment overlaps rect");
            WeldedEdgeTopology topology;
            topology.Neighbors.assign(3, WeldedEdgeTopology::Boundary);
            TriangleInput input;
            input.Class = segment.Class;
            input.GpuEmitted = segment.GpuEmitted;
            input.InRect = true;
            const auto components = BuildCrossingComponents(topology, { input });
            Check(components.size() == 1 && components[0].AnyInRect && components[0].Selected &&
                components[0].EmittedSegments == uint32_t(segment.GpuEmitted), "short component selection and diagnostics");
        }

    // 출력 생략된 중간 삼각형도 양끝 삼각형을 하나의 성분으로 연결한다.
    WeldedEdgeTopology chain;
    chain.Neighbors = { 1, WeldedEdgeTopology::Boundary, WeldedEdgeTopology::Boundary,
        0, 2, WeldedEdgeTopology::Boundary, 1, WeldedEdgeTopology::Boundary, WeldedEdgeTopology::Boundary };
    std::vector<TriangleInput> input(3);
    for (auto& tri : input) tri.Class = TriangleClass::StrictSplit;
    input[0].GpuEmitted = true;
    input[2].GpuEmitted = true;
    input[1].InRect = true;
    const auto connected = BuildCrossingComponents(chain, input);
    Check(connected.size() == 1 && connected[0].TriangleCount == 3 && connected[0].EmittedSegments == 2 &&
        connected[0].AnyInRect && connected[0].Selected, "nonemitted bridge retains BFS and rectangle selection");

    // 투영은 지정된 동차 좌표축과 이동항을 사용한다.
    const std::array<Position, 3> p = { Position{ 0, 0, 0 }, Position{ 0, 2, 0 }, Position{ 1, 0, 0 } };
    Check(!BuildCrossingSegment(p, { 0, 0, 1 }).GpuEmitted, "XZ projection discards Y length");
    Check(BuildCrossingSegment(p, { 0, 0, 1 }, { 0, 1, 0, 3 }, { 1, 0, 0, 4 }).GpuEmitted,
        "custom projection axes");
    Check(!BuildCrossingSegment(p, { 0, 0, 1 }, { 0, 1, 0, 1e10f }, { 1, 0, 0, 0 }).GpuEmitted,
        "project endpoints before subtracting");

    // 출력되지 않은 중복과 반대쪽 후보는 Resolve 개수에 넣지 않는다.
    auto positive = BuildCrossingSegment(p, { 0, 0, 1 }, { 0, 1, 0, 0 }, { 1, 0, 0, 0 });
    auto negative = positive;
    negative.Class = TriangleClass::OnPlaneNegative;
    auto skipped = positive;
    skipped.GpuEmitted = false;
    Check(IsBoundaryOwner(positive, { positive, negative, skipped }), "nonemitted duplicate ignored");
    Check(!IsBoundaryOwner(skipped, { positive, negative }), "nonemitted segment cannot own");
    negative.GpuEmitted = false;
    Check(!IsBoundaryOwner(positive, { positive, negative }), "nonemitted opposite excluded");
}

// 비유한 거리와 위치 및 면적을 Invalid로 거절하고 BFS에서 집계한다.
static void TestInvalid()
{
    // 모든 거리와 위치 슬롯에 NaN과 양음 무한대를 넣어 분류 우선순위를 확인한다.
    const std::array<Position, 3> p = { Position{ 0, 0, 0 }, Position{ 1, 0, 0 }, Position{ 0, 0, 1 } };
    for (float value : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity() })
    {
        for (size_t i = 0; i < 3; ++i)
        {
            std::array<float, 3> d = { -1, 1, 0 };
            d[i] = value;
            Check(ClassifyCrossingTriangle(d[0], d[1], d[2], 0) == TriangleClass::Invalid, "invalid distance before degeneracy");
            const auto segment = BuildCrossingSegment(p, d);
            Check(segment.Class == TriangleClass::Invalid && !segment.GpuEmitted, "invalid segment distance");
            for (size_t k = 0; k < 3; ++k)
            {
                auto positions = p;
                positions[i][k] = value;
                const auto invalid = BuildCrossingSegment(positions, { -1, 1, 0 });
                Check(invalid.Class == TriangleClass::Invalid && !invalid.GpuEmitted, "invalid position");
            }
        }
        Check(ClassifyCrossingTriangle(-1, 1, 0, value) == TriangleClass::Invalid, "invalid area");
    }

    // 유한 위치에서도 면적 계산이 넘치면 Invalid로 처리한다.
    auto huge = p;
    huge[1][0] = std::numeric_limits<float>::max();
    Check(BuildCrossingSegment(huge, { -1, 1, 0 }).Class == TriangleClass::Invalid, "area overflow");
    Check(!IsCrossing(TriangleClass::Invalid), "invalid not crossing");
    WeldedEdgeTopology topology;
    topology.Neighbors = { 1, WeldedEdgeTopology::Boundary, WeldedEdgeTopology::Boundary,
        0, 2, WeldedEdgeTopology::Boundary, 1, WeldedEdgeTopology::Boundary, WeldedEdgeTopology::Boundary };
    std::vector<TriangleInput> input(3);
    input[0].Class = TriangleClass::StrictSplit;
    input[1].Class = TriangleClass::Invalid;
    input[2].Class = TriangleClass::StrictSplit;
    uint32_t invalidCount = 99;
    const auto components = BuildCrossingComponents(topology, input, &invalidCount);
    Check(components.size() == 2 && components[0].TriangleCount == 1 && components[1].TriangleCount == 1 &&
        invalidCount == 1, "invalid breaks BFS and counts once");
    Check(BuildCrossingComponents({}, {}, &invalidCount).empty() && invalidCount == 0, "empty invalid count reset");
}
// 엔진 없이 기존 검사와 출력 임계값 및 비유한 입력 회귀 검사를 실행한다.
int main()
{
    // 종류별 검사를 실행하고 재현 가능한 요약을 출력한다.
    TestEmission();
    TestInvalid();
    TestClassification();
    TestSegments();
    TestRectangle();
    TestWeights();
    TestComponents();
    std::printf("CrossingComponentsTests: %d checks PASS\n", Checks);
    return 0;
}

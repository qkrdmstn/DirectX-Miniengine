// Developer Command Prompt, repository root; mkdir %TEMP%\CA4bCPU
// cl /nologo /EHsc /std:c++14 /utf-8 /W4 /O2 /Fo:%TEMP%\CA4bCPU\ /Fe:%TEMP%\CA4bCPU\AnchorClassifyTests.exe MiniEngine\ModelViewer\Scene\tests\AnchorClassifyTests.cpp MiniEngine\ModelViewer\Scene\AnchorClassify.cpp
#include "../AnchorClassify.h"
#include <cstdio>
#include <stdexcept>

// 실패를 종료 코드로 전달하며 Release에서도 검사를 유지한다.
static void Check(bool value)
{
    // assert 대신 항상 실행되는 조건 검사를 쓴다.
    static unsigned check = 0;
    ++check;
    if (!value)
    {
        std::printf("failed check %u\n", check);
        throw std::runtime_error("AnchorClassify test failed");
    }
}

// 삼각형별 (지배 joint, 성분)과 cap loop를 지정해 그래프와 캐시를 만든다.
struct Scene
{
    AnchorClassify::Cache Cache;
    std::vector<PostCutGraph::Triangle> Triangles;
    PostCutGraph::Result Graph;
    AnchorClassify::LoopEdges Loops;

    // 원본 삼각형 하나를 더하며 comp가 UINT32_MAX면 제거된 노드이다.
    void Add(uint32_t joint, uint32_t comp)
    {
        // 지배 joint와 면적, 위상 노드의 성분을 같은 순서로 더한다.
        Cache.Joint.push_back(joint);
        Cache.Area.push_back(1.0f);
        Triangles.emplace_back();
        Graph.Comp.push_back(comp);
    }

    // 성분 크기를 노드 수에서 채운다.
    void Finish(uint32_t comps)
    {
        // 제거되지 않은 노드를 성분별로 센다.
        Graph.CompSize.assign(comps, 0);
        for (uint32_t c : Graph.Comp)
            if (c != UINT32_MAX)
                ++Graph.CompSize[c];
    }

    // 중심 (x, y), 반지름 r인 정사각형 loop를 leader 번호로 더하고 양쪽 side 성분을 기록한다.
    void AddLoop(uint32_t leader, float x, float y, float r, uint32_t side0, uint32_t side1)
    {
        // 정사각형 경계를 계산하고 loop 양쪽의 성분을 연결한다.
        const float x0 = x - r;
        const float x1 = x + r;
        const float y0 = y - r;
        const float y1 = y + r;
        Loops[leader] = { { x0, y0, x1, y0 }, { x1, y0, x1, y1 }, { x1, y1, x0, y1 }, { x0, y1, x0, y0 } };
        Graph.LoopComp[leader] = { side0, side1 };
    }
};

// P 하나의 절단 정보를 만든다.
static AnchorClassify::Cut MakeCut(uint32_t parent, uint32_t child, float x, float y, uint32_t childSide)
{
    // 유효한 교점과 자식 반평면을 갖는 후보를 채운다.
    AnchorClassify::Cut cut;
    cut.Parent = parent;
    cut.Child = child;
    cut.Valid = true;
    cut.Point[0] = x;
    cut.Point[1] = y;
    cut.ChildSide = childSide;
    return cut;
}

// 한 후보 집합을 분류한다.
static AnchorClassify::Result Run(const Scene& s, const std::vector<uint32_t>& parents,
    const std::vector<AnchorClassify::Cut>& cuts)
{
    // 테스트 장면의 캐시와 그래프를 동일한 분류 진입점으로 전달한다.
    return AnchorClassify::Classify(s.Cache, parents, s.Triangles, s.Graph, cuts, s.Loops);
}

// 단일 분리 절단과 패치 노드 역참조, root 성분이 둘인 경우를 검사한다.
static void CheckSingle()
{
    // 루트와 자식 한 쌍을 분리하고 자식 쪽 side 번호에 따라 B 성분이 달라진다.
    const std::vector<uint32_t> parents = { UINT32_MAX, 0 };
    Scene s;
    s.Add(0, 0);
    s.Add(0, 0);
    s.Add(1, 1);
    s.Add(1, UINT32_MAX);
    s.Triangles[3].Patch = 0;
    s.Graph.Comp.push_back(1);
    s.Graph.Comp.push_back(1);
    s.Finish(2);
    s.AddLoop(10, 0, 0, 1, 0, 1);
    auto r = Run(s, parents, { MakeCut(0, 1, 0, 0, 1) });
    Check(r.A == 0 && r.B.size() == 1 && r.B[0] == std::make_pair(0u, 1u));
    Check(r.Independent.empty() && r.NotSeparated.empty() && r.LegacyExcluded.empty());
    Check(r.Enclosed.size() == 1 && r.Enclosed[0][1] == 1 && r.Enclosed[0][2] == 1);
    Check(r.RootFallback == UINT32_MAX && r.LegacyB.size() == 1);

    // 자식 side가 0이면 같은 loop에서 반대 성분이 자식 쪽이므로 A와 같아 분리되지 않는다.
    r = Run(s, parents, { MakeCut(0, 1, 0, 0, 0) });
    Check(r.B.empty() && r.NotSeparated.size() == 1);

    // 원인 수집은 root 성분과 loop 양쪽을 보존하며 기존 분류 및 로그 필드를 바꾸지 않는다.
    const auto explained = AnchorClassify::Classify(s.Cache, parents, s.Triangles, s.Graph,
        { MakeCut(0, 1, 0, 0, 0) }, s.Loops, true);
    Check(r.RootAnchorComps.empty() && r.EnclosingLoops.empty());
    Check(explained.RootAnchorComps == std::vector<uint32_t>{ 0 });
    Check(explained.EnclosingLoops.size() == 1);
    Check((explained.EnclosingLoops[0] == std::array<uint32_t, 4>{ 0, 10, 0, 1 }));
    Check(AnchorClassify::Format(explained) == AnchorClassify::Format(r));

    // 루트 anchor가 두 성분이면 면적이 큰 쪽이 A이고 작은 쪽은 독립이다.
    Scene split;
    split.Add(0, 0);
    split.Add(0, 0);
    split.Add(0, 2);
    split.Add(1, 1);
    split.Finish(3);
    split.AddLoop(10, 0, 0, 1, 0, 1);
    r = Run(split, parents, { MakeCut(0, 1, 0, 0, 1) });
    Check(r.A == 0 && r.Independent.size() == 1 && r.Independent[0].first == 2);

    // root anchor가 성분 0과 1로 나뉘면 loop 자식 쪽인 1도 B가 아닌 독립으로 남는다.
    Scene rootSide;
    rootSide.Add(0, 0);
    rootSide.Add(0, 0);
    rootSide.Add(0, 1);
    rootSide.Add(1, 1);
    rootSide.Finish(2);
    rootSide.AddLoop(10, 0, 0, 1, 0, 1);
    r = Run(rootSide, parents, { MakeCut(0, 1, 0, 0, 1) });
    Check(r.A == 0 && r.B.empty());
    Check(r.Independent.size() == 1 && r.Independent[0].first == 1);
    Check(r.NotSeparated.size() == 1 && r.NotSeparated[0] == 0);
    Check(r.Enclosed[0][1] == 1 && r.Enclosed[0][2] == 0);
}

// 루트와 자식 joint에 지배 삼각형이 없을 때 root BFS 대체와 옛 규칙의 break 제외를 검사한다.
static void CheckFallback()
{
    // 0 최상위(삼각형 없음), 1 골반, 2 빈 중간 joint, 3 손, 4 빈 가지.
    const std::vector<uint32_t> parents = { UINT32_MAX, 0, 1, 2, 1 };
    Scene s;
    s.Add(1, 0);
    s.Add(1, 0);
    s.Add(3, 1);
    s.Finish(2);
    s.AddLoop(10, 0, 0, 1, 0, 1);
    auto r = Run(s, parents, { MakeCut(1, 2, 0, 0, 1), MakeCut(1, 4, 9, 9, 1) });
    Check(r.A == 0 && r.RootFallback == 1);
    Check(r.LegacyB.size() == 1 && r.LegacyB[0].first == 1 && r.LegacyExcluded.size() == 1 && r.LegacyExcluded[0] == 1);
    Check(r.B.size() == 1 && r.B[0] == std::make_pair(1u, 1u));
    Check(r.NotSeparated.size() == 1 && r.Independent.empty());

    // 자식 subtree anchor가 없어도 현재 규칙은 loop로 분류하고 제외는 legacy에만 남긴다.
    r = Run(s, parents, { MakeCut(1, 4, 0, 0, 1) });
    Check(r.LegacyExcluded.size() == 1 && r.LegacyExcluded[0] == 1);
    Check(r.B.size() == 1 && r.B[0] == std::make_pair(1u, 1u));
    Check(r.NotSeparated.empty() && r.Independent.empty());
    Check(AnchorClassify::Format(r).find("legacyExcludedP=[P1]") != std::string::npos);
}

// 척추와 두 팔의 중첩 후보를 loop로 분류하고 조상 중복 제거 후보와 비교한다.
static void CheckNested()
{
    // 0 골반, 1 척추, 2 왼팔, 3 오른팔이며 조각마다 성분이 다르다.
    const std::vector<uint32_t> parents = { UINT32_MAX, 0, 1, 1 };
    Scene s;
    s.Add(0, 0);
    s.Add(1, 1);
    s.Add(2, 2);
    s.Add(3, 3);
    s.Finish(4);
    s.AddLoop(10, 0, 0, 1, 0, 1);
    s.AddLoop(11, 5, 0, 1, 1, 2);
    s.AddLoop(12, 9, 0, 1, 1, 3);
    const std::vector<AnchorClassify::Cut> all = { MakeCut(0, 1, 0, 0, 1), MakeCut(1, 2, 5, 0, 1), MakeCut(1, 3, 9, 0, 1) };
    auto r = Run(s, parents, all);
    Check(r.A == 0 && r.B.size() == 3 && r.Independent.empty());
    Check(r.B[0] == std::make_pair(0u, 1u) && r.B[1] == std::make_pair(1u, 2u) && r.B[2] == std::make_pair(1u, 3u));

    // 척추만 후보이면 팔 성분은 독립으로 남는다.
    r = Run(s, parents, { all[0] });
    Check(r.B.size() == 1 && r.Independent.size() == 2);

    // 같은 성분이 두 P의 자식 쪽이면 순서와 무관하게 더 깊은 P가 가진다.
    Scene joined;
    joined.Add(0, 0);
    joined.Add(1, 1);
    joined.Add(2, 2);
    joined.Finish(3);
    joined.AddLoop(10, 0, 0, 1, 0, 2);
    joined.AddLoop(11, 5, 0, 1, 1, 2);
    r = Run(joined, parents, { MakeCut(0, 1, 0, 0, 1), MakeCut(1, 2, 5, 0, 1) });
    Check(r.B.size() == 1 && r.B[0] == std::make_pair(1u, 2u) && r.Independent.size() == 1);
    r = Run(joined, parents, { MakeCut(1, 2, 5, 0, 1), MakeCut(0, 1, 0, 0, 1) });
    Check(r.B.size() == 1 && r.B[0] == std::make_pair(1u, 2u));
}

// 교점을 감싸지 못한 loop는 닿기만 한 절단이므로 분리되지 않는다.
static void CheckTouchOnly()
{
    // loop가 교점에서 떨어져 있다.
    const std::vector<uint32_t> parents = { UINT32_MAX, 0 };
    Scene s;
    s.Add(0, 0);
    s.Add(1, 0);
    s.Add(1, 1);
    s.Finish(2);
    s.AddLoop(10, 10, 10, 1, 0, 1);
    auto r = Run(s, parents, { MakeCut(0, 1, 0, 0, 1) });
    Check(r.A == 0 && r.B.empty() && r.NotSeparated.size() == 1 && r.NotSeparated[0] == 0);
    Check(r.Enclosed[0][1] == 0 && r.Independent.size() == 1 && r.Independent[0].first == 1);

    // 교점이 없는 P는 loop와 무관하게 분리되지 않는다.
    s.AddLoop(11, 0, 0, 1, 0, 1);
    auto cut = MakeCut(0, 1, 0, 0, 1);
    cut.Valid = false;
    r = Run(s, parents, { cut });
    Check(r.B.empty() && r.NotSeparated.size() == 1);
    Check(AnchorClassify::Format(r).find("notSeparated=[P0]") != std::string::npos);
}

// 겹친 셸에서 같은 교점을 감싼 loop가 둘이면 두 자식 쪽 성분이 모두 B_i이다.
static void CheckOverlappingShells()
{
    // 바깥 loop와 안쪽 loop가 서로 다른 자식 쪽 성분을 가진다.
    const std::vector<uint32_t> parents = { UINT32_MAX, 0 };
    Scene s;
    s.Add(0, 0);
    s.Add(1, 1);
    s.Add(1, 2);
    s.Finish(3);
    s.AddLoop(10, 0, 0, 2, 0, 1);
    s.AddLoop(11, 0, 0, 1, 0, 2);
    const auto r = Run(s, parents, { MakeCut(0, 1, 0, 0, 1) });
    Check(r.B.size() == 2 && r.B[0] == std::make_pair(0u, 1u) && r.B[1] == std::make_pair(0u, 2u));
    Check(r.Enclosed[0][1] == 2 && r.Enclosed[0][2] == 2 && r.Independent.empty());
}

// 자식 joint가 자식 쪽에서 지배하는 삼각형이 없어도 loop로 B_i를 찾는다.
static void CheckChildJointWithoutTriangles()
{
    // 0 골반, 1 척추(자식 joint), 2 척추의 자식이며 척추 joint 삼각형은 모두 A 쪽이다.
    const std::vector<uint32_t> parents = { UINT32_MAX, 0, 1 };
    Scene s;
    s.Add(0, 0);
    s.Add(1, 0);
    s.Add(2, 1);
    s.Add(2, 1);
    s.Finish(2);
    s.AddLoop(10, 0, 0, 1, 0, 1);
    const auto r = Run(s, parents, { MakeCut(0, 1, 0, 0, 1) });
    Check(r.A == 0 && r.B.size() == 1 && r.B[0] == std::make_pair(0u, 1u) && r.Independent.empty());
    Check(r.LegacyB.empty() && r.LegacyNotSeparated.size() == 1 && r.LegacyNotSeparated[0] == 0);
    Check(AnchorClassify::Format(r).find("legacyNotSeparated=[P0:100%]") != std::string::npos);
}

// 모든 분류 사례를 실행하고 결과와 종료 코드를 반환한다.
int main() try
{
    // 모든 분류 규칙을 순서대로 검사한다.
    CheckSingle();
    CheckFallback();
    CheckNested();
    CheckTouchOnly();
    CheckOverlappingShells();
    CheckChildJointWithoutTriangles();

    // 전체 검사 성공을 표준 출력과 종료 코드로 알린다.
    std::puts("AnchorClassifyTests PASS (single, root two comps, fallback, nested, touch-only, overlapping shells, childless joint)");
    return 0;
}
catch (const std::exception& e)
{
    // 실패 사유와 비정상 종료 코드를 반환한다.
    std::puts(e.what());
    return 1;
}

// Developer Command Prompt, repository root; mkdir %TEMP%\CA4aCPU
// cl /nologo /EHsc /std:c++14 /utf-8 /W4 /O2 /Fo:%TEMP%\CA4aCPU\ /Fe:%TEMP%\CA4aCPU\PostCutGraphTests.exe MiniEngine\ModelViewer\Scene\tests\PostCutGraphTests.cpp MiniEngine\ModelViewer\Scene\PostCutGraph.cpp MiniEngine\Model\WeldedEdgeTopology.cpp
#include "../PostCutGraph.h"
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
        throw std::runtime_error("PostCutGraph test failed");
    }
}

// 공면 변만 있는 루프와 일반 교차가 섞인 루프의 양쪽 성분을 검사한다.
static void CheckOnPlaneLoop(bool mixed, bool remaining)
{
    // 적도 네 변과 양극으로 닫힌 팔면체를 만든다.
    std::vector<std::array<float, 3>> points = {{1,0,0},{0,1,0},{-1,0,0},{0,-1,0},{0,0,1},{0,0,-1}};
    if (mixed) points[0][2] = 0.2f;
    std::vector<uint32_t> indices;
    for (uint32_t i = 0; i < 4; ++i)
    {
        indices.insert(indices.end(), {i,(i+1)%4,4});
        indices.insert(indices.end(), {(i+1)%4,i,5});
    }
    auto topo = BuildWeldedEdgeTopology({points}, {indices});
    topo.Valid = true;
    std::vector<PostCutGraph::Triangle> tris(8);
    std::vector<std::array<uint32_t, 8>> segments;
    for (uint32_t t = 0; t < 8; ++t)
    {
        auto& item = tris[t];
        item.Available = true;
        item.Patch = remaining && t % 2 ? UINT32_MAX : t;
        uint32_t zeros = 0;
        for (uint32_t k = 0; k < 3; ++k)
        {
            const float z = points[indices[3*t+k]][2];
            item.Signs[k] = z > 0 ? 1 : z < 0 ? -1 : 0;
            zeros += z == 0;
            if (z != 0) item.Sides |= z > 0 ? 1u : 2u;
        }
        if (item.Patch != UINT32_MAX && (item.Sides == 3 || (zeros == 2 && item.Sides == 1)))
            segments.push_back({t,7,1,0,0,0,0,0});
    }

    // kind 4는 비활성이며 활성 kind 2는 음수 incident를 통해 조회한다.
    segments.push_back({1,7,0,0,0,0,0,0});
    const auto graph = PostCutGraph::Build(topo, tris, 8, segments);
    Check(graph.CompSize.size() == (remaining ? 1u : 2u));
    Check((graph.LoopComp.at(7)[0] == graph.LoopComp.at(7)[1]) == remaining);
    Check(graph.AmbiguousLoops.empty() && graph.UnresolvedLoops.empty());
    Check(graph.LoopComp.at(7)[1] != UINT32_MAX);
    Check(graph.LoopComp.at(7)[1] == graph.Comp[remaining ? 1u : 11u]);

    // 음수 incident가 제거되면 진단 누락 대신 미해결 루프를 보존한다.
    if (!mixed && !remaining)
    {
        tris[1].Available = false;
        const auto unresolved = PostCutGraph::Build(topo, tris, 8, segments);
        Check(unresolved.UnresolvedLoops.count(7) == 1);
        Check(unresolved.AmbiguousLoops.count(7) == 1);
    }
}

// 음수 면의 공면 접촉과 잔여 원본 접합 및 완전 공면을 검사한다.
static void CheckCoplanarContacts()
{
    // 공면 변을 공유하는 두 음수 삼각형의 side 1은 연결되어야 한다.
    auto topo = BuildWeldedEdgeTopology({{{0,0,0},{1,0,0},{0,1,-1},{0,-1,-1}}}, {{0,1,2,1,0,3}});
    topo.Valid = true;
    std::vector<PostCutGraph::Triangle> tris(2);
    for (uint32_t t = 0; t < 2; ++t)
    {
        tris[t].Available = true;
        tris[t].Patch = t;
        tris[t].Sides = 2;
        tris[t].Signs = {0,0,-1};
    }
    Check(PostCutGraph::Build(topo, tris, 2, {}).CompSize.size() == 1);
    tris[0].Patch = UINT32_MAX;
    Check(PostCutGraph::Build(topo, tris, 2, {}).CompSize.size() == 1);
    tris[0].Patch = 0;
    tris[1].Patch = UINT32_MAX;
    Check(PostCutGraph::Build(topo, tris, 2, {}).CompSize.size() == 1);

    // 양쪽 노드를 가진 완전 공면도 같은 삼각형의 양쪽을 직접 잇지 않는다.
    for (uint32_t t = 0; t < 2; ++t)
    {
        tris[t].Patch = t;
        tris[t].Sides = 3;
        tris[t].Signs = {0,0,0};
    }
    const auto graph = PostCutGraph::Build(topo, tris, 2, {});
    Check(graph.CompSize == std::vector<uint32_t>({2,2}));
    Check(graph.Comp[2] != graph.Comp[3]);
}
// 닫힌 사각 튜브와 같은 위상을 실제 정점과 인덱스로 구성한다.
int main() try
{
    // 평면 양쪽 링과 양 끝 뚜껑을 구성한다.
    using P = std::array<float, 3>;
    const std::vector<P> points = { {-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1},
        {-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1} };
    const std::vector<uint32_t> indices = {0,2,1,0,3,2,4,5,6,4,6,7,
        0,1,5,0,5,4,1,2,6,1,6,5,2,3,7,2,7,6,3,0,4,3,4,7};
    auto topo = BuildWeldedEdgeTopology({points}, {indices});
    topo.Valid = true;
    std::vector<PostCutGraph::Triangle> tris(12);
    std::vector<std::array<uint32_t, 8>> segments;
    for (uint32_t t = 0; t < 12; ++t)
    {
        auto& item = tris[t];
        item.Available = true;
        item.Patch = t;
        for (uint32_t k = 0; k < 3; ++k)
        {
            item.Signs[k] = points[indices[3*t+k]][2] > 0 ? 1 : -1;
            item.Sides |= item.Signs[k] > 0 ? 1u : 2u;
        }
        if (t >= 4) segments.push_back({t,4,1,0,0,0,0,0});
    }
    const auto cut = PostCutGraph::Build(topo, tris, 12, segments);
    Check(cut.CompSize.size() == 2 && cut.LoopComp.at(4)[0] != cut.LoopComp.at(4)[1]);
    Check(cut.Nodes == 20 && cut.Representatives[0] == 13 && cut.Representatives[1] == 16);
    Check(PostCutGraph::Build(topo, tris, 12, segments).Comp == cut.Comp);

    // 일부만 건드려 남은 원본 교차면이 양쪽을 이어 주는 경우를 검사한다.
    auto touching = tris;
    touching[4].Patch = UINT32_MAX;
    auto touchSegments = segments;
    touchSegments.erase(touchSegments.begin());
    const auto touch = PostCutGraph::Build(topo, touching, 12, touchSegments);
    Check(touch.CompSize.size() == 1 && touch.LoopComp.at(4)[0] == touch.LoopComp.at(4)[1]);

    // 겹치는 중첩 shell도 용접 변을 공유하지 않으면 네 성분으로 남는다.
    auto inner = points;
    for (auto& p : inner) for (float& v : p) v *= 0.8f;
    auto shells = BuildWeldedEdgeTopology({points,inner}, {indices,indices});
    shells.Valid = true;
    auto doubled = tris;
    for (auto item : tris)
    {
        item.Patch += 12;
        doubled.push_back(item);
    }
    Check(PostCutGraph::Build(shells, doubled, 24, {}).CompSize.size() == 4);

    // 하나의 비다양체 변에 붙은 모든 incident와 제거 상태를 검사한다.
    auto nonmanifold = BuildWeldedEdgeTopology({{{0,0,0},{1,0,0},{0,1,0},{0,-1,0},{0,0,1}}},
        {{0,1,2,1,0,3,0,1,4}});
    nonmanifold.Valid = true;
    std::vector<PostCutGraph::Triangle> incidents(3);
    for (auto& item : incidents) item.Available = true;
    Check(PostCutGraph::Build(nonmanifold, incidents, 0, {}).CompSize == std::vector<uint32_t>{3});
    incidents[1].Available = false;
    Check(PostCutGraph::Build(nonmanifold, incidents, 0, {}).CompSize == std::vector<uint32_t>{2});
    // 공면 접촉과 두 종류의 루프 선분 조합을 추가 검증한다.
    CheckCoplanarContacts();
    CheckOnPlaneLoop(false, false);
    CheckOnPlaneLoop(false, true);
    CheckOnPlaneLoop(true, false);
    std::puts("PostCutGraphTests PASS (tube, touch, nested shells, non-manifold, removed, deterministic)");
    return 0;
}
catch (const std::exception& e)
{
    // 실패 사유와 비정상 종료 코드를 반환한다.
    std::puts(e.what());
    return 1;
}

#include "PostCutGraph.h"
#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace PostCutGraph
{
// 최소 노드를 대표로 유지하고 실제로 잘리지 않은 용접 변을 연결한다.
Result Build(const WeldedEdgeTopology& topo, const std::vector<Triangle>& triangles,
    uint32_t patchCount, const std::vector<std::array<uint32_t, 8>>& segments)
{
    // 입력을 검사하고 패치 역참조와 활성 노드 작업 배열을 한 번 준비한다.
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    const uint32_t n = uint32_t(triangles.size());
    const uint32_t total = n + 2 * patchCount;
    if (!topo.Valid || topo.Neighbors.size() != size_t(n) * 3)
        throw std::invalid_argument("post-cut topology");
    Result r;
    static thread_local std::vector<uint32_t> parent;
    static thread_local std::vector<uint32_t> sources;
    parent.assign(total, UINT32_MAX);
    sources.assign(patchCount, UINT32_MAX);
    for (uint32_t t = 0; t < n; ++t)
    {
        const auto& item = triangles[t];
        if (item.Patch != UINT32_MAX) sources.at(item.Patch) = t;
        if (!item.Available) continue;
        if (item.Patch == UINT32_MAX) parent[t] = t;
        else for (uint32_t s = 0; s < 2; ++s)
            if (item.Sides & (1u << s))
            {
                const uint32_t node = n + 2 * item.Patch + s;
                parent.at(node) = node;
            }
    }
    const auto nodesDone = Clock::now();

    // 경로 압축으로 최소 대표를 찾는다.
    const auto find = [&](uint32_t node)
    {
        // 부모를 조부모로 올리며 연결 경로를 줄인다.
        while (parent[node] != node)
        {
            parent[node] = parent[parent[node]];
            node = parent[node];
        }
        return node;
    };

    // 일반 이웃은 직접 처리하고 비다양체 목록은 복사 없이 방문한다.
    const auto visit = [&](uint32_t slot, const auto& action)
    {
        // 경계에는 이웃이 없으며 예외 변만 희소 표를 조회한다.
        const uint32_t next = topo.Neighbors[slot];
        if (next == WeldedEdgeTopology::Boundary) return;
        if (next != WeldedEdgeTopology::NonManifold) action(next);
        else
        {
            const auto at = std::lower_bound(topo.ExceptionSlots.begin(), topo.ExceptionSlots.end(),
                std::array<uint32_t, 2>{ slot, 0 });
            if (at == topo.ExceptionSlots.end() || (*at)[0] != slot)
                throw std::invalid_argument("post-cut exception slot");
            for (uint32_t u : topo.Exceptions.at((*at)[1]).Triangles) action(u);
        }
    };
    for (uint32_t t = 0; t < n; ++t)
    {
        const auto& a = triangles[t];
        if (!a.Available) continue;
        for (uint32_t e = 0; e < 3; ++e)
        {
            // 공유 변의 각 반공간 부분을 같은 쪽 노드끼리 즉시 합친다.
            visit(3 * t + e, [&](uint32_t u)
            {
                // 무방향 변을 한 번만 방문하며 제거된 면은 건너뛴다.
                const auto& b = triangles.at(u);
                if (u <= t || !b.Available) return;
                for (uint32_t s = 0; s < 2; ++s)
                {
                    const int x = a.Signs[e];
                    const int y = a.Signs[(e + 1) % 3];
                    const bool part = (x == 0 && y == 0) || (s == 0 ? std::max(x, y) > 0 : std::min(x, y) < 0);
                    if ((a.Patch != UINT32_MAX || b.Patch != UINT32_MAX) && !part) continue;
                    if (a.Patch != UINT32_MAX && !(a.Sides & (1u << s))) continue;
                    if (b.Patch != UINT32_MAX && !(b.Sides & (1u << s))) continue;
                    const uint32_t v = a.Patch == UINT32_MAX ? t : n + 2 * a.Patch + s;
                    const uint32_t w = b.Patch == UINT32_MAX ? u : n + 2 * b.Patch + s;
                    const uint32_t vr = find(v);
                    const uint32_t wr = find(w);
                    parent[std::max(vr, wr)] = std::min(vr, wr);
                }
            });
        }
    }

    // 부모 배열을 재사용하며 결정적인 성분 번호와 크기를 기록한다.
    r.Comp.assign(total, UINT32_MAX);
    for (uint32_t node = 0; node < total; ++node)
    {
        if (parent[node] == UINT32_MAX) continue;
        const uint32_t representative = find(node);
        if (r.Comp[representative] == UINT32_MAX)
        {
            r.Comp[representative] = uint32_t(r.CompSize.size());
            r.CompSize.push_back(0);
            r.Representatives.push_back(representative);
        }
        r.Comp[node] = r.Comp[representative];
        ++r.CompSize[r.Comp[node]];
        ++r.Nodes;
    }
    const auto unionDone = Clock::now();

    // 활성 선분을 조회하고 공면 변의 음수 쪽은 incident 삼각형에서 찾는다.
    for (const auto& segment : segments)
    {
        if (!(segment[2] & 1)) continue;
        const uint32_t t = sources.at(segment[0]);
        const uint32_t node = n + 2 * segment[0];
        std::array<uint32_t, 2> pair = { r.Comp.at(node), r.Comp.at(node + 1) };
        const auto& a = triangles.at(t);
        for (uint32_t e = 0; e < 3; ++e)
        {
            if (a.Signs[e] != 0 || a.Signs[(e + 1) % 3] != 0 || a.Signs[(e + 2) % 3] <= 0) continue;
            pair[1] = UINT32_MAX;

            // 같은 용접 변을 가진 음수 세 번째 정점의 성분만 후보로 쓴다.
            visit(3 * t + e, [&](uint32_t u)
            {
                // 제거된 면과 양수·공면 incident는 음수 쪽 후보에서 제외한다.
                const auto& b = triangles.at(u);
                if (u == t || !b.Available) return;
                if (*std::min_element(b.Signs.begin(), b.Signs.end()) >= 0) return;
                const uint32_t candidate = r.Comp.at(b.Patch == UINT32_MAX ? u : n + 2 * b.Patch + 1);
                if (candidate == UINT32_MAX) return;
                if (pair[1] != UINT32_MAX && pair[1] != candidate) r.AmbiguousLoops.insert(segment[1]);
                pair[1] = candidate;
            });
        }

        // 선분 간 성분 불일치는 루프 단위 모호함으로 보존한다.
        const auto inserted = r.LoopComp.emplace(segment[1], pair);
        if (!inserted.second && inserted.first->second != pair) r.AmbiguousLoops.insert(segment[1]);
        if (pair[0] == UINT32_MAX || pair[1] == UINT32_MAX) r.UnresolvedLoops.insert(segment[1]);
    }
    r.MsNodes = std::chrono::duration<double, std::milli>(nodesDone - start).count();
    r.MsUnion = std::chrono::duration<double, std::milli>(unionDone - nodesDone).count();
    r.MsLoops = std::chrono::duration<double, std::milli>(Clock::now() - unionDone).count();
    return r;
}
}
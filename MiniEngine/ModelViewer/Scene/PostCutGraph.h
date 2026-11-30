#pragma once
#include "../../Model/WeldedEdgeTopology.h"
#include <map>
#include <set>

namespace PostCutGraph
{
struct Triangle
{
    bool Available = false;
    uint32_t Patch = UINT32_MAX, Sides = 0; // 원본=t, 패치=N+2*Patch+side
    std::array<int8_t, 3> Signs = {};
};
struct Result
{
    std::vector<uint32_t> Comp, CompSize, Representatives;
    std::map<uint32_t, std::array<uint32_t, 2>> LoopComp;
    std::set<uint32_t> AmbiguousLoops, UnresolvedLoops;
    uint32_t Nodes = 0;
    double MsNodes = 0, MsUnion = 0, MsLoops = 0;
};
// 용접 변의 반평면 부분만 연결하며 cap은 양쪽 성분 조회에만 쓴다.
Result Build(const WeldedEdgeTopology& topology, const std::vector<Triangle>& triangles,
    uint32_t patchCount, const std::vector<std::array<uint32_t, 8>>& segments);
}

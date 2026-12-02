#include "ComponentOwnership.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace ComponentOwnership
{
// A 하나와 B별 break 및 독립 슬롯의 순서를 명시한다.
std::vector<BodyKind> BuildBodyKinds(uint32_t breaks, uint32_t independent)
{
    // A/B 순서는 기존 body 번호를 보존하고 독립 body는 끝에 붙인다.
    std::vector<BodyKind> kinds(1, BodyKind::A);
    kinds.insert(kinds.end(), breaks, BodyKind::B);
    kinds.insert(kinds.end(), independent, BodyKind::Independent);
    return kinds;
}

// A/B/독립 순서와 결정 7의 두 불변식을 함께 검사한다.
bool ValidateBodyPlan(const std::vector<BodyKind>& kinds, std::size_t breaks, std::size_t bodies)
{
    // A는 첫 슬롯 하나뿐이며 B 뒤에는 독립 body만 허용한다.
    if (kinds.empty() || kinds.front() != BodyKind::A || kinds.size() != bodies) return false;
    size_t b = 0, independent = 0;
    for (size_t i = 1; i < kinds.size(); ++i)
    {
        if (kinds[i] == BodyKind::B && !independent) ++b;
        else if (kinds[i] == BodyKind::Independent) ++independent;
        else return false;
    }
    return breaks == b && bodies == 1 + b + independent;
}

// 실패한 요청의 부분 소유권 표가 외부로 나가지 않게 한다.
static Result Fail(const char* reason)
{
    // 기본 invalid 결과에 실패 사유만 담는다.
    Result r;
    r.Fallback = reason;
    return r;
}

// 노드 배치와 활성 플래그를 검사하고 원본 잔여와 side 노드를 각각 센다.
TriangleCounts CountTriangles(const std::vector<uint32_t>& comp, uint32_t componentCount,
    uint32_t originalCount, uint32_t patchCount, const std::vector<bool>& alive)
{
    // 원본 뒤에 패치당 두 side가 오는 배치와 활성 표 길이를 검증한다.
    if (originalCount > comp.size() || (comp.size() - originalCount) / 2 != patchCount
        || (comp.size() - originalCount) % 2 != 0 || alive.size() != comp.size())
        throw std::invalid_argument("ownership count nodes");

    // 같은 성분에 속한 양쪽 side도 별도 삼각형으로 세고 제거 노드는 건너뛴다.
    TriangleCounts counts;
    counts.Original.assign(componentCount, 0);
    counts.Patch.assign(componentCount, 0);
    for (size_t node = 0; node < comp.size(); ++node)
    {
        if (!alive[node] || comp[node] == UINT32_MAX) continue;
        auto& values = node < originalCount ? counts.Original : counts.Patch;
        ++values.at(comp[node]);
    }
    return counts;
}

// 전체 성분의 joint별 home을 구해 패치 후보를 기존 A/B로 돌려보내고 비-home 후보는 지배 joint의 home 소속에 합류시킨다.
static bool ApplyHomes(const Input& in, const std::vector<uint32_t>& bodyP, Result& result)
{
    // 성분 번호 순회와 엄격한 면적 비교로 home 동점은 낮은 성분에 둔다.
    if (in.DominatedArea.size() != in.Area.size()) return false;
    std::map<uint32_t, std::pair<uint32_t, double>> homes;
    for (uint32_t comp = 0; comp < in.DominatedArea.size(); ++comp)
        for (const auto& joint : in.DominatedArea[comp])
        {
            if (joint.first >= in.Parents.size() || !std::isfinite(joint.second) || joint.second < 0)
                return false;
            if (joint.second == 0) continue;
            auto at = homes.find(joint.first);
            if (at == homes.end() || joint.second > at->second.second)
                homes[joint.first] = { comp, joint.second };
        }

    // 실제 선택한 B의 자식 root만 등록하므로 dedup에서 제외된 nested P는 owner가 아니다.
    std::map<uint32_t, uint32_t> childBodies;
    for (uint32_t b = 0; b < bodyP.size(); ++b)
    {
        const auto child = in.ChildRoots.find(bodyP[b]);
        if (child == in.ChildRoots.end() || child->second >= in.Parents.size()
            || !childBodies.emplace(child->second, b + 1).second) return false;
    }

    // joint에서 위로 처음 만나는 자식 root가 가장 깊은 B이며 없으면 A이다.
    std::vector<std::map<uint32_t, double>> votes(in.Area.size());
    std::vector<std::vector<uint32_t>> joints(in.Area.size());
    std::map<uint32_t, uint32_t> jointOwner;
    for (const auto& home : homes)
    {
        uint32_t owner = 0, node = home.first;
        for (std::size_t step = 0; node != UINT32_MAX; ++step)
        {
            if (node >= in.Parents.size() || step >= in.Parents.size()) return false;
            const auto body = childBodies.find(node);
            if (!owner && body != childBodies.end()) owner = body->second;
            node = in.Parents[node];
        }
        jointOwner[home.first] = owner;
        votes[home.second.first][owner] += home.second.second;
        joints[home.second.first].push_back(home.first);
    }

    // loop 소유 성분은 건드리지 않고 home 없는 패치 후보에만 독립 임계를 남긴다.
    std::vector<uint32_t> remaining;
    std::vector<bool> candidate(in.Area.size(), false), assigned(in.Area.size(), false);
    for (uint32_t comp : result.IndepAsA) candidate[comp] = true;
    for (uint32_t comp : result.IndepAsA)
    {
        if (!in.PatchTriangleCounts[comp] || (joints[comp].empty() && !in.RootAnchorComps.count(comp)))
        {
            remaining.push_back(comp);
            continue;
        }
        uint32_t owner = 0;
        double largest = -1;
        for (const auto& vote : votes[comp])
            if (vote.second > largest)
            {
                owner = vote.first;
                largest = vote.second;
            }
        if (in.RootAnchorComps.count(comp)) owner = 0;
        result.ComponentBody[comp] = owner;
        assigned[comp] = true;
        result.HomeJoints.emplace(comp, std::move(joints[comp]));
    }

    // 비-home 후보는 가장 넓게 지배한 joint의 home과 같은 body에 합류하고 지배 joint가 없으면 독립으로 남긴다.
    std::vector<uint32_t> independent;
    for (uint32_t comp : remaining)
    {
        // 패치 없는 성분은 합류시키지 않고 지배 면적 동점은 낮은 joint가 이긴다.
        uint32_t joint = UINT32_MAX;
        double area = 0;
        if (in.PatchTriangleCounts[comp])
            for (const auto& dominated : in.DominatedArea[comp])
                if (dominated.second > area) { joint = dominated.first; area = dominated.second; }
        if (joint == UINT32_MAX)
        {
            independent.push_back(comp);
            continue;
        }

        // home 성분이 아직 미귀속이면 그 joint의 B 소속 규칙을 직접 적용한다.
        const uint32_t homeComp = homes.at(joint).first;
        const uint32_t body = candidate[homeComp] && !assigned[homeComp]
            ? jointOwner.at(joint) : result.ComponentBody[homeComp];
        result.ComponentBody[comp] = body;
        result.Joined.emplace(comp, std::array<uint32_t, 3>{ joint, homeComp, body });
    }
    result.IndepAsA.swap(independent);
    return true;
}

// 계층과 loop 입력을 검증해 P별 소유권 표를 만들고 선택적으로 독립 body 계획을 덧붙인다.
Result Build(const Input& in)
{
    // 그래프 실패와 모호함은 소유권 계산 전에 요청 전체를 폴백한다.
    if (!in.GraphValid) return Fail("invalid-graph");
    if (!in.AmbiguousLoops.empty()) return Fail("ambiguous-loops");
    if (!in.UnresolvedLoops.empty()) return Fail("unresolved-loops");
    const size_t count = in.Area.size();
    if (in.PlanIndependent && (in.PatchTriangleCounts.size() != count
        || in.OriginalTriangleCounts.size() != count)) return Fail("invalid-patch-counts");
    if (in.A >= count || !in.RootAnchorComps.count(in.A)) return Fail("invalid-anchor");
    for (double area : in.Area)
        if (!std::isfinite(area) || area < 0) return Fail("invalid-area");
    for (uint32_t comp : in.RootAnchorComps)
        if (comp >= count) return Fail("invalid-anchor");

    // 활성 노드와 정상 loop의 양쪽 성분 범위를 검사한다.
    std::vector<bool> present(count, false);
    for (uint32_t comp : in.Comp)
    {
        if (comp == UINT32_MAX) continue;
        if (comp >= count) return Fail("invalid-graph");
        present[comp] = true;
    }
    if (std::find(present.begin(), present.end(), false) != present.end()) return Fail("invalid-graph");
    for (const auto& loop : in.LoopComp)
        for (uint32_t comp : loop.second)
            if (comp >= count) return Fail("unresolved-loops");

    // 후보 P와 요청이 선택한 순서의 body 번호를 유일하게 등록한다.
    const auto& bodyP = in.BodyP.empty() ? in.DedupP : in.BodyP;
    std::map<uint32_t, size_t> indices;
    std::map<uint32_t, uint32_t> bodies;
    for (size_t i = 0; i < in.Cuts.size(); ++i)
        if (in.Cuts[i].P == UINT32_MAX || !indices.emplace(in.Cuts[i].P, i).second)
            return Fail("invalid-p");
    for (size_t i = 0; i < bodyP.size(); ++i)
        if (!indices.count(bodyP[i]) || !bodies.emplace(bodyP[i], uint32_t(i + 1)).second)
            return Fail("invalid-dedup");
    if (!in.BodyP.empty() && bodies.size() != indices.size()) return Fail("invalid-body-p");

    // 각 P의 전체 조상 경로로 순환을 검사하고 선택한 body의 가장 가까운 P를 찾는다.
    Result r;
    std::vector<std::vector<uint32_t>> paths(in.Cuts.size());
    std::vector<uint32_t> cutBody(in.Cuts.size());
    for (size_t i = 0; i < in.Cuts.size(); ++i)
    {
        uint32_t p = in.Cuts[i].P, ancestor = UINT32_MAX;
        auto& path = paths[i];
        while (p != UINT32_MAX)
        {
            const auto at = indices.find(p);
            if (at == indices.end() || path.size() >= in.Cuts.size()) return Fail("invalid-p-graph");
            path.push_back(p);
            if (ancestor == UINT32_MAX && bodies.count(p)) ancestor = p;
            p = in.Cuts[at->second].ParentP;
        }
        if (ancestor == UINT32_MAX) return Fail("unresolved-dedup-ancestor");
        cutBody[i] = bodies.at(ancestor);
        if (!bodies.count(in.Cuts[i].P)) r.NestedToDedup[in.Cuts[i].P] = ancestor;
    }

    // root 성분도 후보에 허용하되 A와 분리되지 않은 loop는 소유하지 않는다.
    std::vector<size_t> owners(count, in.Cuts.size());
    for (size_t i = 0; i < in.Cuts.size(); ++i)
        for (const auto& claim : in.Cuts[i].Loops)
        {
            const auto loop = in.LoopComp.find(claim[0]);
            if (loop == in.LoopComp.end()) return Fail("unresolved-loops");
            const auto& sides = loop->second;
            if (!((sides[0] == claim[1] && sides[1] == claim[2])
                || (sides[1] == claim[1] && sides[0] == claim[2]))) return Fail("invalid-loop-claim");
            const uint32_t comp = claim[1];
            if (comp == in.A || comp == claim[2]) continue;
            const size_t previous = owners[comp];
            if (previous == in.Cuts.size())
            {
                owners[comp] = i;
                continue;
            }

            // 조상 관계가 없는 두 P의 주장은 모호하며 자손 P만 기존 소유자를 대체한다.
            const auto& path = paths[i];
            const auto& oldPath = paths[previous];
            if (std::find(path.begin(), path.end(), in.Cuts[previous].P) != path.end()) owners[comp] = i;
            else if (std::find(oldPath.begin(), oldPath.end(), in.Cuts[i].P) == oldPath.end())
                return Fail("ambiguous-claims");
        }

    // 최종 소유 성분이 없는 P를 기록하고 독립 성분을 임시 A body에 둔다.
    r.ComponentBody.assign(count, 0);
    std::vector<bool> separated(in.Cuts.size(), false);
    for (size_t comp = 0; comp < count; ++comp)
    {
        const size_t owner = owners[comp];
        if (owner != in.Cuts.size())
        {
            r.ComponentBody[comp] = cutBody[owner];
            separated[owner] = true;
        }
        else if (comp != in.A) r.IndepAsA.push_back(uint32_t(comp));
    }
    for (size_t i = 0; i < in.Cuts.size(); ++i)
        if (!separated[i]) r.NotSeparated.push_back(in.Cuts[i].P);

    // 선택한 body에 성분이 하나도 없으면 nested P도 같은 Missing 제거 대상으로 남긴다.
    std::vector<bool> bodyOwned(bodyP.size() + 1, false);
    for (uint32_t body : r.ComponentBody) bodyOwned[body] = true;
    for (size_t i = 0; i < bodyP.size(); ++i)
        if (!bodyOwned[i + 1]) r.RemovedDedupP.push_back(bodyP[i]);

    // loop 기반 Missing 판정은 보존하며 home 귀속으로 새 B나 break를 만들지 않는다.
    if (in.PlanIndependent && !in.DominatedArea.empty() && !ApplyHomes(in, bodyP, r))
        return Fail("invalid-home-input");

    // home 귀속 뒤 남은 후보를 성분 번호 순서로 A/B 슬롯 뒤에 계획한다.
    if (in.PlanIndependent)
        for (uint32_t comp : r.IndepAsA)
        {
            if (!in.PatchTriangleCounts[comp]) continue;
            const uint64_t triangles = uint64_t(in.OriginalTriangleCounts[comp]) + in.PatchTriangleCounts[comp];
            if (triangles < MinIndependentTriangles) r.MergedSmall.push_back(comp);
            else r.IndependentBodies.push_back({ comp, uint32_t(bodyP.size() + 1 + r.IndependentBodies.size()) });
        }

    // 모든 정상 loop의 양쪽과 그래프 노드 순서의 triangle-side 몸체를 보존한다.
    for (const auto& loop : in.LoopComp)
        r.LoopBody[loop.first] = { r.ComponentBody[loop.second[0]], r.ComponentBody[loop.second[1]] };
    for (uint32_t comp : in.Comp)
        r.NodeBody.push_back(comp == UINT32_MAX ? UINT32_MAX : r.ComponentBody[comp]);
    r.Valid = true;
    return r;
}

// 원본 노드를 건너뛰고 PostCutGraph의 패치 번호와 side 순서를 그대로 유지한다.
std::vector<std::array<uint32_t, 2>> ToTriangleSideBody(
    const std::vector<uint32_t>& nodeBody, uint32_t originalCount, uint32_t patchCount)
{
    // 뺄셈 이후 길이를 검사해 범위 초과와 잘못된 노드 수를 거절한다.
    if (originalCount > nodeBody.size() || (nodeBody.size() - originalCount) / 2 != patchCount
        || (nodeBody.size() - originalCount) % 2 != 0)
        throw std::invalid_argument("ownership node count");

    // 제거된 side의 MAX도 바꾸지 않고 연속한 두 노드를 한 행으로 옮긴다.
    std::vector<std::array<uint32_t, 2>> table(patchCount);
    for (size_t patch = 0; patch < patchCount; ++patch)
        table[patch] = { nodeBody[originalCount + 2 * patch], nodeBody[originalCount + 2 * patch + 1] };
    return table;
}

// DiagnoseCapLoops와 ClassifyCutBodies가 쓰는 leader별 양쪽 몸체 배열을 만든다.
std::vector<std::array<uint32_t, 2>> ToLoopSideBody(
    const std::map<uint32_t, std::array<uint32_t, 2>>& loopBody)
{
    // 빈 입력도 기존 cap 표처럼 MAX 한 행을 두고 sentinel leader는 거절한다.
    if (!loopBody.empty() && loopBody.rbegin()->first == UINT32_MAX)
        throw std::invalid_argument("ownership loop leader");
    const size_t count = loopBody.empty() ? 1 : size_t(loopBody.rbegin()->first) + 1;
    std::vector<std::array<uint32_t, 2>> table(count, { UINT32_MAX, UINT32_MAX });

    // 비-P와 같은 몸체 loop도 drop 값으로 바꾸지 않고 양쪽 귀속을 남긴다.
    for (const auto& loop : loopBody) table[loop.first] = loop.second;
    return table;
}
}

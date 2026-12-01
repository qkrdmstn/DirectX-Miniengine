#include "AnchorClassify.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace AnchorClassify
{
// 정점 weight를 팔레트 joint별로 합해 삼각형 지배 joint와 면적을 section 순서로 저장한다.
Cache BuildCache(const std::vector<SkinCpuSection>& sections, const std::vector<uint32_t>& jointNodes)
{
    Cache out;
    for (const auto& section : sections)
        for (size_t t = 0; t + 2 < section.Indices.size(); t += 3)
        {
            // 세 정점의 비어 있지 않은 weight를 joint별로 누적한다.
            std::array<std::pair<uint32_t, uint32_t>, 12> sums;
            size_t count = 0;
            for (size_t k = 0; k < 3; ++k)
            {
                const auto& v = section.at(section.Indices[t + k]);
                for (size_t j = 0; j < 4; ++j)
                {
                    if (!v.Weights[j]) continue;
                    const uint32_t joint = section.StartJoint + v.Joints[j];
                    size_t at = 0;
                    while (at < count && sums[at].first != joint) ++at;
                    if (at == count) sums[count++] = { joint, 0 };
                    sums[at].second += v.Weights[j];
                }
            }

            // 최대 합을 고르고 동점이면 낮은 팔레트 번호를 남긴다.
            uint32_t best = UINT32_MAX, most = 0;
            for (size_t i = 0; i < count; ++i)
                if (sums[i].second > most || (sums[i].second == most && sums[i].first < best))
                {
                    best = sums[i].first;
                    most = sums[i].second;
                }
            out.Joint.push_back(best == UINT32_MAX ? UINT32_MAX : jointNodes.at(best));

            // 외적 크기의 절반으로 rest 삼각형 면적을 구한다.
            const auto& a = section.at(section.Indices[t]);
            const auto& b = section.at(section.Indices[t + 1]);
            const auto& c = section.at(section.Indices[t + 2]);
            double u[3], w[3];
            for (size_t j = 0; j < 3; ++j)
            {
                u[j] = double(b.Position[j]) - a.Position[j];
                w[j] = double(c.Position[j]) - a.Position[j];
            }
            const double x = u[1] * w[2] - u[2] * w[1];
            const double y = u[2] * w[0] - u[0] * w[2];
            const double z = u[0] * w[1] - u[1] * w[0];
            out.Area.push_back(float(0.5 * std::sqrt(x * x + y * y + z * z)));
        }
    return out;
}

// 선분 목록으로 이루어진 다각형 안에 점이 있는지 짝수-홀수 규칙으로 판정한다.
static bool ContainsPoint(const std::vector<std::array<float, 4>>& edges, const float (&point)[2])
{
    // 세 변 미만은 폐곡선이 아니다.
    if (edges.size() < 3) return false;

    // 점에서 +x로 쏜 반직선과 반개구간으로 교차하는 변마다 상태를 뒤집는다.
    bool inside = false;
    for (const auto& e : edges)
    {
        const double y0 = e[1], y1 = e[3];
        if ((y0 > point[1]) == (y1 > point[1])) continue;
        const double x = e[0] + (point[1] - y0) * (double(e[2]) - e[0]) / (y1 - y0);
        if (point[0] < x) inside = !inside;
    }
    return inside;
}
// node가 root의 subtree 안에 있는지 확인하며 부모 순환은 거절한다.
static bool Inside(uint32_t node, uint32_t root, const std::vector<uint32_t>& parents)
{
    // 부모를 따라 올라가며 포함 여부와 계층 순환을 검사한다.
    for (size_t step = 0; node < parents.size(); ++step)
    {
        if (node == root)
            return true;
        if (step > parents.size())
            throw std::invalid_argument("anchor parent cycle");
        node = parents[node];
    }
    return false;
}

// BFS 순서(같은 깊이는 낮은 노드 번호)로 anchor가 있는 첫 joint를 찾으며 막힌 subtree는 건너뛴다.
static uint32_t FindAnchor(uint32_t start, const std::vector<uint32_t>& parents,
    const std::vector<std::map<uint32_t, double>>& anchors, const std::vector<uint32_t>& blocked)
{
    std::vector<uint32_t> queue{ start };
    for (size_t i = 0; i < queue.size(); ++i)
    {
        // 큐 길이가 노드 수를 넘으면 순환으로 본다.
        const uint32_t node = queue[i];
        if (node >= parents.size() || queue.size() > parents.size()) throw std::invalid_argument("anchor skeleton");
        bool skip = false;
        for (uint32_t root : blocked) skip = skip || Inside(node, root, parents);
        if (skip) continue;
        if (!anchors[node].empty()) return node;
        for (uint32_t child = 0; child < parents.size(); ++child)
            if (parents[child] == node) queue.push_back(child);
    }
    return UINT32_MAX;
}

// 지배 joint 면적으로 A를 정하고 절단 loop로 B_i를 정하며 옛 자식 anchor 규칙은 비교용으로 함께 남긴다.
Result Classify(const Cache& cache, const std::vector<uint32_t>& parents,
    const std::vector<PostCutGraph::Triangle>& triangles, const PostCutGraph::Result& graph,
    const std::vector<Cut>& cuts, const LoopEdges& loops, bool explain)
{
    // 캐시와 위상 삼각형 수가 어긋나면 진단을 거절한다.
    if (cache.Joint.size() != triangles.size() || cache.Area.size() != triangles.size())
        throw std::invalid_argument("anchor cache size");
    Result r;
    r.Comps = uint32_t(graph.CompSize.size());

    // 원본 노드와 패치 노드를 모두 원본 삼각형의 지배 joint로 역참조한다.
    const uint32_t n = uint32_t(triangles.size());
    std::vector<std::map<uint32_t, double>> anchors(parents.size());
    for (uint32_t t = 0; t < n; ++t)
    {
        const uint32_t joint = cache.Joint[t];
        if (joint == UINT32_MAX) continue;
        if (joint >= parents.size()) throw std::invalid_argument("anchor joint");
        const bool patched = triangles[t].Patch != UINT32_MAX;
        for (uint32_t side = 0; side < (patched ? 2u : 1u); ++side)
        {
            const uint32_t node = patched ? n + 2 * triangles[t].Patch + side : t;
            const uint32_t comp = graph.Comp.at(node);
            if (comp == UINT32_MAX) continue;
            if (comp >= r.Comps) throw std::invalid_argument("anchor component");
            anchors[joint][comp] += cache.Area[t];
        }
    }

    // 비교용 자식 anchor를 BFS로 찾고 없으면 legacyExcludedP에만 기록한다.
    std::vector<uint32_t> childJoints(cuts.size(), UINT32_MAX), blocked;
    for (size_t i = 0; i < cuts.size(); ++i)
    {
        if (cuts[i].Child < parents.size()) childJoints[i] = FindAnchor(cuts[i].Child, parents, anchors, {});
        if (childJoints[i] == UINT32_MAX) r.LegacyExcluded.push_back(cuts[i].Parent);
        else blocked.push_back(cuts[i].Child);
    }

    // 스켈레톤 루트에서 시작해 root anchor를 찾고 비면 P subtree 밖 BFS 첫 joint를 쓴다.
    uint32_t top = UINT32_MAX;
    for (uint32_t j = 0; j < parents.size() && top == UINT32_MAX; ++j)
        if (!anchors[j].empty()) top = j;
    if (top == UINT32_MAX) throw std::invalid_argument("anchor empty");
    for (size_t step = 0; parents[top] < parents.size(); ++step)
    {
        if (step > parents.size()) throw std::invalid_argument("anchor root cycle");
        top = parents[top];
    }
    r.RootJoint = FindAnchor(top, parents, anchors, blocked);
    if (r.RootJoint == UINT32_MAX) throw std::invalid_argument("root anchor unavailable");
    if (r.RootJoint != top) r.RootFallback = r.RootJoint;

    // root anchor 성분 중 면적이 가장 큰 성분이 A이고 같으면 낮은 번호를 쓴다.
    const auto& rootComps = anchors[r.RootJoint];
    double largest = -1;
    for (const auto& entry : rootComps)
        if (entry.second > largest)
        {
            r.A = entry.first;
            largest = entry.second;
        }

    // 원인 진단을 요청한 경우에만 root anchor 성분 목록을 보관한다.
    if (explain)
        for (const auto& entry : rootComps) r.RootAnchorComps.push_back(entry.first);

    // 옛 규칙: 자식 anchor 성분을 B로 모으되 root 성분과 겹치면 분리 안 됨, 같은 성분은 최상위 P가 가진다.
    std::map<uint32_t, uint32_t> legacyOwners;
    for (size_t i = 0; i < cuts.size(); ++i)
    {
        if (childJoints[i] == UINT32_MAX) continue;
        double inRoot = 0, total = 0;
        for (const auto& entry : anchors[childJoints[i]])
        {
            total += entry.second;
            if (rootComps.count(entry.first)) inRoot += entry.second;
        }
        if (inRoot > 0)
        {
            r.LegacyNotSeparated.push_back(cuts[i].Parent);
            r.LegacyShare.push_back(uint32_t(100.0 * inRoot / total + 0.5));
            continue;
        }
        for (const auto& entry : anchors[childJoints[i]])
        {
            auto owner = legacyOwners.find(entry.first);
            if (owner == legacyOwners.end() || Inside(owner->second, cuts[i].Parent, parents))
                legacyOwners[entry.first] = cuts[i].Parent;
        }
    }
    for (const auto& owner : legacyOwners) r.LegacyB.push_back({ owner.second, owner.first });
    std::sort(r.LegacyB.begin(), r.LegacyB.end());

    // 현재 규칙: P 교점을 감싼 loop의 자식 side 성분을 모으되 모든 root anchor 성분은 뺀다.
    std::map<uint32_t, uint32_t> owners;
    for (const auto& cut : cuts)
    {
        // 교점이 없거나 자식 side 번호가 잘못이면 감쌀 loop가 없는 것으로 본다.
        std::set<uint32_t> used;
        uint32_t enclosing = 0;
        for (const auto& loop : loops)
        {
            if (!cut.Valid || cut.ChildSide > 1 || !ContainsPoint(loop.second, cut.Point)) continue;
            ++enclosing;

            // 성분이 확정된 loop만 쓰며 양쪽이 같거나 자식 쪽에 root anchor가 있으면 후보에서 뺀다.
            const auto pair = graph.LoopComp.find(loop.first);
            if (explain)
                r.EnclosingLoops.push_back({ cut.Parent, loop.first,
                    pair == graph.LoopComp.end() ? UINT32_MAX : pair->second[cut.ChildSide],
                    pair == graph.LoopComp.end() ? UINT32_MAX : pair->second[1 - cut.ChildSide] });
            if (pair == graph.LoopComp.end() || graph.AmbiguousLoops.count(loop.first)
                || graph.UnresolvedLoops.count(loop.first)) continue;
            const uint32_t child = pair->second[cut.ChildSide], parent = pair->second[1 - cut.ChildSide];
            if (child == UINT32_MAX || parent == UINT32_MAX || child == parent || rootComps.count(child) || child >= r.Comps) continue;
            used.insert(child);
        }
        r.Enclosed.push_back({ cut.Parent, enclosing, uint32_t(used.size()) });
        if (used.empty())
        {
            r.NotSeparated.push_back(cut.Parent);
            continue;
        }

        // 한 성분이 여러 P의 자식 쪽이면 더 깊은(자손) P가 가진다.
        for (uint32_t comp : used)
        {
            auto owner = owners.find(comp);
            if (owner == owners.end() || (owner->second != cut.Parent && Inside(cut.Parent, owner->second, parents)))
                owners[comp] = cut.Parent;
        }
    }
    for (const auto& owner : owners) r.B.push_back({ owner.second, owner.first });
    std::sort(r.B.begin(), r.B.end());

    // B에도 A에도 속하지 않은 성분은 독립 조각이다.
    for (uint32_t c = 0; c < r.Comps; ++c)
        if (c != r.A && !owners.count(c)) r.Independent.push_back({ c, graph.CompSize[c] });
    return r;
}

// MAANCH 로그의 공통 필드를 만들고 독립 성분은 앞 32개만 나열한다.
std::string Format(const Result& r)
{
    // P 부모 노드 목록을 쉼표로 이어 붙인다.
    const auto list = [](const std::vector<uint32_t>& values)
    {
        std::string text;
        for (uint32_t v : values) text += (text.empty() ? "P" : ",P") + std::to_string(v);
        return text;
    };

    // (P, 성분) 쌍 목록을 문자열로 만든다.
    const auto pairs = [](const std::vector<std::pair<uint32_t, uint32_t>>& values)
    {
        std::string text;
        for (const auto& item : values) text += (text.empty() ? "P" : ",P") + std::to_string(item.first) + ":" + std::to_string(item.second);
        return text;
    };

    // 독립 성분은 번호와 크기를 앞 32개만 적는다.
    std::string independent;
    for (size_t i = 0; i < r.Independent.size() && i < 32; ++i)
        independent += (independent.empty() ? "" : ",") + std::to_string(r.Independent[i].first) + ":" + std::to_string(r.Independent[i].second);

    // P마다 교점을 감싼 loop 수와 쓴 성분 수를 적는다.
    std::string enclosed;
    for (const auto& e : r.Enclosed)
        enclosed += (enclosed.empty() ? "P" : ",P") + std::to_string(e[0]) + ":" + std::to_string(e[1]) + "/" + std::to_string(e[2]);

    // 옛 규칙의 분리 안 됨은 root 성분에 있는 자식 anchor 비율(%)을 덧붙인다.
    std::string legacyNot;
    for (size_t i = 0; i < r.LegacyNotSeparated.size(); ++i)
        legacyNot += (legacyNot.empty() ? "P" : ",P") + std::to_string(r.LegacyNotSeparated[i]) + ":" + std::to_string(r.LegacyShare[i]) + "%";

    // 공통 필드를 한 줄로 합친다.
    return "comps=" + std::to_string(r.Comps) + " A=" + std::to_string(r.A) + " B=[" + pairs(r.B) + "] indep=["
        + independent + "] indepCount=" + std::to_string(r.Independent.size()) + " notSeparated=["
        + list(r.NotSeparated) + "] enclosed=[" + enclosed + "] legacyB=[" + pairs(r.LegacyB)
        + "] legacyNotSeparated=[" + legacyNot + "] legacyExcludedP=[" + list(r.LegacyExcluded) + "] rootFallback="
        + (r.RootFallback == UINT32_MAX ? std::string("-") : std::to_string(r.RootFallback));
}
}

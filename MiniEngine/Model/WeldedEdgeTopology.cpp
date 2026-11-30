#include "WeldedEdgeTopology.h"
#include <algorithm>
#include <cstring>
#include <map>
#include <stdexcept>

// 정점 순서대로 용접 번호를 부여하고 canonical 간선별 incident를 모아 이웃 표를 만든다.
// 반환 데이터와 동시 생존 임시 저장소를 포함한 최대 메모리 사용량을 추정한다.
WeldedEdgeTopology BuildWeldedEdgeTopology(
    const std::vector<std::vector<std::array<float, 3>>>& restPositions,
    const std::vector<std::vector<uint32_t>>& indices)
{
    // section 형식과 슬롯 번호 범위를 먼저 검사한다.
    if (restPositions.size() != indices.size()) throw std::invalid_argument("weld sections");
    WeldedEdgeTopology result;
    size_t total = 0;
    for (const auto& section : indices)
    {
        if (section.size() % 3) throw std::invalid_argument("weld triangles");
        result.SectionFirstTriangle.push_back(uint32_t(total / 3));
        if (section.size() > size_t(WeldedEdgeTopology::NonManifold) - total)
            throw std::length_error("weld triangle slots");
        total += section.size();
    }
    result.SectionFirstTriangle.push_back(uint32_t(total / 3));
    result.Neighbors.assign(total, WeldedEdgeTopology::Boundary);

    // 부호 있는 영을 정규화하고 비유한 정점을 세되 용접 표에는 넣지 않는다.
    std::map<std::array<uint32_t, 3>, uint32_t> vertices;
    for (const auto& section : restPositions)
    {
        result.WeldIds.emplace_back();
        for (const auto& position : section)
        {
            std::array<uint32_t, 3> key = {};
            bool finite = true;
            for (uint32_t axis = 0; axis < 3; ++axis)
            {
                std::memcpy(&key[axis], &position[axis], sizeof(float));
                finite = finite && (key[axis] & 0x7f800000u) != 0x7f800000u;
                if ((key[axis] & 0x7fffffffu) == 0) key[axis] = 0;
            }
            uint32_t id = WeldedEdgeTopology::Boundary;
            if (finite)
            {
                if (vertices.size() >= WeldedEdgeTopology::NonManifold)
                    throw std::length_error("weld vertices");
                id = vertices.emplace(key, uint32_t(vertices.size())).first->second;
            }
            else ++result.NonFiniteVertices;
            result.WeldIds.back().push_back(id);
        }
    }
    result.WeldVerts = uint32_t(vertices.size());

    // 유효 삼각형의 간선을 모으고 길이 0인 간선 발생 횟수를 별도로 센다.
    std::map<std::array<uint32_t, 2>, std::vector<uint32_t>> edges;
    for (size_t s = 0; s < indices.size(); ++s)
    {
        for (size_t t = 0; t < indices[s].size(); t += 3)
        {
            std::array<uint32_t, 3> ids;
            for (uint32_t k = 0; k < 3; ++k)
                ids[k] = result.WeldIds[s].at(indices[s][t + k]);
            if (std::find(ids.begin(), ids.end(), WeldedEdgeTopology::Boundary) != ids.end()) continue;
            for (uint32_t k = 0; k < 3; ++k)
            {
                uint32_t a = ids[k], b = ids[(k + 1) % 3];
                if (a == b)
                {
                    ++result.DegenerateEdges;
                    continue;
                }
                if (a > b) std::swap(a, b);
                edges[{ a, b }].push_back(result.SectionFirstTriangle[s] * 3 + uint32_t(t) + k);
            }
        }
    }

    // 같은 삼각형의 반복 간선은 한 incident로 세고 비다양체 예외를 보존한다.
    size_t maxTriangleCapacity = 0;
    for (const auto& entry : edges)
    {
        std::vector<uint32_t> triangles;
        for (uint32_t slot : entry.second)
            if (triangles.empty() || triangles.back() != slot / 3) triangles.push_back(slot / 3);
        maxTriangleCapacity = std::max(maxTriangleCapacity, triangles.capacity());
        if (triangles.size() == 1) ++result.BoundaryEdges;
        if (triangles.size() > 2)
        {
            ++result.NonManifoldEdges;
            for (uint32_t slot : entry.second)
                result.ExceptionSlots.push_back({ slot, uint32_t(result.Exceptions.size()) });
            result.Exceptions.push_back({ entry.first, triangles });
        }
        for (uint32_t slot : entry.second)
        {
            if (triangles.size() > 2) result.Neighbors[slot] = WeldedEdgeTopology::NonManifold;
            else if (triangles.size() == 2)
                result.Neighbors[slot] = triangles[triangles[0] == slot / 3 ? 1 : 0];
        }
    }
    std::sort(result.ExceptionSlots.begin(), result.ExceptionSlots.end());

    // 반환 객체와 보유 벡터 capacity를 합산하며 기존 보유량 지표의 의미를 유지한다.
    result.RetainedBytes = sizeof(result) + sizeof(uint32_t) *
        (result.SectionFirstTriangle.capacity() + result.Neighbors.capacity()) +
        sizeof(std::vector<uint32_t>) * result.WeldIds.capacity() +
        sizeof(WeldedEdgeException) * result.Exceptions.capacity() +
        sizeof(std::array<uint32_t, 2>) * result.ExceptionSlots.capacity();
    for (const auto& section : result.WeldIds) result.RetainedBytes += sizeof(uint32_t) * section.capacity();
    for (const auto& edge : result.Exceptions) result.RetainedBytes += sizeof(uint32_t) * edge.Triangles.capacity();

    // 두 map의 노드와 sentinel, 간선 슬롯 벡터 및 가장 큰 작업 벡터가 함께 생존한다고 추정한다.
    const size_t nodeLinks = 3 * sizeof(void*) + sizeof(size_t);
    size_t temporaryBytes = sizeof(vertices) + sizeof(edges) + sizeof(std::vector<uint32_t>) +
        (vertices.size() + 1) * (sizeof(decltype(vertices)::value_type) + nodeLinks) +
        (edges.size() + 1) * (sizeof(decltype(edges)::value_type) + nodeLinks) +
        maxTriangleCapacity * sizeof(uint32_t);
    size_t allocations = vertices.size() + edges.size() + 2 + (maxTriangleCapacity != 0);
    size_t largestVectorBytes = std::max({
        result.SectionFirstTriangle.capacity() * sizeof(uint32_t),
        result.Neighbors.capacity() * sizeof(uint32_t),
        result.WeldIds.capacity() * sizeof(std::vector<uint32_t>),
        result.Exceptions.capacity() * sizeof(WeldedEdgeException),
        result.ExceptionSlots.capacity() * sizeof(std::array<uint32_t, 2>),
        maxTriangleCapacity * sizeof(uint32_t) });
    allocations += (result.SectionFirstTriangle.capacity() != 0) + (result.Neighbors.capacity() != 0) +
        (result.WeldIds.capacity() != 0) + (result.Exceptions.capacity() != 0) +
        (result.ExceptionSlots.capacity() != 0);
    for (const auto& entry : edges)
    {
        temporaryBytes += entry.second.capacity() * sizeof(uint32_t);
        allocations += entry.second.capacity() != 0;
        largestVectorBytes = std::max(largestVectorBytes, entry.second.capacity() * sizeof(uint32_t));
    }
    for (const auto& section : result.WeldIds)
    {
        allocations += section.capacity() != 0;
        largestVectorBytes = std::max(largestVectorBytes, section.capacity() * sizeof(uint32_t));
    }
    for (const auto& edge : result.Exceptions)
    {
        allocations += edge.Triangles.capacity() != 0;
        largestVectorBytes = std::max(largestVectorBytes, edge.Triangles.capacity() * sizeof(uint32_t));
    }

    // 할당당 관리 비용과 한 번의 벡터 재할당 겹침을 더해 최대 추정치를 반환한다.
    result.PeakBytesEstimate = result.RetainedBytes + temporaryBytes +
        (allocations + 1) * 2 * sizeof(size_t) + largestVectorBytes;
    return result;
}

// 비다양체 슬롯은 희소 표에서 찾아 모든 incident 삼각형을 열거한다.
std::vector<uint32_t> EnumerateWeldedTriangleNeighbors(const WeldedEdgeTopology& topology, uint32_t triangle)
{
    // 범위를 검사한 뒤 세 간선의 일반 이웃과 예외 이웃을 모은다.
    if (triangle >= topology.Neighbors.size() / 3) throw std::out_of_range("weld triangle");
    std::vector<uint32_t> neighbors;
    for (uint32_t k = 0; k < 3; ++k)
    {
        const uint32_t slot = triangle * 3 + k, neighbor = topology.Neighbors[slot];
        if (neighbor == WeldedEdgeTopology::Boundary) continue;
        if (neighbor != WeldedEdgeTopology::NonManifold) neighbors.push_back(neighbor);
        else
        {
            const auto found = std::lower_bound(topology.ExceptionSlots.begin(), topology.ExceptionSlots.end(),
                std::array<uint32_t, 2>{ slot, 0 });
            const auto& incidents = topology.Exceptions.at(found->at(1)).Triangles;
            neighbors.insert(neighbors.end(), incidents.begin(), incidents.end());
        }
    }

    // BFS에서 같은 이웃을 중복 방문하지 않도록 자기 자신과 중복을 제거한다.
    std::sort(neighbors.begin(), neighbors.end());
    neighbors.erase(std::unique(neighbors.begin(), neighbors.end()), neighbors.end());
    neighbors.erase(std::remove(neighbors.begin(), neighbors.end(), triangle), neighbors.end());
    return neighbors;
}

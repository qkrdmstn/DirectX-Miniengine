#include "CrossingComponents.h"
#include <algorithm>
#include <cmath>

namespace CrossingComponents
{
// epsilon 경계까지 평면 위 거리로 접는다.
static float SnapDistance(float distance)
{
    // 셰이더와 같은 포함 비교를 적용한다.
    return std::abs(distance) <= 1e-5f ? 0.0f : distance;
}

// 비유한 입력을 거절하고 면적과 거리 부호로 교차 종류를 분류한다.
TriangleClass ClassifyCrossingTriangle(float d0, float d1, float d2, float squaredArea)
{
    // 스냅이나 퇴화 판정보다 먼저 비유한 입력을 거절한다.
    if (!std::isfinite(d0) || !std::isfinite(d1) || !std::isfinite(d2) || !std::isfinite(squaredArea))
        return TriangleClass::Invalid;

    // 퇴화 삼각형은 부호와 무관하게 제외한다.
    if (squaredArea <= 1e-24f) return TriangleClass::Degenerate;
    const float d[] = { SnapDistance(d0), SnapDistance(d1), SnapDistance(d2) };
    uint32_t positive = 0, negative = 0, zero = 0;
    for (float value : d)
    {
        positive += value > 0;
        negative += value < 0;
        zero += value == 0;
    }

    // 양쪽 부호를 먼저 확인하여 평면 위 꼭짓점 교차도 포함한다.
    if (positive && negative) return TriangleClass::StrictSplit;
    if (zero == 3) return TriangleClass::Coplanar;
    if (zero == 2) return positive ? TriangleClass::OnPlanePositive : TriangleClass::OnPlaneNegative;
    return zero == 1 ? TriangleClass::VertexTouch : TriangleClass::OneSide;
}

// 공유 변의 방향에 상관없이 동일한 float 산술 순서로 교점을 만든다.
static Position IntersectEdge(Position a, Position b, float da, float db)
{
    // std::array 비교는 위치 성분의 사전식 순서를 따른다.
    if (b < a)
    {
        std::swap(a, b);
        std::swap(da, db);
    }
    const float t = da / (da - db);
    Position result;
    for (size_t k = 0; k < 3; ++k) result[k] = a[k] + (b[k] - a[k]) * t;
    return result;
}

// 기하 선분을 보존하고 ClipTrianglesCS의 투영 길이로 GPU 출력 여부를 구분한다.
CrossingSegment BuildCrossingSegment(const std::array<Position, 3>& p, std::array<float, 3> d,
    const std::array<float, 4>& projectU, const std::array<float, 4>& projectV)
{
    // 비유한 위치와 거리는 면적 계산이나 교점 보간 전에 거절한다.
    CrossingSegment result;
    result.Class = TriangleClass::Invalid;
    for (const auto& position : p)
        for (float value : position)
            if (!std::isfinite(value)) return result;
    for (float value : d)
        if (!std::isfinite(value)) return result;
    for (size_t k = 0; k < 4; ++k)
        if (!std::isfinite(projectU[k]) || !std::isfinite(projectV[k])) return result;

    // 외적의 제곱 길이로 퇴화와 계산 중 발생한 비유한 면적을 판정한다.
    Position a;
    Position b;
    Position area;
    for (size_t k = 0; k < 3; ++k)
    {
        a[k] = p[1][k] - p[0][k];
        b[k] = p[2][k] - p[0][k];
    }
    for (size_t k = 0; k < 3; ++k)
        area[k] = a[(k + 1) % 3] * b[(k + 2) % 3] - a[(k + 2) % 3] * b[(k + 1) % 3];
    result.Class = ClassifyCrossingTriangle(d[0], d[1], d[2], area[0] * area[0] + area[1] * area[1] + area[2] * area[2]);
    if (!IsCrossing(result.Class)) return result;
    for (float& value : d) value = SnapDistance(value);

    // 엄격 교차는 양수 영역으로 들어가는 변과 나오는 변을 따로 기록한다.
    for (size_t e = 0; e < 3; ++e)
    {
        const size_t n = (e + 1) % 3;
        if (result.Class == TriangleClass::StrictSplit)
        {
            if (d[e] <= 0 && d[n] > 0) result.Enter = IntersectEdge(p[e], p[n], d[e], d[n]);
            if (d[e] > 0 && d[n] <= 0) result.Exit = IntersectEdge(p[e], p[n], d[e], d[n]);
        }
        else if (d[e] == 0 && d[n] == 0)
        {
            result.Enter = p[n];
            result.Exit = p[e];
        }
    }

    // 끝점을 각각 동차 좌표로 투영한 뒤 차이를 구해 셰이더의 길이 비교를 따른다.
    PlanePoint delta;
    for (size_t k = 0; k < 3; ++k)
        if (!std::isfinite(result.Enter[k]) || !std::isfinite(result.Exit[k]))
        {
            result.Class = TriangleClass::Invalid;
            return result;
        }
    for (size_t axis = 0; axis < 2; ++axis)
    {
        const auto& projection = axis == 0 ? projectU : projectV;
        const float enter = projection[0] * result.Enter[0] + projection[1] * result.Enter[1] +
            projection[2] * result.Enter[2] + projection[3];
        const float exit = projection[0] * result.Exit[0] + projection[1] * result.Exit[1] +
            projection[2] * result.Exit[2] + projection[3];
        delta[axis] = enter - exit;
    }
    const float length = std::sqrt(delta[0] * delta[0] + delta[1] * delta[1]);
    if (!std::isfinite(length))
    {
        result.Class = TriangleClass::Invalid;
        return result;
    }
    result.GpuEmitted = length > 1e-5f;
    return result;
}

// 선분을 갖는 세 종류만 성분 후보로 취급한다.
bool IsCrossing(TriangleClass classification)
{
    // kind 4도 성분에는 포함하고 경계 소유권만 별도로 처리한다.
    return classification == TriangleClass::StrictSplit || classification == TriangleClass::OnPlanePositive || classification == TriangleClass::OnPlaneNegative;
}

// 같은 변에 양쪽 삼각형이 하나씩 있는 경우 양수 쪽만 경계를 소유한다.
bool IsBoundaryOwner(TriangleClass classification, uint32_t positiveEdges, uint32_t negativeEdges)
{
    // 엄격 교차 선분은 짝 검사 없이 유지한다.
    return classification == TriangleClass::StrictSplit || (classification == TriangleClass::OnPlanePositive && positiveEdges == 1 && negativeEdges == 1);
}

// 같은 변 후보에서 실제 출력된 kind 2와 4만 세어 경계 소유권을 판정한다.
bool IsBoundaryOwner(const CrossingSegment& segment, const std::vector<CrossingSegment>& sameEdgeSegments)
{
    // Resolve가 읽는 Ring에는 출력된 선분만 있으므로 생략된 후보는 제외한다.
    if (!segment.GpuEmitted) return false;
    uint32_t positive = 0;
    uint32_t negative = 0;
    for (const auto& candidate : sameEdgeSegments)
    {
        if (!candidate.GpuEmitted) continue;
        positive += candidate.Class == TriangleClass::OnPlanePositive;
        negative += candidate.Class == TriangleClass::OnPlaneNegative;
    }
    return IsBoundaryOwner(segment.Class, positive, negative);
}

// 두 축의 slab 구간을 선분 매개변수 구간과 교차시킨다.
bool SegmentOverlapsRect(PlanePoint p0, PlanePoint p1, float halfW, float halfH, float eps)
{
    // 평행 축은 위치만 검사하고 나머지는 닫힌 구간을 축소한다.
    const float half[] = { halfW + eps, halfH + eps };
    float lo = 0, hi = 1;
    for (size_t k = 0; k < 2; ++k)
    {
        if (!std::isfinite(p0[k]) || !std::isfinite(p1[k]) || !std::isfinite(half[k]) || half[k] < 0) return false;
        const float delta = p1[k] - p0[k];
        if (delta == 0) { if (std::abs(p0[k]) > half[k]) return false; }
        else
        {
            const float a = (-half[k] - p0[k]) / delta, b = (half[k] - p0[k]) / delta;
            lo = std::max(lo, std::min(a, b));
            hi = std::min(hi, std::max(a, b));
            if (lo > hi) return false;
        }
    }
    return true;
}

// 끝점 각각의 영길이 선분을 검사하여 포함 규칙을 공유한다.
bool BothEndpointsInsideRect(PlanePoint p0, PlanePoint p1, float halfW, float halfH, float eps)
{
    // 양 끝점 모두 확장 사각형 안에 있어야 한다.
    return SegmentOverlapsRect(p0, p0, halfW, halfH, eps) && SegmentOverlapsRect(p1, p1, halfW, halfH, eps);
}

// Mode 8의 정점 선택과 Mode 0의 삼각형 OR 및 제거 비트를 재현한다.
std::vector<uint8_t> BuildWeightSelectedTriangles(const std::vector<SkinVertex>& vertices,
    const std::vector<std::array<uint32_t, 3>>& triangles, uint32_t paletteSize,
    const std::vector<uint32_t>& mask, const std::vector<uint32_t>& state)
{
    // 유효 팔레트 인덱스의 양수 영향 중 하나라도 선택되면 정점을 선택한다.
    std::vector<uint8_t> selected(vertices.size(), 0), result(triangles.size(), 0);
    for (size_t v = 0; v < vertices.size(); ++v)
        for (size_t k = 0; k < 4; ++k)
        {
            const uint32_t joint = vertices[v].Joints[k];
            if (vertices[v].Weights[k] > 0 && joint < paletteSize && joint < mask.size() && mask[joint] != 0) selected[v] = 1;
        }

    // 제거된 삼각형과 불완전한 state 입력은 선택하지 않는다.
    for (size_t t = 0; t < triangles.size(); ++t)
    {
        if (!state.empty() && (t >= state.size() || (state[t] & 0x80000000u))) continue;
        const auto& tri = triangles[t];
        if (tri[0] >= vertices.size() || tri[1] >= vertices.size() || tri[2] >= vertices.size()) continue;
        result[t] = selected[tri[0]] || selected[tri[1]] || selected[tri[2]];
    }
    return result;
}

// 사용 가능한 교차 삼각형만 용접 변 이웃을 따라 BFS로 묶는다.
std::vector<Component> BuildCrossingComponents(const WeldedEdgeTopology& topology, const std::vector<TriangleInput>& triangles, uint32_t* invalidTriangles)
{
    // 전역 번호 오름차순으로 시작하여 성분 순서를 고정한다.
    const size_t count = std::min(triangles.size(), topology.Neighbors.size() / 3);
    if (invalidTriangles)
    {
        *invalidTriangles = 0;
        for (size_t t = 0; t < count; ++t)
            *invalidTriangles += triangles[t].Class == TriangleClass::Invalid;
    }

    // Invalid는 IsCrossing에서 제외하며 GPU 출력 여부는 방문 조건에 쓰지 않는다.
    std::vector<uint8_t> visited(count, 0);
    std::vector<Component> result;
    for (size_t seed = 0; seed < count; ++seed)
    {
        const auto& input = triangles[seed];
        if (visited[seed] || !input.Available || (input.State & 0x80000000u) || !IsCrossing(input.Class)) continue;
        Component component;
        component.Triangles.push_back(uint32_t(seed));
        visited[seed] = 1;

        // 비다양체 incident도 공개 열거 API로 방문하며 중복은 방문 비트로 막는다.
        for (size_t head = 0; head < component.Triangles.size(); ++head)
        {
            const uint32_t t = component.Triangles[head];
            const auto& tri = triangles[t];
            ++component.TriangleCount;
            component.EmittedSegments += tri.GpuEmitted;
            component.AnyInRect |= tri.InRect;
            component.AnyWeightOverlap |= tri.WeightSelected;
            component.AddTris += !tri.WeightSelected;
            for (uint32_t neighbor : EnumerateWeldedTriangleNeighbors(topology, t))
            {
                if (neighbor >= count || visited[neighbor]) continue;
                const auto& next = triangles[neighbor];
                if (!next.Available || (next.State & 0x80000000u) || !IsCrossing(next.Class)) continue;
                visited[neighbor] = 1;
                component.Triangles.push_back(neighbor);
            }
        }
        component.Selected = component.AnyInRect || component.AnyWeightOverlap;
        result.push_back(component);
    }
    return result;
}
}

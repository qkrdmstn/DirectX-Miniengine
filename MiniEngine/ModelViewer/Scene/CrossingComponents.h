#pragma once
#include "../../Model/WeldedEdgeTopology.h"
#include <array>
#include <cstdint>
#include <vector>

namespace CrossingComponents
{
using Position = std::array<float, 3>;
using PlanePoint = std::array<float, 2>; // 평면 공간 XZ
enum class TriangleClass : uint32_t
{
    OneSide = 0, StrictSplit = 1, OnPlanePositive = 2, OnPlaneNegative = 4,
    VertexTouch = 8, Coplanar = 16, Degenerate = 32, Invalid = 64
};
struct CrossingSegment
{
    TriangleClass Class = TriangleClass::OneSide;
    Position Enter = {}, Exit = {};
    bool GpuEmitted = false;
};
struct SkinVertex
{
    std::array<uint32_t, 4> Joints = {};
    std::array<float, 4> Weights = {};
};
struct TriangleInput
{
    TriangleClass Class = TriangleClass::OneSide;
    bool Available = true, InRect = false, WeightSelected = false;
    uint32_t State = 0;
    bool GpuEmitted = false; // InRect는 출력 여부와 무관한 기하 선분 판정
};
struct Component
{
    std::vector<uint32_t> Triangles; // topology 전역 번호, BFS 순서
    uint32_t TriangleCount = 0, AddTris = 0;
    uint32_t EmittedSegments = 0;
    bool AnyInRect = false, AnyWeightOverlap = false, Selected = false;
};

// 거리만 분류할 때는 기본 면적을 쓰고 실제 기하 판정에는 외적의 제곱 길이를 전달한다.
TriangleClass ClassifyCrossingTriangle(float d0, float d1, float d2, float squaredArea = 1.0f);
// 기하 선분을 보존하고 동차 좌표 투영 길이로 GPU 출력 여부를 기록한다.
CrossingSegment BuildCrossingSegment(const std::array<Position, 3>& positions, std::array<float, 3> distances,
    const std::array<float, 4>& projectU = { 1, 0, 0, 0 },
    const std::array<float, 4>& projectV = { 0, 0, 1, 0 });
// 엄격 교차와 평면 위 변만 교차 성분 후보로 판정한다.
bool IsCrossing(TriangleClass classification);
// 출력된 같은 선분의 kind 개수를 받아 BoundaryKeysCS의 단일 양쪽 소유 규칙을 적용한다.
bool IsBoundaryOwner(TriangleClass classification, uint32_t positiveEdges, uint32_t negativeEdges);
// 같은 변 후보 중 GPU가 출력한 선분만 세어 Resolve 소유권을 판정한다.
bool IsBoundaryOwner(const CrossingSegment& segment, const std::vector<CrossingSegment>& sameEdgeSegments);
// epsilon으로 확장한 닫힌 사각형과 선분 구간의 겹침을 판정한다.
bool SegmentOverlapsRect(PlanePoint p0, PlanePoint p1, float halfW, float halfH, float eps);
// BoundaryKeysCS Phase 1 진단용으로 두 끝점이 모두 사각형 안인지 판정한다.
bool BothEndpointsInsideRect(PlanePoint p0, PlanePoint p1, float halfW, float halfH, float eps);
// 한 section의 팔레트 mask와 정점 영향 OR로 삼각형을 선택하며 빈 state는 제거 없음이다.
std::vector<uint8_t> BuildWeightSelectedTriangles(const std::vector<SkinVertex>& vertices,
    const std::vector<std::array<uint32_t, 3>>& triangles, uint32_t paletteSize,
    const std::vector<uint32_t>& mask, const std::vector<uint32_t>& state = {});
// 전역 삼각형 순서로 성분을 만들고 Invalid 입력 수를 별도 집계한다.
std::vector<Component> BuildCrossingComponents(const WeldedEdgeTopology& topology,
    const std::vector<TriangleInput>& triangles, uint32_t* invalidTriangles = nullptr);
}

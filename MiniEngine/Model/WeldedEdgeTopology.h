#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

struct WeldedEdgeException
{
    std::array<uint32_t, 2> WeldIds;
    std::vector<uint32_t> Triangles;
};

struct WeldedEdgeTopology
{
    struct DrawRange
    {
        uint32_t SourceMesh, SkinSection, DrawId;
        uint32_t LocalFirstTriangle, TriangleCount; // section 내부 번호; State 번호와는 별개
    };
    std::vector<uint32_t> SectionSourceMesh; // skin section -> 원본 Model mesh 번호
    std::vector<DrawRange> DrawRanges; // 원본 mesh/draw 순서
    bool Valid = false; // 로더의 draw/section 대조까지 통과해야 사용 가능
    static constexpr uint32_t Boundary = UINT32_MAX;
    static constexpr uint32_t NonManifold = UINT32_MAX - 1;
    std::vector<uint32_t> SectionFirstTriangle; // 마지막 원소는 전체 삼각형 수
    std::vector<std::vector<uint32_t>> WeldIds; // 비유한 정점은 Boundary
    std::vector<uint32_t> Neighbors; // tri * 3 + edge; edge는 (i, (i+1)%3)
    std::vector<WeldedEdgeException> Exceptions;
    std::vector<std::array<uint32_t, 2>> ExceptionSlots; // 정렬된 (slot, exception) 희소 표
    uint32_t BoundaryEdges = 0, DegenerateEdges = 0, NonManifoldEdges = 0, WeldVerts = 0;
    uint64_t NonFiniteVertices = 0;
    size_t RetainedBytes = 0; // 객체와 보유 vector capacity; allocator 부가 비용 제외
    // 반환 데이터와 동시 생존 임시 저장소의 최대 사용량 추정이며 입력 메모리는 제외한다.
    // map 노드는 값 + 포인터 3개 + size_t, 할당당 관리 비용은 size_t 2개로 근사한다.
    // 벡터 재할당 겹침은 가장 큰 capacity 한 개로 여유를 잡으며 allocator 정렬·캐시는 근사하지 않는다.
    size_t PeakBytesEstimate = 0;
};

// 공통 모델 공간 rest 위치의 정확한 비트로 용접한다. 비유한 정점을 쓰는 삼각형은 연결에서 제외한다.
// section 수·인덱스·삼각형 목록 오류와 번호 범위 초과는 예외로 거절한다.
WeldedEdgeTopology BuildWeldedEdgeTopology(
    const std::vector<std::vector<std::array<float, 3>>>& restPositions,
    const std::vector<std::vector<uint32_t>>& indices);

// 경계와 자기 자신을 제외하고 비다양체 incident까지 중복 없는 이웃을 번호순으로 반환한다.
std::vector<uint32_t> EnumerateWeldedTriangleNeighbors(const WeldedEdgeTopology& topology, uint32_t triangle);

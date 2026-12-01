#pragma once
#include <cstdint>
#include <vector>

// joint 번호는 물리 body에 대응하며 constraint 번호는 입력 배열의 index다.
namespace Viewer
{
    struct BoundaryConstraint
    {
        uint32_t Parent;
        uint32_t Child;
        bool Broken = false;
    };
    struct BoundaryCut
    {
        uint32_t Incoming;
        uint32_t Child;
    };
    struct BoundaryBreak
    {
        uint32_t Remove;
        // 기존 PrepareBreak와 같은 constraint 순서 BFS다.
        std::vector<uint32_t> Enable;
        std::vector<uint32_t> Bodies;
    };
    enum class BoundaryBreakFailure
    {
        None,
        InvalidInput,
        AlreadyBroken,
        DuplicateRemove,
        RemoveEnableOverlap,
        DuplicateEnable,
        DuplicateBody,
        ExternalPin,
        InvalidTopology
    };
    struct BoundaryBreakResult
    {
        BoundaryBreakFailure Failure = BoundaryBreakFailure::None;
        std::vector<BoundaryBreak> Plans; // 실패하면 항상 비어 있다.
    };
    // 다른 P의 incoming과 끊긴 경계에서 멈추는 배치 계획을 상태 변경 없이 만든다.
    // Parents의 root는 UINT32_MAX이며 계획 순서는 cuts 순서, 빈 배치는 InvalidInput이다.
    BoundaryBreakResult BuildBoundaryBreakPlan(const std::vector<uint32_t>& parents,
        const std::vector<BoundaryConstraint>& constraints, const std::vector<BoundaryCut>& cuts);
}

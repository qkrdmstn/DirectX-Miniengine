#include "BoundaryBreakPlan.h"
#include <utility>

namespace Viewer
{
    // 전체 검증이 끝난 계획만 반환하며 실패하면 사유와 빈 배열을 돌려준다.
    BoundaryBreakResult BuildBoundaryBreakPlan(const std::vector<uint32_t>& parents,
        const std::vector<BoundaryConstraint>& constraints, const std::vector<BoundaryCut>& cuts)
    {
        // 빈 입력을 먼저 거절한다.
        using Failure = BoundaryBreakFailure;
        if (parents.empty() || cuts.empty()) return { Failure::InvalidInput, {} };

        // 잘못된 부모 index와 순환을 거절한다.
        for (uint32_t node = 0; node < parents.size(); ++node)
        {
            uint32_t current = node;
            size_t depth = 0;
            while (current != UINT32_MAX)
            {
                if (current >= parents.size() || ++depth > parents.size())
                    return { Failure::InvalidTopology, {} };
                current = parents[current];
            }
        }

        // constraint 간선의 범위와 자기 연결을 검증한다.
        for (const auto& edge : constraints)
            if (edge.Parent >= parents.size() || edge.Child >= parents.size() || edge.Parent == edge.Child)
                return { Failure::InvalidInput, {} };

        // 배치 전체 Remove를 먼저 고정하여 요청 순서와 무관한 경계를 만든다.
        std::vector<bool> removed(constraints.size(), false);
        for (const auto& cut : cuts)
        {
            if (cut.Incoming >= constraints.size() || cut.Child >= parents.size())
                return { Failure::InvalidInput, {} };
            const auto& edge = constraints[cut.Incoming];
            if (edge.Child != cut.Child || parents[cut.Child] != edge.Parent)
                return { Failure::InvalidInput, {} };
            if (removed[cut.Incoming]) return { Failure::DuplicateRemove, {} };
            removed[cut.Incoming] = true;
        }
        for (const auto& cut : cuts)
            if (constraints[cut.Incoming].Broken) return { Failure::AlreadyBroken, {} };

        // 계획 배열과 body·Enable 배정 표를 초기화한다.
        std::vector<BoundaryBreak> plans;
        std::vector<bool> assigned(parents.size(), false);
        std::vector<bool> enabled(constraints.size(), false);
        for (const auto& cut : cuts)
        {
            // 요청의 첫 body가 다른 계획에 이미 속했는지 확인한다.
            BoundaryBreak plan{ cut.Incoming, {}, { cut.Child } };
            if (assigned[cut.Child]) return { Failure::DuplicateBody, {} };
            assigned[cut.Child] = true;

            // 기존 BFS 순서를 유지하되 다른 요청의 Remove 경계는 Enable에도 넣지 않는다.
            for (size_t i = 0; i < plan.Bodies.size(); ++i)
            {
                for (uint32_t j = 0; j < constraints.size(); ++j)
                {
                    const auto& edge = constraints[j];
                    if (edge.Broken || removed[j] || edge.Parent != plan.Bodies[i] ||
                        parents[edge.Child] != edge.Parent) continue;
                    if (assigned[edge.Child]) return { Failure::DuplicateBody, {} };
                    assigned[edge.Child] = true;
                    plan.Bodies.push_back(edge.Child);
                    plan.Enable.push_back(j);
                }
            }

            // 도달 불가 방어 검사: BFS가 removed[]를 건너뛰고 assigned[]로 body 중복을 막아 구조상 생기지 않는다.
            for (uint32_t edge : plan.Enable)
            {
                if (removed[edge]) return { Failure::RemoveEnableOverlap, {} };
                if (enabled[edge]) return { Failure::DuplicateEnable, {} };
                enabled[edge] = true;
            }
            plans.push_back(std::move(plan));
        }

        // 같은 배치의 Remove만 pin 검사에서 제외하고 진짜 외부 연결은 거절한다.
        for (const auto& plan : plans)
        {
            std::vector<bool> inside(parents.size(), false);
            for (uint32_t body : plan.Bodies) inside[body] = true;
            for (uint32_t j = 0; j < constraints.size(); ++j)
            {
                const auto& edge = constraints[j];
                if (edge.Broken || removed[j]) continue;
                if (inside[edge.Parent] != inside[edge.Child]) return { Failure::ExternalPin, {} };
                if (inside[edge.Parent] && parents[edge.Child] != edge.Parent)
                    return { Failure::InvalidTopology, {} };
            }
        }

        // 모든 P가 통과한 경우에만 호출자가 사용할 계획을 게시한다.
        return { Failure::None, std::move(plans) };
    }
}

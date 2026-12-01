// VS Developer PowerShell, 저장소 루트에서 실행한다. 산출물은 TEMP에만 둔다.
// $out = Join-Path $env:TEMP 'BoundaryBreakTests'; New-Item -ItemType Directory -Force $out | Out-Null
// cl /nologo /std:c++17 /EHsc /W4 /utf-8 /Od /MDd /Fo:"$out/" /Fe:"$out/BoundaryBreakTests.exe" MiniEngine/ModelViewer/Scene/tests/BoundaryBreakTests.cpp MiniEngine/ModelViewer/Scene/BoundaryBreakPlan.cpp
// & "$out/BoundaryBreakTests.exe"
// Release는 /Od /MDd 대신 /O2 /MD /DNDEBUG를 사용한다.
#include "../BoundaryBreakPlan.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
using namespace Viewer;
static int Passed = 0;

// 조건이 실패하면 즉시 종료하고 성공한 검사 수를 누적한다.
static void Check(bool condition, const char* name)
{
    // Release에서도 검사를 생략하지 않는다.
    if (!condition) { std::printf("FAIL: %s\n", name); std::exit(1); }
    ++Passed;
}

// 성공한 배치의 Remove/Enable 분리와 body 단일 배정을 독립적으로 확인한다.
static void CheckPartition(const BoundaryBreakResult& result)
{
    // 계획마다 body가 한 번만 나오고 모든 Remove가 모든 Enable 밖에 있어야 한다.
    Check(result.Failure == BoundaryBreakFailure::None, "plan succeeds");
    std::vector<uint32_t> bodies;
    for (const auto& plan : result.Plans)
    {
        for (uint32_t body : plan.Bodies)
        {
            Check(std::find(bodies.begin(), bodies.end(), body) == bodies.end(), "body assigned once");
            bodies.push_back(body);
        }
        for (const auto& other : result.Plans)
            Check(std::find(plan.Enable.begin(), plan.Enable.end(), other.Remove) == plan.Enable.end(),
                "Remove intersection Enable empty");
    }
}

// 중첩 경계와 기존 단일·형제 결과, 실패의 원자성을 CPU에서 검사한다.
int main()
{
    // 0 -> 1 -> 2 -> 3 체인과 1 -> 4 가지를 구성한다.
    const std::vector<uint32_t> parents{ UINT32_MAX, 0, 1, 2, 1 };
    std::vector<BoundaryConstraint> edges{ {0, 1}, {1, 2}, {2, 3}, {1, 4} };
    const auto nested = BuildBoundaryBreakPlan(parents, edges, { {0, 1}, {1, 2} });
    CheckPartition(nested);
    Check(nested.Plans[0].Bodies == std::vector<uint32_t>({1, 4}) &&
        nested.Plans[0].Enable == std::vector<uint32_t>({3}) &&
        nested.Plans[1].Bodies == std::vector<uint32_t>({2, 3}) &&
        nested.Plans[1].Enable == std::vector<uint32_t>({2}), "ancestor descendant exact plan");
    const auto deep = BuildBoundaryBreakPlan(parents, edges, { {0, 1}, {1, 2}, {2, 3} });
    CheckPartition(deep);
    Check(deep.Plans[1].Bodies == std::vector<uint32_t>({2}) && deep.Plans[1].Enable.empty() &&
        deep.Plans[2].Bodies == std::vector<uint32_t>({3}), "three levels");

    // 단일·형제는 constraint 순서 BFS의 손계산 기대값과 비교한다(엔진 PrepareBreak와의 직접 대조는 CA-4d2).
    const auto single = BuildBoundaryBreakPlan(parents, edges, { {0, 1} });
    CheckPartition(single);
    Check(single.Plans[0].Bodies == std::vector<uint32_t>({1, 2, 4, 3}) &&
        single.Plans[0].Enable == std::vector<uint32_t>({1, 3, 2}), "legacy single BFS");
    const auto siblings = BuildBoundaryBreakPlan(parents, edges, { {1, 2}, {3, 4} });
    CheckPartition(siblings);
    Check(siblings.Plans[0].Bodies == std::vector<uint32_t>({2, 3}) &&
        siblings.Plans[0].Enable == std::vector<uint32_t>({2}) &&
        siblings.Plans[1].Bodies == std::vector<uint32_t>({4}) && siblings.Plans[1].Enable.empty(), "legacy siblings");

    // 입력 순서를 뒤집어도 각 P의 내용은 같고 출력 위치만 입력을 따른다.
    const auto reversed = BuildBoundaryBreakPlan(parents, edges, { {1, 2}, {0, 1} });
    CheckPartition(reversed);
    for (size_t i = 0; i < nested.Plans.size(); ++i)
        Check(nested.Plans[i].Remove == reversed.Plans[1-i].Remove &&
            nested.Plans[i].Bodies == reversed.Plans[1-i].Bodies &&
            nested.Plans[i].Enable == reversed.Plans[1-i].Enable, "input order deterministic");

    // 실패가 늦게 발견되어도 부분 계획을 반환하지 않아야 한다.
    using Failure = BoundaryBreakFailure;
    edges[1].Broken = true;
    const auto broken = BuildBoundaryBreakPlan(parents, edges, { {0, 1} });
    CheckPartition(broken);
    Check(broken.Plans[0].Bodies == std::vector<uint32_t>({1, 4}) &&
        broken.Plans[0].Enable == std::vector<uint32_t>({3}), "already broken boundary stops");
    const auto selectedBroken = BuildBoundaryBreakPlan(parents, edges, { {0, 1}, {1, 2} });
    Check(selectedBroken.Failure == Failure::AlreadyBroken && selectedBroken.Plans.empty(), "broken Remove rejected");
    edges[1].Broken = false;
    edges.push_back({0, 3});
    const auto pin = BuildBoundaryBreakPlan(parents, edges, { {0, 1}, {1, 2} });
    Check(pin.Failure == Failure::ExternalPin && pin.Plans.empty(), "external pin atomic rejection");
    edges.pop_back();
    const auto duplicate = BuildBoundaryBreakPlan(parents, edges, { {0, 1}, {0, 1} });
    Check(duplicate.Failure == Failure::DuplicateRemove && duplicate.Plans.empty(), "duplicate Remove");
    edges.push_back({0, 1});
    const auto dupBody = BuildBoundaryBreakPlan(parents, edges, { {0, 1}, {4, 1} });
    Check(dupBody.Failure == Failure::DuplicateBody && dupBody.Plans.empty(), "duplicate body rejected");
    const auto cycle = BuildBoundaryBreakPlan({1, 0}, {{0, 1}}, {{0, 1}});
    Check(cycle.Failure == Failure::InvalidTopology && cycle.Plans.empty(), "cycle rejected");
    const auto bad = BuildBoundaryBreakPlan(parents, edges, {{99, 1}});
    Check(bad.Failure == Failure::InvalidInput && bad.Plans.empty(), "invalid index rejected");
    const auto mismatch = BuildBoundaryBreakPlan(parents, edges, {{0, 2}});
    Check(mismatch.Failure == Failure::InvalidInput && mismatch.Plans.empty(), "incoming child mismatch");
    const auto empty = BuildBoundaryBreakPlan(parents, edges, {});
    Check(empty.Failure == Failure::InvalidInput && empty.Plans.empty(), "empty batch rejected");
    edges.pop_back();
    edges.push_back({4, 3, true});
    const auto brokenPin = BuildBoundaryBreakPlan(parents, edges, {{1, 2}});
    CheckPartition(brokenPin);
    Check(brokenPin.Plans[0].Bodies == std::vector<uint32_t>({2, 3}), "broken external pin ignored");
    edges.back().Broken = false;
    const auto crossPin = BuildBoundaryBreakPlan(parents, edges, {{1, 2}, {3, 4}});
    Check(crossPin.Failure == Failure::ExternalPin && crossPin.Plans.empty(), "pin between selected pieces rejected");
    std::printf("PASS: %d checks\n", Passed);
    return 0;
}

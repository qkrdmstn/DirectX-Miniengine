// Developer Command Prompt, repository root; mkdir %TEMP%\CA4c2CPU
// cl /nologo /EHsc /std:c++14 /utf-8 /W4 /O2 /Fo:%TEMP%\CA4c2CPU\ /Fe:%TEMP%\CA4c2CPU\ComponentOwnershipTests.exe MiniEngine\ModelViewer\Scene\tests\ComponentOwnershipTests.cpp MiniEngine\ModelViewer\Scene\ComponentOwnership.cpp MiniEngine\ModelViewer\Scene\AnchorClassify.cpp
#include "../ComponentOwnership.h"
#include "../AnchorClassify.h"
#include <limits>
#include <cstdio>
#include <stdexcept>
#include <utility>

// Release에서도 실패를 검사하고 실패한 검사 번호를 남긴다.
static void Check(bool value)
{
    // 검사 번호를 증가시키고 실패를 종료 코드로 전달한다.
    static unsigned count = 0;
    ++count;
    if (!value)
    {
        std::printf("failed check %u\n", count);
        throw std::runtime_error("ComponentOwnershipTests failed");
    }
}

// 겹친 셸과 독립 성분, 비-P loop를 갖는 작은 순수 입력을 만든다.
static ComponentOwnership::Input MakeInput()
{
    // 성분 1과 2는 같은 P의 두 셸이며 3은 독립 성분이다.
    ComponentOwnership::Input in;
    in.GraphValid = true;
    in.A = 0;
    in.RootAnchorComps = { 0, 3 };
    in.Area = { 10, 2, 1, 1 };
    in.Comp = { 0, UINT32_MAX, 1, 2, 3, 1 };
    in.LoopComp = { { 10, { 0, 1 } }, { 11, { 2, 0 } }, { 90, { 2, 3 } }, { 91, { 0, 3 } } };
    in.Cuts = { { 3, UINT32_MAX, { { 10, 1, 0 }, { 11, 2, 0 } } } };
    in.DedupP = { 3 };
    return in;
}

// 실패한 입력의 모든 출력이 비어 있고 정확한 사유가 남는지 검사한다.
static void CheckFailure(const ComponentOwnership::Input& in, const char* reason)
{
    // 부분 계산된 보조 표까지 외부에 노출되지 않는지 확인한다.
    const auto r = ComponentOwnership::Build(in);
    Check(!r.Valid && r.Fallback == reason && r.ComponentBody.empty() && r.NodeBody.empty()
        && r.LoopBody.empty() && r.IndepAsA.empty() && r.NotSeparated.empty()
        && r.RemovedDedupP.empty() && r.NestedToDedup.empty()
        && r.IndependentBodies.empty() && r.MergedSmall.empty() && r.HomeJoints.empty());
}

// 순수 변환이 원본 오프셋, side 순서와 cap의 빈 칸을 보존하는지 검사한다.
static void CheckConversions()
{
    // N=3 뒤의 패치 두 개를 서로 다른 양쪽 몸체와 제거된 side로 구분한다.
    const auto sides = ComponentOwnership::ToTriangleSideBody({ 9, 8, 7, 1, 0, UINT32_MAX, 2 }, 3, 2);
    Check((sides == std::vector<std::array<uint32_t, 2>>{ { 1, 0 }, { UINT32_MAX, 2 } }));
    Check(ComponentOwnership::ToTriangleSideBody({ 9 }, 1, 0).empty());
    bool rejected = false;
    try { ComponentOwnership::ToTriangleSideBody({ 0, 1 }, 3, 0); }
    catch (const std::invalid_argument&) { rejected = true; }
    Check(rejected);
    rejected = false;
    try { ComponentOwnership::ToTriangleSideBody({ 0, 1, 2 }, 0, 1); }
    catch (const std::invalid_argument&) { rejected = true; }
    Check(rejected);

    // leader 자체를 행 번호로 쓰며 비-P와 같은 몸체 loop도 원래 값으로 남긴다.
    const auto table = ComponentOwnership::ToLoopSideBody({ { 2, { 1, 0 } }, { 5, { 2, 2 } } });
    Check(table.size() == 6 && table[2] == sides[0]);
    Check((table[0] == std::array<uint32_t, 2>{ UINT32_MAX, UINT32_MAX } && table[4] == table[0]));
    Check((table[5] == std::array<uint32_t, 2>{ 2, 2 }));
    Check(ComponentOwnership::ToLoopSideBody({ }).size() == 1);
    rejected = false;
    try { ComponentOwnership::ToLoopSideBody({ { UINT32_MAX, { 0, 1 } } }); }
    catch (const std::invalid_argument&) { rejected = true; }
    Check(rejected);
}

// D3D 의존 private OwnershipInput의 필드만 같은 실제 순수 타입으로 재현한다.
struct StoredInput
{
    PostCutGraph::Result Graph;
    std::vector<PostCutGraph::Triangle> GraphTriangles;
    std::vector<AnchorClassify::Cut> DedupCuts, NestedCuts;
    AnchorClassify::Result Dedup, Nested;
    bool Valid = false;
    std::string Fallback;
};

// 저장된 분류 자료만 읽어 알려진 두 후보의 순수 소유권 입력을 만든다.
static ComponentOwnership::Input FromStored(const StoredInput& stored)
{
    // 면적은 별도 캐시에서 공급하고 그래프와 anchor는 요청 보관 값에서 복사한다.
    ComponentOwnership::Input in;
    in.GraphValid = stored.Valid;
    in.Comp = stored.Graph.Comp;
    in.LoopComp = stored.Graph.LoopComp;
    in.A = stored.Dedup.A;
    in.RootAnchorComps.insert(stored.Dedup.RootAnchorComps.begin(), stored.Dedup.RootAnchorComps.end());
    in.Area = { 10, 2, 1 };
    in.Cuts = { { 0, UINT32_MAX, {} }, { 1, 0, {} } };
    in.DedupP = { 0 };

    // dedup과 nested 양쪽의 감싼 loop가 없으면 해당 후보의 주장은 만들어지지 않는다.
    for (const auto* result : { &stored.Dedup, &stored.Nested })
        for (const auto& loop : result->EnclosingLoops)
            in.Cuts.at(loop[0]).Loops.push_back({ loop[1], loop[2], loop[3] });
    return in;
}

// 진단과 Quiet에 관계없이 실제 분류 결과로 Build에 필요한 저장 자료를 검증한다.
static void CheckStoredInput()
{
    // 떨어진 두 loop로 dedup 자식과 nested 자식의 성분을 각각 주장한다.
    StoredInput stored;
    stored.Graph.Comp = { 0, 1, 2 };
    stored.Graph.CompSize = { 1, 1, 1 };
    stored.Graph.LoopComp = { { 10, { 0, 1 } }, { 12, { 1, 2 } } };
    stored.GraphTriangles.resize(3);
    stored.DedupCuts = { { 0, 1, true, { 0, 0 }, 1 } };
    stored.NestedCuts = { { 1, 2, true, { 4, 0 }, 1 } };
    const AnchorClassify::Cache cache = { { 0, 1, 2 }, { 10, 2, 1 } };
    const std::vector<uint32_t> parents = { UINT32_MAX, 0, 1 };
    const AnchorClassify::LoopEdges loops = {
        { 10, { { -1, -1, 1, -1 }, { 1, -1, 1, 1 }, { 1, 1, -1, 1 }, { -1, 1, -1, -1 } } },
        { 12, { { 3, -1, 5, -1 }, { 5, -1, 5, 1 }, { 5, 1, 3, 1 }, { 3, 1, 3, -1 } } } };

    // 두 집합 모두 수집을 켜고 로그용 기본 분류 문자열은 그대로인지 확인한다.
    for (const bool quiet : { false, true })
        for (const bool diag : { false, true })
        {
            const bool ownership = true;
            const bool diagnostics = diag && !quiet;
            stored.Dedup = AnchorClassify::Classify(cache, parents, stored.GraphTriangles,
                stored.Graph, stored.DedupCuts, loops, ownership);
            stored.Nested = AnchorClassify::Classify(cache, parents, stored.GraphTriangles,
                stored.Graph, stored.NestedCuts, loops, ownership);
            stored.Valid = true;
            const auto r = ComponentOwnership::Build(FromStored(stored));
            Check(r.Valid && r.ComponentBody == std::vector<uint32_t>({ 0, 1, 1 }));
            Check(stored.Nested.RootAnchorComps == stored.Dedup.RootAnchorComps);
            if (diagnostics)
                Check(AnchorClassify::Format(stored.Nested) == AnchorClassify::Format(
                    AnchorClassify::Classify(cache, parents, stored.GraphTriangles,
                        stored.Graph, stored.NestedCuts, loops, false)));
        }

    // 예전 저장 누락을 재현하면 root 누락은 invalid이고 nested 누락은 몸체 검사를 깨뜨린다.
    auto missing = stored;
    missing.Dedup.RootAnchorComps.clear();
    CheckFailure(FromStored(missing), "invalid-anchor");
    missing = stored;
    missing.Nested.EnclosingLoops.clear();
    Check(ComponentOwnership::Build(FromStored(missing)).ComponentBody != std::vector<uint32_t>({ 0, 1, 1 }));
}

// 범위를 벗어난 성분과 중복 후보, 비유한 면적은 요청 전체를 거절한다.
static void CheckDefenses()
{
    // loop 성분은 범위 밖 값과 제거 노드 sentinel을 모두 거절한다.
    for (const uint32_t comp : { 4u, UINT32_MAX })
    {
        auto in = MakeInput();
        in.LoopComp[90][1] = comp;
        CheckFailure(in, "unresolved-loops");
    }

    // 중복 P, 중복 dedup P와 후보에 없는 dedup P를 각각 검사한다.
    auto in = MakeInput();
    in.Cuts.push_back(in.Cuts[0]);
    CheckFailure(in, "invalid-p");
    in = MakeInput();
    in.DedupP.push_back(3);
    CheckFailure(in, "invalid-dedup");
    in.DedupP = { 99 };
    CheckFailure(in, "invalid-dedup");

    // 노드에 한 번도 나오지 않는 성분과 NaN 및 양음 무한 면적을 검사한다.
    in = MakeInput();
    in.Comp[4] = 0;
    CheckFailure(in, "invalid-graph");
    for (const double area : { std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity() })
    {
        in = MakeInput();
        in.Area[1] = area;
        CheckFailure(in, "invalid-area");
    }
}
// dedup P의 제거 여부는 직접 주장 대신 nested 병합 뒤의 body 소유권으로 검사한다.
static void CheckRemovedDedupP()
{
    // P7의 직접 주장이 없어도 nested P9가 성분을 소유하면 P7 body는 유지한다.
    auto in = MakeInput();
    in.Cuts = { { 7, UINT32_MAX, {} }, { 9, 7, { { 10, 1, 0 } } } };
    in.DedupP = { 7 };
    auto r = ComponentOwnership::Build(in);
    Check(r.Valid && r.NotSeparated == std::vector<uint32_t>{ 7 });
    Check(r.ComponentBody[1] == 1 && r.NestedToDedup.at(9) == 7 && r.RemovedDedupP.empty());

    // X02처럼 loop가 전혀 없는 다른 dedup P는 빈 body 슬롯만 제거 대상으로 남긴다.
    in.Cuts.push_back({ 49, UINT32_MAX, {} });
    in.DedupP.push_back(49);
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.RemovedDedupP == std::vector<uint32_t>{ 49 } && r.ComponentBody[1] == 1);

    // nested 주장까지 없애면 모든 dedup body가 비어 기존 P=0 거절 대상이 된다.
    in.Cuts[1].Loops.clear();
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.RemovedDedupP == in.DedupP);
    Check(r.ComponentBody == std::vector<uint32_t>({ 0, 0, 0, 0 }));
}

// 척추와 양팔을 개별 body로 배정하고 기본 병합·깊이·A 보호·부분 제거를 검사한다.
static void CheckNestedBodies()
{
    // P5 척추와 P13·P37 양팔은 각각 성분을 갖고 성분 4는 독립으로 남는다.
    ComponentOwnership::Input in;
    in.GraphValid = true;
    in.A = 0;
    in.RootAnchorComps = { 0, 1, 4 };
    in.Area = { 10, 4, 2, 2, 1 };
    in.Comp = { 0, 1, 2, 3, 4, 2, 0, 3, 1 };
    in.LoopComp = { { 10, { 1, 0 } }, { 11, { 2, 1 } }, { 12, { 3, 1 } } };
    in.Cuts = { { 5, UINT32_MAX, { { 10, 1, 0 }, { 11, 2, 1 }, { 12, 3, 1 } } },
        { 13, 5, { { 11, 2, 1 } } }, { 37, 5, { { 12, 3, 1 } } } };
    in.DedupP = { 5 };
    const auto dedup = ComponentOwnership::Build(in);
    Check(dedup.Valid && dedup.ComponentBody == std::vector<uint32_t>({ 0, 1, 1, 1, 0 }));
    Check(dedup.NestedToDedup.at(13) == 5 && dedup.NestedToDedup.at(37) == 5);

    // 명시 순서는 후보 번호·입력 순서와 무관하며 deepest-P가 척추 주장을 덮어쓴다.
    in.BodyP = { 5, 37, 13 };
    auto r = ComponentOwnership::Build(in);
    Check(r.Valid && r.ComponentBody == std::vector<uint32_t>({ 0, 1, 3, 2, 0 }));
    Check(r.NestedToDedup.empty() && r.RemovedDedupP.empty() && r.NotSeparated.empty());
    Check(r.IndepAsA == std::vector<uint32_t>{ 4 });
    const auto triangles = ComponentOwnership::ToTriangleSideBody(r.NodeBody, 5, 2);
    Check((triangles == std::vector<std::array<uint32_t, 2>>{ { 3, 0 }, { 2, 1 } }));
    const auto loops = ComponentOwnership::ToLoopSideBody(r.LoopBody);
    Check((loops[11] == std::array<uint32_t, 2>{ 3, 1 }));
    Check((loops[12] == std::array<uint32_t, 2>{ 2, 1 }));
    std::swap(in.Cuts[0], in.Cuts[2]);
    Check(ComponentOwnership::Build(in).ComponentBody == r.ComponentBody);

    // 가장 깊은 팔 P가 A를 주장해도 A는 body 0으로 보호된다.
    in.Cuts[0].Loops.push_back({ 10, 0, 1 });
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.ComponentBody[0] == 0 && r.RemovedDedupP.empty());

    // 팔 P가 성분을 잃으면 빈 nested 슬롯만 Missing 재시도의 제거 목록에 남는다.
    in.Cuts[0].Loops.clear();
    in.Cuts[2].Loops.pop_back();
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.RemovedDedupP == std::vector<uint32_t>{ 37 });
    Check(r.ComponentBody == std::vector<uint32_t>({ 0, 1, 3, 0, 0 }));
    Check(r.NotSeparated == std::vector<uint32_t>{ 37 });

    // 척추 직접 성분만 사라져도 팔 소유권으로 병합하지 않고 척추 P를 제거한다.
    in.Cuts[0].Loops = { { 12, 3, 1 } };
    in.Cuts[2].Loops.clear();
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.RemovedDedupP == std::vector<uint32_t>{ 5 });
    Check(r.ComponentBody == std::vector<uint32_t>({ 0, 0, 3, 2, 0 }));

    // 누락·중복 body 입력은 부분 표 없이 거절하고 기본 모드 복귀는 기존 병합을 유지한다.
    in.BodyP = { 5, 13 };
    CheckFailure(in, "invalid-body-p");
    in.BodyP = { 5, 13, 13 };
    CheckFailure(in, "invalid-dedup");
    in.BodyP.clear();
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.RemovedDedupP.empty() && r.ComponentBody[2] == 1 && r.ComponentBody[3] == 1);
}

// 독립 진단 계획 유무에 관계없이 기존 소유권 결과의 모든 필드가 같은지 검사한다.
static void CheckExistingIdentity(const ComponentOwnership::Result& a, const ComponentOwnership::Result& b)
{
    // 문자열과 순서가 있는 표를 포함해 기존 출력 전체를 값 단위로 비교한다.
    Check(a.Valid == b.Valid && a.Fallback == b.Fallback && a.ComponentBody == b.ComponentBody
        && a.NodeBody == b.NodeBody && a.LoopBody == b.LoopBody && a.IndepAsA == b.IndepAsA
        && a.NotSeparated == b.NotSeparated && a.RemovedDedupP == b.RemovedDedupP
        && a.NestedToDedup == b.NestedToDedup);
}

// 패치 노드 임계와 성분 순서 및 nested body 뒤의 계획 번호를 검사한다.
static void CheckIndependentPlan()
{
    // 성분 3은 15개, 4는 16개, 5는 30개이며 6은 패치 없는 큰 잔존 셸이다.
    auto in = MakeInput();
    in.Area = { 10, 2, 1, 1, 1, 1, 1000 };
    in.Comp.insert(in.Comp.end(), { 6, 5, 4 });
    in.Cuts.push_back({ 7, 3, { { 10, 1, 0 } } });
    in.OriginalTriangleCounts = { 0, 0, 0, 0, 0, 0, 1000 };
    in.PatchTriangleCounts = { 100, 100, 100, 15, 16, 30, 0 };
    const auto legacy = ComponentOwnership::Build(in);
    Check(legacy.Valid && legacy.IndependentBodies.empty() && legacy.MergedSmall.empty());

    // 기본 모드에서는 호출자가 준 패치 수가 잘못되어도 기존 결과가 그대로다.
    in.PatchTriangleCounts.clear();
    CheckExistingIdentity(legacy, ComponentOwnership::Build(in));
    in.PlanIndependent = true;
    CheckFailure(in, "invalid-patch-counts");
    in.PatchTriangleCounts = { 100, 100, 100, 15, 16, 30, 0 };
    auto plan = ComponentOwnership::Build(in);
    CheckExistingIdentity(legacy, plan);
    Check((plan.IndependentBodies == std::vector<std::array<uint32_t, 2>>{ { 4, 2 }, { 5, 3 } }));
    Check(plan.MergedSmall == std::vector<uint32_t>{ 3 });
    Check(plan.ComponentBody[6] == 0 && plan.ComponentBody[3] == 0);

    // nested P의 명시 순서와 deepest 소유권은 유지하고 독립 번호만 두 B 뒤로 옮긴다.
    in.BodyP = { 7, 3 };
    in.PlanIndependent = false;
    const auto nested = ComponentOwnership::Build(in);
    in.PlanIndependent = true;
    plan = ComponentOwnership::Build(in);
    CheckExistingIdentity(nested, plan);
    Check(nested.ComponentBody[1] == 1 && nested.ComponentBody[2] == 2);
    Check((plan.IndependentBodies == std::vector<std::array<uint32_t, 2>>{ { 4, 3 }, { 5, 4 } }));
    Check(plan.MergedSmall == std::vector<uint32_t>{ 3 });
    std::swap(in.Cuts[0], in.Cuts[1]);
    Check(ComponentOwnership::Build(in).IndependentBodies == plan.IndependentBodies);

    // B가 없는 순수 계획도 A 다음 번호부터 시작하며 패치 없는 성분은 병합 목록에도 없다.
    in.Cuts.clear();
    in.DedupP.clear();
    in.BodyP.clear();
    in.PatchTriangleCounts = { 100, 0, 0, 15, 16, 30, 0 };
    plan = ComponentOwnership::Build(in);
    Check(plan.Valid && plan.MergedSmall == std::vector<uint32_t>{ 3 });
    Check((plan.IndependentBodies == std::vector<std::array<uint32_t, 2>>{ { 4, 1 }, { 5, 2 } }));
}

// 실제 노드 집계로 제거 side·양쪽 side·패치 없는 셸과 15+1 경계를 검사한다.
static void CheckTriangleCounts()
{
    // 원본 15개와 side 하나는 독립이고 32개 원본만 있는 셸은 후보가 아니다.
    ComponentOwnership::Input in;
    in.GraphValid = true;
    in.PlanIndependent = true;
    in.A = 0;
    in.RootAnchorComps = { 0 };
    in.Area = { 1, 1, 1, 1 };
    in.Comp = { 0 };
    in.Comp.insert(in.Comp.end(), 15, 1);
    in.Comp.insert(in.Comp.end(), 32, 2);
    in.Comp.insert(in.Comp.end(), { 1, 1, 3, 3 });
    std::vector<bool> alive(in.Comp.size(), true);
    alive[49] = false;
    auto counts = ComponentOwnership::CountTriangles(in.Comp, 4, 48, 2, alive);
    Check(counts.Original == std::vector<uint32_t>({ 1, 15, 32, 0 }));
    Check(counts.Patch == std::vector<uint32_t>({ 0, 1, 0, 2 }));
    in.OriginalTriangleCounts = counts.Original;
    in.PatchTriangleCounts = counts.Patch;
    auto plan = ComponentOwnership::Build(in);
    Check(plan.Valid && plan.MergedSmall == std::vector<uint32_t>{ 3 });
    Check((plan.IndependentBodies == std::vector<std::array<uint32_t, 2>>{ { 1, 1 } }));
    Check(plan.ComponentBody[2] == 0 && in.PatchTriangleCounts[2] == 0);

    // 제거 sentinel도 활성 플래그와 무관하게 제외하며 14+1은 작은 조각으로 합친다.
    in.Comp[49] = UINT32_MAX;
    alive[49] = true;
    alive[15] = false;
    counts = ComponentOwnership::CountTriangles(in.Comp, 4, 48, 2, alive);
    Check(counts.Patch == in.PatchTriangleCounts && counts.Original[1] == 14);
    in.OriginalTriangleCounts = counts.Original;
    plan = ComponentOwnership::Build(in);
    Check(plan.Valid && plan.IndependentBodies.empty());
    Check(plan.MergedSmall == std::vector<uint32_t>({ 1, 3 }));
}

// 단일·다중 B와 독립 body 조합 및 잘못된 불변식을 검사한다.
static void CheckBodyKinds()
{
    // 독립 슬롯은 A/B 뒤에 있으며 break 수는 B 수와만 대응한다.
    using namespace ComponentOwnership;
    const auto single = BuildBodyKinds(1, 0);
    Check(single == std::vector<BodyKind>({ BodyKind::A, BodyKind::B }));
    Check(ValidateBodyPlan(single, 1, 2));
    const auto mixed = BuildBodyKinds(2, 6);
    Check(mixed.size() == 9 && mixed[2] == BodyKind::B && mixed[3] == BodyKind::Independent);
    Check(ValidateBodyPlan(mixed, 2, 9));
    Check(!ValidateBodyPlan(mixed, 8, 9));
    Check(!ValidateBodyPlan(mixed, 2, 3));

    // P=0도 순수 계획에서는 표현하되 잘못된 종류·순서는 거절한다.
    Check(ValidateBodyPlan(BuildBodyKinds(0, 2), 0, 3));
    Check(ValidateBodyPlan(BuildBodyKinds(0, 0), 0, 1));
    Check(!ValidateBodyPlan({}, 0, 0));
    Check(!ValidateBodyPlan({ BodyKind::B }, 0, 1));
    Check(!ValidateBodyPlan({ BodyKind::A, BodyKind::A }, 0, 2));
    Check(!ValidateBodyPlan({ BodyKind::A, BodyKind::Independent, BodyKind::B }, 1, 3));
}

// 몸통·팔 표면의 home과 길이 방향 조각 및 실제 B 집합의 차이를 검사한다.
static void CheckHomeRule()
{
    // 0=A, 1/2=loop 소유, 3=몸통 표면, 4=팔 표면, 5=슬리버, 6=root, 7=동점 패자다.
    ComponentOwnership::Input in;
    in.GraphValid = in.PlanIndependent = true;
    in.A = 0;
    in.Comp = { 0, 1, 2, 3, 4, 5, 6, 7 };
    in.Area.assign(8, 1);
    in.RootAnchorComps = { 0, 1, 6 };
    in.LoopComp = { { 10, { 0, 1 } }, { 20, { 1, 2 } } };
    in.Cuts = { { 10, UINT32_MAX, { { 10, 1, 0 } } }, { 20, 10, { { 20, 2, 1 } } } };
    in.DedupP = { 10 };
    in.ChildRoots = { { 10, 2 }, { 20, 3 } };
    in.Parents = { UINT32_MAX, 0, 1, 2, 3, 2, 0 };
    in.PatchTriangleCounts.assign(8, 16);
    in.OriginalTriangleCounts.assign(8, 0);
    in.DominatedArea = { { { 6, 4 } }, {}, {}, { { 1, 10 } },
        { { 4, 9 } }, { { 1, 1 }, { 4, 1 } }, { { 5, 10 } }, { { 6, 4 } } };
    auto r = ComponentOwnership::Build(in);
    Check(r.Valid && r.ComponentBody == std::vector<uint32_t>({ 0, 1, 1, 0, 1, 0, 0, 0 }));
    Check(r.HomeJoints.at(3) == std::vector<uint32_t>{ 1 });
    Check(r.HomeJoints.at(4) == std::vector<uint32_t>{ 4 });
    Check(r.HomeJoints.at(6) == std::vector<uint32_t>{ 5 });
    Check(r.IndependentBodies.empty());
    Check((r.Joined.at(5) == std::array<uint32_t, 3>{ 1, 3, 0 }) && r.Joined.at(7)[1] == 0);
    Check(r.NodeBody[4] == 1 && r.LoopBody.at(20)[1] == 1);
    in.DominatedArea[5][4] = 9;
    Check(ComponentOwnership::Build(in).HomeJoints.at(4) == std::vector<uint32_t>{ 4 });

    // nested 계획에서는 팔 joint를 포함하는 가장 깊은 B로만 바뀐다.
    in.BodyP = { 10, 20 };
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.ComponentBody[1] == 1 && r.ComponentBody[2] == 2 && r.ComponentBody[4] == 2);
    Check(r.ComponentBody[6] == 0 && !r.HomeJoints.count(1));
    Check(r.IndependentBodies.empty() && r.ComponentBody[5] == 2 && r.ComponentBody[7] == 0);

    // 비-home 후보는 가장 넓게 지배한 joint의 home이 속한 B에 합류한다.
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.ComponentBody[5] == 2 && (r.Joined.at(5) == std::array<uint32_t, 3>{ 4, 4, 2 }));

    // home 성분이 미귀속이면 joint의 B 소속 규칙을 직접 적용한다.
    in.PatchTriangleCounts[4] = 0;
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.ComponentBody[4] == 0 && r.ComponentBody[5] == 2 && r.Joined.at(5)[1] == 4);
    in.PatchTriangleCounts[4] = 16;

    // owner 면적 합계의 동점은 낮은 body이며 home 아닌 joint의 면적은 투표하지 않는다.
    in.DominatedArea[3][2] = 10;
    in.DominatedArea[3][4] = 8;
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.ComponentBody[3] == 0);
    in.DominatedArea[3][2] = 11;
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.ComponentBody[3] == 1);
    in.Parents.push_back(0);
    in.DominatedArea[3][7] = 2;
    Check(ComponentOwnership::Build(in).ComponentBody[3] == 0);
    in.DominatedArea[3].erase(7);

    // home은 패치 없는 성분도 포함하고 root 후보는 home 없이도 A에 남는다.
    in.PatchTriangleCounts[0] = 0;
    in.DominatedArea[0][1] = 20;
    in.DominatedArea[3].erase(2);
    in.DominatedArea[6].clear();
    r = ComponentOwnership::Build(in);
    Check(r.Valid && !r.HomeJoints.count(3) && r.HomeJoints.at(6).empty());
    Check(r.IndependentBodies.empty() && r.Joined.at(3)[1] == 0 && r.ComponentBody[6] == 0);

    // 지배 joint가 없는 후보만 독립으로 남고 임계 미만이면 A에 병합된다.
    in.DominatedArea[3].clear();
    r = ComponentOwnership::Build(in);
    Check(r.IndependentBodies.size() == 1 && r.IndependentBodies.front()[0] == 3 && !r.Joined.count(3));
    in.PatchTriangleCounts[3] = 15;
    Check(ComponentOwnership::Build(in).MergedSmall == std::vector<uint32_t>{ 3 });

    // home 귀속은 loop 없는 B를 새로 분리하지 않으며 옵션 off는 home 입력을 무시한다.
    in.Cuts[1].Loops.clear();
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.RemovedDedupP == std::vector<uint32_t>{ 20 });
    in.PlanIndependent = false;
    const auto off = ComponentOwnership::Build(in);
    Check(off.HomeJoints.empty());
    in.DominatedArea.clear();
    CheckExistingIdentity(off, ComponentOwnership::Build(in));

    // 잘못된 면적과 부모 순환은 부분 home 표를 노출하지 않고 거절한다.
    in.PlanIndependent = true;
    in.DominatedArea.resize(in.Area.size());
    in.DominatedArea[4][4] = -1;
    CheckFailure(in, "invalid-home-input");
    in.DominatedArea[4][4] = 1;
    in.Parents[0] = 4;
    CheckFailure(in, "invalid-home-input");
}

// 기본 및 nested 소유권과 독립 계획 및 잘못된 입력의 요청 단위 폴백을 검사한다.
int main() try
{
    // 변환과 저장 입력 및 방어 경계를 먼저 검사한다.
    CheckBodyKinds();
    CheckHomeRule();
    CheckConversions();
    CheckStoredInput();
    CheckDefenses();
    CheckRemovedDedupP();
    CheckNestedBodies();
    CheckIndependentPlan();
    CheckTriangleCounts();

    // 겹친 두 셸은 같은 B이고 비-P loop와 같은 body loop도 양쪽을 남긴다.
    auto in = MakeInput();
    auto r = ComponentOwnership::Build(in);
    Check(r.Valid && r.Fallback.empty());
    Check(r.ComponentBody == std::vector<uint32_t>({ 0, 1, 1, 0 }));
    Check(r.NodeBody == std::vector<uint32_t>({ 0, UINT32_MAX, 1, 1, 0, 1 }));
    Check(r.LoopBody.size() == in.LoopComp.size());
    Check((r.LoopBody.at(90) == std::array<uint32_t, 2>{ 1, 0 }));
    Check((r.LoopBody.at(91) == std::array<uint32_t, 2>{ 0, 0 }));
    Check(r.IndepAsA == std::vector<uint32_t>{ 3 } && r.NotSeparated.empty());

    // 더 깊은 P가 이기며 body 번호는 P 번호나 후보 순서가 아닌 dedup 순서이다.
    in.Cuts.push_back({ 7, 3, { { 10, 1, 0 } } });
    in.DedupP = { 7, 3 };
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.ComponentBody == std::vector<uint32_t>({ 0, 1, 2, 0 }));
    std::swap(in.Cuts[0], in.Cuts[1]);
    Check(ComponentOwnership::Build(in).ComponentBody == r.ComponentBody);

    // 중간 nested 후보를 거쳐 가장 가까운 dedup 조상의 body로 합친다.
    in.Cuts.push_back({ 8, 7, {} });
    in.Cuts.push_back({ 9, 8, { { 10, 1, 0 } } });
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.ComponentBody[1] == 1 && r.NestedToDedup.at(9) == 7);
    Check(r.NestedToDedup.at(8) == 7 && r.NotSeparated == std::vector<uint32_t>({ 7, 8 }));

    // CesiumMan 셀 03: root 성분 0도 P3 자식 쪽이면 B이고 A=3은 절대 B가 아니다.
    in = MakeInput();
    in.A = 3;
    in.LoopComp = { { 0, { 0, 3 } } };
    in.Cuts = { { 3, UINT32_MAX, { { 0, 0, 3 }, { 0, 3, 0 } } } };
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.ComponentBody == std::vector<uint32_t>({ 1, 0, 0, 0 }));
    Check(r.IndepAsA == std::vector<uint32_t>({ 1, 2 }) && r.NotSeparated.empty());
    in.Cuts[0].Loops.erase(in.Cuts[0].Loops.begin());
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.NotSeparated == std::vector<uint32_t>{ 3 } && r.ComponentBody[3] == 0);

    // 같은 성분의 양쪽 loop와 빈 P 집합은 분리를 만들지 않는다.
    in.LoopComp[0] = { 0, 0 };
    in.Cuts[0].Loops = { { 0, 0, 0 } };
    Check(ComponentOwnership::Build(in).NotSeparated == std::vector<uint32_t>{ 3 });
    in.Cuts.clear();
    in.DedupP.clear();
    r = ComponentOwnership::Build(in);
    Check(r.Valid && r.ComponentBody == std::vector<uint32_t>({ 0, 0, 0, 0 }));

    // 그래프 모호함과 미해결은 결과 표 없이 명시적인 사유로 폴백한다.
    in = MakeInput();
    in.AmbiguousLoops.insert(90);
    r = ComponentOwnership::Build(in);
    Check(!r.Valid && r.Fallback == "ambiguous-loops" && r.ComponentBody.empty() && r.LoopBody.empty() && r.NodeBody.empty());
    in.AmbiguousLoops.clear();
    in.UnresolvedLoops.insert(90);
    Check(ComponentOwnership::Build(in).Fallback == "unresolved-loops");
    in.UnresolvedLoops.clear();
    in.Comp[0] = 4;
    Check(ComponentOwnership::Build(in).Fallback == "invalid-graph");
    in = MakeInput();
    in.GraphValid = false;
    Check(ComponentOwnership::Build(in).Fallback == "invalid-graph");

    // 무관한 P의 중복 주장, 부모 순환, dedup 조상 부재와 잘못된 loop 입력을 거절한다.
    in = MakeInput();
    in.Cuts.push_back({ 7, UINT32_MAX, { { 10, 1, 0 } } });
    in.DedupP.push_back(7);
    Check(ComponentOwnership::Build(in).Fallback == "ambiguous-claims");
    in.Cuts[0].ParentP = 7;
    in.Cuts[1].ParentP = 3;
    Check(ComponentOwnership::Build(in).Fallback == "invalid-p-graph");
    in = MakeInput();
    in.DedupP.clear();
    Check(ComponentOwnership::Build(in).Fallback == "unresolved-dedup-ancestor");
    in = MakeInput();
    in.Cuts[0].Loops[0][1] = 2;
    Check(ComponentOwnership::Build(in).Fallback == "invalid-loop-claim");
    in = MakeInput();
    in.LoopComp.erase(10);
    Check(ComponentOwnership::Build(in).Fallback == "unresolved-loops");
    in = MakeInput();
    in.Cuts[0].ParentP = 99;
    Check(ComponentOwnership::Build(in).Fallback == "invalid-p-graph");
    in = MakeInput();
    in.Area[1] = -1;
    Check(ComponentOwnership::Build(in).Fallback == "invalid-area");

    // 모든 검사 성공을 표준 출력과 종료 코드로 알린다.
    std::puts("ComponentOwnershipTests PASS (shells, deepest, nested, non-P, independent, home, notSeparated, root-child, A, fallback)");
    return 0;
}
catch (const std::exception& e)
{
    // 실패 사유와 비정상 종료 코드를 반환한다.
    std::puts(e.what());
    return 1;
}

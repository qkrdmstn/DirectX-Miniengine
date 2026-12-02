#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

// D3D와 게시 코드에 의존하지 않는 요청 단위 성분 소유권 계산이다.
namespace ComponentOwnership
{
constexpr uint32_t MinIndependentTriangles = 16;
enum class BodyKind { A, B, Independent };
// A와 break를 가진 B 뒤에 독립 슬롯을 붙인다.
std::vector<BodyKind> BuildBodyKinds(uint32_t breaks, uint32_t independent);
// 종류별 수와 실제 break·body 수가 결정 7을 만족하는지 검사한다.
bool ValidateBodyPlan(const std::vector<BodyKind>& kinds, std::size_t breaks, std::size_t bodies);
struct Cut
{
    uint32_t P = UINT32_MAX, ParentP = UINT32_MAX; // ParentP는 가장 가까운 후보 P, 없으면 MAX이다.
    std::vector<std::array<uint32_t, 3>> Loops; // 교점을 감싼 (leader, 자식 성분, 부모 성분)
};
struct Input
{
    bool GraphValid = false;
    std::vector<uint32_t> Comp; // PostCutGraph 노드 순서, 제거된 노드는 UINT32_MAX이다.
    std::map<uint32_t, std::array<uint32_t, 2>> LoopComp; // 정상 loop만 전달한다.
    std::set<uint32_t> AmbiguousLoops, UnresolvedLoops;
    uint32_t A = UINT32_MAX; // Classify가 선택한 최대 root-anchor 면적 성분이다.
    std::set<uint32_t> RootAnchorComps;
    std::vector<double> Area; // 성분 번호별 면적, 크기가 성분 수이다.
    std::vector<Cut> Cuts; // dedup과 nested 후보의 합집합이며 P는 유일하다.
    std::vector<uint32_t> DedupP; // 이 순서의 i번째 P에 body i+1을 고정한다.
    std::vector<uint32_t> BodyP; // 비어 있지 않으면 nested 계획 순서의 P마다 독립 body를 배정한다.
    bool PlanIndependent = false; // home 입력이 있으면 재귀속하고 남은 후보의 독립 body를 계획한다.
    std::vector<uint32_t> PatchTriangleCounts; // 성분별 패치 노드 삼각형 수이며 cap은 제외한다.
    std::vector<uint32_t> OriginalTriangleCounts; // 성분별 원본 잔여 수이며 side 수와 합쳐 크기를 판정한다.
    std::vector<std::map<uint32_t, double>> DominatedArea; // 전체 성분별 joint 지배 rest 면적이다.
    std::vector<uint32_t> Parents; // joint 노드의 부모이며 루트는 MAX이다.
    std::map<uint32_t, uint32_t> ChildRoots; // 실제 body 계획에 쓸 P별 자식 subtree root이다.
};
struct Result
{
    bool Valid = false;
    std::string Fallback;
    std::vector<uint32_t> ComponentBody, NodeBody; // NodeBody의 제거된 노드는 MAX이다.
    std::map<uint32_t, std::array<uint32_t, 2>> LoopBody; // 비-P 및 같은 body loop도 양쪽 보존한다.
    std::vector<uint32_t> IndepAsA, NotSeparated; // 각각 성분 번호와 최종 소유 성분이 없는 P이다.
    std::vector<uint32_t> RemovedDedupP; // 선택한 body 순서에서 소유 성분이 없는 P이며 nested도 포함한다.
    std::map<uint32_t, uint32_t> NestedToDedup; // nested P -> 가장 가까운 dedup 조상 P
    std::vector<std::array<uint32_t, 2>> IndependentBodies; // 성분 번호, A/B 뒤의 예정 body 번호
    std::vector<uint32_t> MergedSmall; // 패치 노드는 있지만 임계 미만이어서 A에 남길 성분
    std::map<uint32_t, std::array<uint32_t, 3>> Joined; // 합류한 비-home 후보 -> {지배 joint, home 성분, body}
    std::map<uint32_t, std::vector<uint32_t>> HomeJoints; // 재귀속 후보별 home joint이며 root 강제 A는 빈 목록도 가능하다.
};
struct TriangleCounts
{
    std::vector<uint32_t> Original, Patch;
};
// 살아 있는 원본 잔여와 side 노드를 성분별로 세며 cap은 포함하지 않는다.
TriangleCounts CountTriangles(const std::vector<uint32_t>& comp, uint32_t componentCount,
    uint32_t originalCount, uint32_t patchCount, const std::vector<bool>& alive);
// dedup 또는 nested P 순서의 표와 선택적 독립 계획을 만들고 실패하면 사유만 반환한다.
Result Build(const Input& input);
// 그래프의 N+2*patch+side 노드를 패치별 양쪽 몸체 표로 옮기며 크기 오류는 거절한다.
std::vector<std::array<uint32_t, 2>> ToTriangleSideBody(
    const std::vector<uint32_t>& nodeBody, uint32_t originalCount, uint32_t patchCount);
// 희소 leader 몸체를 cap 업로드용 조밀 표로 옮기고 빈 칸은 MAX로 보존한다.
std::vector<std::array<uint32_t, 2>> ToLoopSideBody(
    const std::map<uint32_t, std::array<uint32_t, 2>>& loopBody);
}

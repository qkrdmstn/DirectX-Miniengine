#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

// D3D와 게시 코드에 의존하지 않는 요청 단위 성분 소유권 계산이다.
namespace ComponentOwnership
{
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
};
// 기본 dedup 또는 명시한 nested P 순서로 모든 표를 확정하고 실패하면 사유만 반환한다.
Result Build(const Input& input);
// 그래프의 N+2*patch+side 노드를 패치별 양쪽 몸체 표로 옮기며 크기 오류는 거절한다.
std::vector<std::array<uint32_t, 2>> ToTriangleSideBody(
    const std::vector<uint32_t>& nodeBody, uint32_t originalCount, uint32_t patchCount);
// 희소 leader 몸체를 cap 업로드용 조밀 표로 옮기고 빈 칸은 MAX로 보존한다.
std::vector<std::array<uint32_t, 2>> ToLoopSideBody(
    const std::map<uint32_t, std::array<uint32_t, 2>>& loopBody);
}

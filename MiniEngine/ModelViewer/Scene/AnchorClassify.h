#pragma once
#include "PostCutGraph.h"
#include <array>
#include <map>
#include "../../Model/SkinCpuData.h"
#include <string>
#include <utility>

// 절단 뒤 연결 성분을 관절 anchor로 A, B_i, 독립 조각으로 분류하는 진단 전용 순수 로직이다.
namespace AnchorClassify
{
// 위상 삼각형 번호별 지배 joint(노드 번호)와 rest 면적이며 모델당 한 번 만든다.
struct Cache
{
    std::vector<uint32_t> Joint;
    std::vector<float> Area;
};
struct Cut
{
    uint32_t Parent = UINT32_MAX, Child = UINT32_MAX;
    bool Valid = false; // P 뼈 구간과 평면의 교점이 있을 때만 참이다.
    float Point[2] = {}; // 교점의 평면 2D 좌표이며 CapSegments 끝점과 같은 좌표계이다.
    uint32_t ChildSide = 0; // 자식 joint가 놓인 반평면 번호(LoopComp 첨자와 같다)이다.
};
// loop leader별 cap 선분(2D 끝점 4개)이며 bad loop는 호출자가 미리 뺀다.
using LoopEdges = std::map<uint32_t, std::vector<std::array<float, 4>>>;
struct Result
{
    uint32_t RootJoint = UINT32_MAX, RootFallback = UINT32_MAX, A = UINT32_MAX;
    std::vector<std::pair<uint32_t, uint32_t>> B; // (P 부모 노드, 성분)이며 절단 loop에서 정한다.
    std::vector<std::pair<uint32_t, uint32_t>> Independent; // (성분, 삼각형 노드 수)
    std::vector<uint32_t> NotSeparated; // 교점을 감싼 loop가 없거나 쓸 자식 쪽 성분이 없는 P 부모 노드
    std::vector<std::array<uint32_t, 3>> Enclosed; // (P 부모 노드, 감싼 loop 수, 쓴 성분 수)
    std::vector<std::pair<uint32_t, uint32_t>> LegacyB; // 비교용 옛 규칙(자식 joint 지배 삼각형)의 B
    std::vector<uint32_t> LegacyNotSeparated, LegacyExcluded, LegacyShare; // 옛 규칙 결과와 root 성분 비율(%)
    uint32_t Comps = 0;
    std::vector<uint32_t> RootAnchorComps; // 요청한 진단에서만 root anchor 성분을 보존한다.
    std::vector<std::array<uint32_t, 4>> EnclosingLoops; // 진단용 (P, leader, 자식 성분, 부모 성분)
};
// 삼각형 세 정점 weight 합이 가장 큰 joint를 고르며 동점이면 낮은 팔레트 번호를 쓴다.
Cache BuildCache(const std::vector<SkinCpuSection>& sections, const std::vector<uint32_t>& jointNodes);
// 후보 집합 하나를 loop 기반으로 분류하며 입력이 어긋나면 invalid_argument를 던진다.
Result Classify(const Cache& cache, const std::vector<uint32_t>& parents,
    const std::vector<PostCutGraph::Triangle>& triangles, const PostCutGraph::Result& graph,
    const std::vector<Cut>& cuts, const LoopEdges& loops, bool explain = false);
// MAANCH 로그의 공통 필드 문자열을 만든다.
std::string Format(const Result& result);
}

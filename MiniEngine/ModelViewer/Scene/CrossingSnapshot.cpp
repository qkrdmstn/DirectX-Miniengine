#include "CrossingSnapshot.h"
#include "CrossingComponents.h"
#include "MeshComponent.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>

namespace Viewer
{
namespace CrossingSnapshot
{
namespace
{
    // 스키닝한 component-local 위치와 평면 부호 거리이다.
    struct SkinnedVertex
    {
        float Local[3];
        float Distance;
    };

    // Submit 상태를 위상 번호로 옮긴 삼각형 입력과 skin별 소유 section이다.
    struct StateMap
    {
        std::vector<CrossingComponents::TriangleInput> Inputs;
        std::vector<uint32_t> Owner; // skin -> component section, 없으면 UINT32_MAX
        std::vector<uint32_t> StateOfTopo; // 위상 번호 -> State 번호, 대응이 없으면 UINT32_MAX
        uint32_t Available = 0, StateTriangles = 0; // StateTriangles는 Submit과 같은 State 전체 삼각형 수
    };

    // 단조 시계의 현재 시각을 밀리초로 돌려준다.
    double NowMs()
    {
        // MSVC steady_clock은 QueryPerformanceCounter 기반이다.
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    // 원본 mesh 번호별 skin 번호를 센다. Submit과 같은 규칙이며 정적 mesh는 UINT32_MAX이다.
    std::vector<uint32_t> BuildSkinNumbers(const Model& model)
    {
        // mesh를 순서대로 훑으며 joint가 있는 mesh에만 다음 번호를 준다.
        std::vector<uint32_t> skinSections(model.m_NumMeshes, UINT32_MAX);
        const uint8_t* meshData = model.m_MeshData.get();
        uint32_t skin = 0;
        for (uint32_t s = 0; s < model.m_NumMeshes; ++s)
        {
            const auto& mesh = *reinterpret_cast<const Mesh*>(meshData);
            if (mesh.numJoints)
                skinSections[s] = skin++;
            meshData += sizeof(Mesh) + (mesh.numDraws - 1) * sizeof(Mesh::Draw);
        }
        return skinSections;
    }

    // 위상 표가 skin별 삼각형 수·정점 수와 맞는지 확인해 이후 인덱싱이 범위를 벗어나지 않게 한다.
    bool ValidateTopology(const Input& in, const Model& model, const WeldedEdgeTopology& topo)
    {
        // 입력과 모델 위상의 기본 일관성을 확인한다.
        const size_t sectionCount = in.Geometry->GetSections().size();
        const size_t skinCount = model.m_SkinCpuSections.size();
        if (!topo.Valid || in.Frames->size() != sectionCount || in.SkinSections->size() != sectionCount
            || topo.SectionFirstTriangle.size() != skinCount + 1 || topo.WeldIds.size() != skinCount
            || topo.Neighbors.size() != size_t(topo.SectionFirstTriangle.back()) * 3)
            return false;

        // skin마다 삼각형 구간과 용접 번호 수가 CPU 정점 복사본과 같은지 확인한다.
        for (size_t skin = 0; skin < skinCount; ++skin)
        {
            const auto& section = model.m_SkinCpuSections[skin];
            const uint32_t begin = topo.SectionFirstTriangle[skin], end = topo.SectionFirstTriangle[skin + 1];
            if (end < begin || section.Indices.size() / 3 != size_t(end - begin)
                || topo.WeldIds[skin].size() != section.size())
                return false;
        }
        return true;
    }

    // Submit draw마다 (SourceMesh, DrawId)로 위상 구간을 찾아 State 번호를 위상 번호로 옮긴다. 어긋나면 false이다.
    bool MapState(const Input& in, const Model& model, const WeldedEdgeTopology& topo, StateMap& map)
    {
        // 위상 번호 크기의 입력과 skin 소유 표를 준비한다.
        const auto& geometry = *in.Geometry;
        const size_t sectionCount = geometry.GetSections().size();
        const size_t skinCount = model.m_SkinCpuSections.size();
        map.Inputs.assign(topo.SectionFirstTriangle.back(), CrossingComponents::TriangleInput());
        map.Owner.assign(skinCount, UINT32_MAX);
        map.StateOfTopo.assign(topo.SectionFirstTriangle.back(), UINT32_MAX);
        map.Available = 0;

        // section과 draw를 Submit과 같은 순서로 훑는다.
        uint32_t first = 0;
        for (size_t s = 0; s < sectionCount; ++s)
        {
            const auto& mesh = geometry.GetMesh(s);
            const uint32_t sourceMesh = geometry.GetSections()[s].SourceMesh;
            const uint32_t skin = (*in.SkinSections)[s];
            for (uint32_t d = 0; d < mesh.numDraws; ++d)
            {
                // 빈 draw는 Submit처럼 State 번호를 쓰지 않는다.
                const uint32_t count = mesh.draw[d].primCount / 3;
                if (!mesh.draw[d].primCount)
                    continue;

                // 정적 section은 위상이 없으므로 번호만 건너뛴다.
                if (skin != UINT32_MAX)
                {
                    // 모델 위상의 draw 구간과 skin·삼각형 수가 어긋나면 무효로 본다.
                    const auto range = std::find_if(topo.DrawRanges.begin(), topo.DrawRanges.end(),
                        [&](const WeldedEdgeTopology::DrawRange& item) { return item.SourceMesh == sourceMesh && item.DrawId == d; });
                    if (skin >= skinCount || range == topo.DrawRanges.end() || range->SkinSection != skin
                        || range->TriangleCount != count)
                        return false;
                    const uint32_t base = topo.SectionFirstTriangle[skin] + range->LocalFirstTriangle;
                    if (base + count > topo.SectionFirstTriangle[skin + 1])
                        return false;

                    // State[first + t]를 위상 번호 base + t의 입력으로 옮기고 제거된 삼각형은 제외한다.
                    map.Owner[skin] = uint32_t(s);
                    for (uint32_t t = 0; t < count; ++t)
                    {
                        auto& item = map.Inputs[base + t];
                        item.State = in.State && first + t < in.State->size() ? (*in.State)[first + t] : 0;
                        item.Available = !(item.State & 0x80000000u);
                        map.Available += item.Available;
                        map.StateOfTopo[base + t] = first + t;
                    }
                }
                first += count;
            }
        }

        // 훑은 State 전체 삼각형 수를 보관하고, 소유 section이 없는 skin의 삼각형은 판정 대상에서 제외한다.
        map.StateTriangles = first;
        for (size_t skin = 0; skin < skinCount; ++skin)
        {
            if (map.Owner[skin] != UINT32_MAX)
                continue;
            for (uint32_t t = topo.SectionFirstTriangle[skin]; t < topo.SectionFirstTriangle[skin + 1]; ++t)
                map.Inputs[t].Available = false;
        }
        return true;
    }

    // 제출 프레임으로 소유 skin의 모든 정점을 스키닝하고 평면 부호 거리를 구한다. joint 번호가 범위를 벗어나면 false이다.
    bool SkinVertices(const Input& in, const Model& model, const StateMap& map,
        std::vector<std::vector<SkinnedVertex>>& vertices, size_t& vertexBytes)
    {
        // skin별 결과 저장소를 준비한다.
        const size_t skinCount = model.m_SkinCpuSections.size();
        vertices.assign(skinCount, std::vector<SkinnedVertex>());
        vertexBytes = 0;
        for (size_t skin = 0; skin < skinCount; ++skin)
        {
            if (map.Owner[skin] == UINT32_MAX)
                continue;
            const auto& section = model.m_SkinCpuSections[skin];
            const auto& frame = (*in.Frames)[map.Owner[skin]];
            vertices[skin].resize(section.size());
            vertexBytes += vertices[skin].capacity() * sizeof(SkinnedVertex);
            for (size_t v = 0; v < section.size(); ++v)
            {
                // weight 합으로 정규화한 팔레트 변환을 PreparePoseCS와 같은 식으로 섞는다.
                const auto& vertex = section[v];
                Math::Vector4 skinned(Math::kZero);
                uint32_t sum = 0;
                for (uint32_t weight : vertex.Weights)
                    sum += weight;
                for (uint32_t j = 0; j < 4; ++j)
                {
                    if (!vertex.Weights[j])
                        continue;
                    const uint32_t joint = section.StartJoint + vertex.Joints[j];
                    if (joint >= model.m_NumJoints)
                        return false;
                    skinned = skinned + (in.Joints[joint].posXform
                        * Math::Vector4(vertex.Position[0], vertex.Position[1], vertex.Position[2], 1))
                        * (float(vertex.Weights[j]) / std::max(sum, 1u));
                }

                // section 프레임을 적용한 local 위치와 정규화하지 않은 평면 거리를 저장한다.
                const Math::Vector3 local(frame * skinned);
                auto& out = vertices[skin][v];
                out.Local[0] = float(local.GetX());
                out.Local[1] = float(local.GetY());
                out.Local[2] = float(local.GetZ());
                out.Distance = float(Math::Dot(in.Plane.WorldPlane, Math::Vector4(local, 1)));
            }
        }
        return true;
    }

    // 삼각형별 교차 종류와 선분의 사각형 겹침을 판정하고 종류별 집계를 올린다. 인덱스가 범위를 벗어나면 false이다.
    bool ClassifySigns(const Input& in, const Model& model, const WeldedEdgeTopology& topo, StateMap& map,
        const std::vector<std::vector<SkinnedVertex>>& vertices, Result& r)
    {
        // 평면 투영은 WorldToPlane의 X·Z 행이다.
        const auto& toPlane = in.Plane.WorldToPlane;
        const std::array<Math::Vector4, 4> columns = { toPlane.GetX(), toPlane.GetY(), toPlane.GetZ(), toPlane.GetW() };
        std::array<float, 4> projectU, projectV;
        for (size_t k = 0; k < 4; ++k)
        {
            projectU[k] = float(columns[k].GetX());
            projectV[k] = float(columns[k].GetZ());
        }
        const auto toRect = [&](const CrossingComponents::Position& p)
        {
            // 선분 끝점을 평면 공간의 XZ로 옮긴다.
            const Math::Vector4 planePoint = toPlane * Math::Vector4(p[0], p[1], p[2], 1);
            return CrossingComponents::PlanePoint{ float(planePoint.GetX()), float(planePoint.GetZ()) };
        };

        // 소유 skin의 사용 가능한 삼각형만 훑는다.
        for (size_t skin = 0; skin < model.m_SkinCpuSections.size(); ++skin)
        {
            if (map.Owner[skin] == UINT32_MAX)
                continue;
            const auto& indices = model.m_SkinCpuSections[skin].Indices;
            const auto& points = vertices[skin];
            const uint32_t base = topo.SectionFirstTriangle[skin];
            for (size_t t = 0; t < indices.size() / 3; ++t)
            {
                auto& item = map.Inputs[base + t];
                if (!item.Available)
                    continue;

                // 세 꼭짓점의 위치와 거리로 기하 선분을 만든다.
                const uint32_t a = indices[t * 3], b = indices[t * 3 + 1], c = indices[t * 3 + 2];
                if (a >= points.size() || b >= points.size() || c >= points.size())
                    return false;
                const std::array<CrossingComponents::Position, 3> p = {
                    CrossingComponents::Position{ points[a].Local[0], points[a].Local[1], points[a].Local[2] },
                    CrossingComponents::Position{ points[b].Local[0], points[b].Local[1], points[b].Local[2] },
                    CrossingComponents::Position{ points[c].Local[0], points[c].Local[1], points[c].Local[2] } };
                const auto segment = CrossingComponents::BuildCrossingSegment(p,
                    { points[a].Distance, points[b].Distance, points[c].Distance }, projectU, projectV);
                item.Class = segment.Class;
                item.GpuEmitted = segment.GpuEmitted;

                // 교차 선분만 사용자 사각형과의 구간 겹침을 검사한다.
                if (CrossingComponents::IsCrossing(segment.Class))
                    item.InRect = CrossingComponents::SegmentOverlapsRect(toRect(segment.Enter), toRect(segment.Exit),
                        in.Plane.HalfWidth, in.Plane.HalfHeight, 1e-5f);

                // 종류별 집계를 올린다.
                using Class = CrossingComponents::TriangleClass;
                r.Crossing += CrossingComponents::IsCrossing(segment.Class);
                r.Strict += segment.Class == Class::StrictSplit;
                r.OnEdge += segment.Class == Class::OnPlanePositive || segment.Class == Class::OnPlaneNegative;
                r.Touch += segment.Class == Class::VertexTouch;
                r.Coplanar += segment.Class == Class::Coplanar;
                r.Invalid += segment.Class == Class::Invalid;
            }
        }
        return true;
    }

    // 제출과 같은 section 마스크로 기존 weight 패치와 겹치는 삼각형을 표시한다. 크기가 어긋나면 false이다.
    bool SelectWeights(const Input& in, const Model& model, const WeldedEdgeTopology& topo, StateMap& map,
        Result& r, size_t& weightPeak)
    {
        // 마스크가 없거나 section 수가 다르면 겹침을 알 수 없다.
        const auto& geometry = *in.Geometry;
        r.OverlapKnown = in.Masks && in.Masks->size() == geometry.GetSections().size();
        weightPeak = 0;
        for (size_t skin = 0; skin < model.m_SkinCpuSections.size() && r.OverlapKnown; ++skin)
        {
            if (map.Owner[skin] == UINT32_MAX)
                continue;
            const auto& mask = (*in.Masks)[map.Owner[skin]];
            const uint32_t palette = geometry.GetMesh(map.Owner[skin]).numJoints;
            if (mask.size() != palette)
            {
                r.OverlapKnown = false;
                break;
            }

            // CPU skin 정점의 joint와 weight를 선택 함수 입력으로 바꾼다.
            const auto& section = model.m_SkinCpuSections[skin];
            std::vector<CrossingComponents::SkinVertex> skinVertices(section.size());
            for (size_t v = 0; v < section.size(); ++v)
                for (size_t k = 0; k < 4; ++k)
                {
                    skinVertices[v].Joints[k] = section[v].Joints[k];
                    skinVertices[v].Weights[k] = float(section[v].Weights[k]);
                }
            std::vector<std::array<uint32_t, 3>> triangles(section.Indices.size() / 3);
            for (size_t t = 0; t < triangles.size(); ++t)
                triangles[t] = { section.Indices[t * 3], section.Indices[t * 3 + 1], section.Indices[t * 3 + 2] };

            // 선택 결과 크기를 확인한 뒤 위상 번호의 입력에 옮긴다.
            const auto selected = CrossingComponents::BuildWeightSelectedTriangles(skinVertices, triangles, palette, mask);
            if (selected.size() != triangles.size())
                return false;
            const uint32_t base = topo.SectionFirstTriangle[skin];
            for (size_t t = 0; t < selected.size(); ++t)
            {
                map.Inputs[base + t].WeightSelected = selected[t] && map.Inputs[base + t].Available;
                r.WeightSelected += map.Inputs[base + t].WeightSelected ? 1u : 0u;
            }
            weightPeak = std::max(weightPeak, skinVertices.capacity() * sizeof(CrossingComponents::SkinVertex)
                + triangles.capacity() * sizeof(std::array<uint32_t, 3>) + selected.capacity());
        }
        return true;
    }

    // 교차 삼각형을 용접 변 인접으로 묶고 성분별 선택 여부와 추가 삼각형 수를 집계한다.
    // stateBits가 있으면 선택된 성분의 사용 가능한 삼각형을 State 번호 비트로 함께 기록한다.
    void AggregateComponents(const WeldedEdgeTopology& topo, const StateMap& map, Result& r, size_t& componentBytes,
        std::vector<uint32_t>* stateBits)
    {
        // State 번호 비트열을 0으로 준비한다.
        if (stateBits)
            stateBits->assign((size_t(map.StateTriangles) + 31) / 32, 0u);

        // 성분을 만들고 성분 저장소의 대략적 용량을 센다.
        uint32_t invalidFromBuilder = 0;
        const auto comps = CrossingComponents::BuildCrossingComponents(topo, map.Inputs, &invalidFromBuilder);
        componentBytes = comps.capacity() * sizeof(CrossingComponents::Component);

        // 성분별 선택 결과를 합산한다.
        for (const auto& comp : comps)
        {
            componentBytes += comp.Triangles.capacity() * sizeof(uint32_t);
            r.InRect += comp.AnyInRect;
            r.OverlapPatch += comp.AnyWeightOverlap;
            r.SelectedComps += comp.Selected;
            r.AddTris += comp.Selected ? comp.AddTris : 0;
            r.Emitted += comp.EmittedSegments;

            // 선택된 성분의 삼각형을 위상 번호에서 State 번호로 되옮겨 비트를 켠다.
            if (!stateBits || !comp.Selected)
                continue;
            for (uint32_t topoTriangle : comp.Triangles)
            {
                if (topoTriangle >= map.StateOfTopo.size() || !map.Inputs[topoTriangle].Available)
                    continue;
                const uint32_t at = map.StateOfTopo[topoTriangle];
                if (at != UINT32_MAX && (at >> 5) < stateBits->size())
                    (*stateBits)[at >> 5] |= 1u << (at & 31);
            }
        }
        r.Comps = uint32_t(comps.size());
    }
}

// 상태를 바꾸지 않고 준비 pose·제거 상태를 복사해 Submit 이전 요청의 입력을 만든다.
bool CaptureFromComponent(const MeshComponent& source, const MeshCutting::CutPlaneData& localPlane,
    OwnedInput& output)
{
    // 준비된 pose와 geometry가 없거나 생성된 geometry면 Submit과 같이 대상이 아니다.
    const auto* joints = source.GetPreparedJoints();
    const auto* nodes = source.GetPreparedNodes();
    const auto* geometryPtr = source.GetGeometry().get();
    if (!joints || !nodes || !geometryPtr || geometryPtr->IsGenerated() || !geometryPtr->GetSource())
        return false;
    const auto& geometry = *geometryPtr;

    // section별 skin 번호와 제출 프레임을 Submit과 같은 식으로 구한다.
    const auto skinNumbers = BuildSkinNumbers(*geometry.GetSource());
    const Math::Matrix4 sourceInverse = Math::Invert(Math::Matrix4(source.GetDeformBinding().SourceFrame.ToAffine()));
    output.Frames.clear();
    output.SkinSections.clear();
    output.Masks.clear();
    for (size_t s = 0; s < geometry.GetSections().size(); ++s)
    {
        output.SkinSections.push_back(skinNumbers.at(geometry.GetSections()[s].SourceMesh));
        output.Frames.push_back(sourceInverse * nodes[geometry.GetMesh(s).meshCBV]);
        output.Masks.emplace_back(geometry.GetMesh(s).numJoints, 0u);
    }

    // 제거 상태를 복사하고 뷰가 소유 저장소를 가리키게 한다.
    const auto* triangleMask = source.GetTriangleMask();
    output.State = triangleMask ? triangleMask->Pending : std::vector<uint32_t>{};
    output.View = {};
    output.View.Geometry = &geometry;
    output.View.Joints = joints;
    output.View.Frames = &output.Frames;
    output.View.SkinSections = &output.SkinSections;
    output.View.Plane = localPlane;
    output.View.State = &output.State;
    output.View.Masks = &output.Masks;
    return true;
}

// 전체 skin 정점의 부호와 교차 성분을 계산하며 위상이나 번호 대응이 무효면 Valid=false이다.
// stateBits를 주면 선택 성분의 State 번호 비트를 함께 내보내고, 무효이면 비운다.
Result Analyze(const Input& in, std::vector<uint32_t>* stateBits)
{
    // 입력과 모델, 위상 표의 일관성을 먼저 확인한다.
    Result r;
    const double start = NowMs();
    if (stateBits)
        stateBits->clear();
    if (!in.Geometry || !in.Joints || !in.Frames || !in.SkinSections || !in.Geometry->GetSource())
        return Result();
    const Model& model = *in.Geometry->GetSource();
    const auto& topo = model.m_WeldedEdgeTopology;
    if (!ValidateTopology(in, model, topo))
        return Result();

    // Submit 상태를 위상 번호의 입력으로 옮긴다.
    StateMap map;
    if (!MapState(in, model, topo, map))
        return Result();
    r.Tris = topo.SectionFirstTriangle.back();
    r.Available = map.Available;

    // 제출 프레임으로 모든 정점을 스키닝한다.
    const double skinStart = NowMs();
    std::vector<std::vector<SkinnedVertex>> vertices;
    size_t vertexBytes = 0;
    if (!SkinVertices(in, model, map, vertices, vertexBytes))
        return Result();
    r.MsSkin = NowMs() - skinStart;

    // 삼각형별 평면 부호와 사각형 겹침을 판정한다.
    const double signStart = NowMs();
    if (!ClassifySigns(in, model, topo, map, vertices, r))
        return Result();
    r.MsSign = NowMs() - signStart;

    // 기존 weight 패치와 겹치는 삼각형을 표시한다.
    const double weightStart = NowMs();
    size_t weightPeak = 0;
    if (!SelectWeights(in, model, topo, map, r, weightPeak))
        return Result();
    r.MsWeight = NowMs() - weightStart;

    // 교차 성분을 만들고 집계한다.
    const double bfsStart = NowMs();
    size_t componentBytes = 0;
    AggregateComponents(topo, map, r, componentBytes, stateBits);
    r.MsBfs = NowMs() - bfsStart;

    // 임시 저장소의 대략적 용량을 합산하고 전체 시간을 닫는다.
    r.Bytes = map.Inputs.capacity() * sizeof(CrossingComponents::TriangleInput) + vertexBytes + weightPeak
        + topo.SectionFirstTriangle.back() + componentBytes;
    r.Valid = true;
    r.MsTotal = NowMs() - start;
    return r;
}

// request·attempt와 결과를 MACOMP 한 줄로 만든다.
std::string FormatLine(uint64_t request, uint32_t attempt, const Result& r)
{
    // 고정 형식의 한 줄을 만든다.
    char line[512];
    std::snprintf(line, sizeof(line),
        "MACOMP request=%llu attempt=%u valid=%u tris=%u available=%u crossing=%u strict=%u onEdge=%u touch=%u "
        "coplanar=%u invalid=%u comps=%u inRect=%u overlapPatch=%u selectedComps=%u addTris=%u emitted=%u "
        "ms_skin=%.3f ms_sign=%.3f ms_weight=%.3f ms_bfs=%.3f ms_total=%.3f bytes=%zu overlapKnown=%u\n",
        static_cast<unsigned long long>(request), attempt, r.Valid ? 1u : 0u, r.Tris, r.Available, r.Crossing,
        r.Strict, r.OnEdge, r.Touch, r.Coplanar, r.Invalid, r.Comps, r.InRect, r.OverlapPatch, r.SelectedComps,
        r.AddTris, r.Emitted, r.MsSkin, r.MsSign, r.MsWeight, r.MsBfs, r.MsTotal, r.Bytes, r.OverlapKnown ? 1u : 0u);
    return line;
}
}
}

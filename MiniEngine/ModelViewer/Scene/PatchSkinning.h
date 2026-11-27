#pragma once
#include "Model.h"
#include <vector>
#include <array>
#include <functional>

class GeometryRevision;
struct GeometryBuffers;

namespace Viewer
{
    // 패치 skin 생성의 root signature와 PSO만 멱등적으로 준비한다.
    void PreparePatchSkinPipeline();

    // 확장 skin 정점(Flags 0x200)의 배치: 정점 끝(Stride)에서 거꾸로 센 바이트 거리다.
    //   -96 끝점 보간 종류(uint: 0 없음, 1 내부 교점, 2 실제 분리 rim, 3 cap) | -92 보간 t(float)
    //   -88 끝점0 36B | -52 끝점1 36B | -16 기존 joints+weights
    //   끝점 36B = 위치 12 + 법선 4 | 탄젠트 4(+16) | joints 8(+20) | weights 8(+28)
    constexpr uint32_t kSkinExtFlag = 0x200;
    constexpr uint32_t kSkinExtSize = 80;
    constexpr uint32_t kSkinExtInternal = 96;
    constexpr uint32_t kSkinExtT = 92;
    constexpr uint32_t kSkinExtEndpoint0 = 88;
    constexpr uint32_t kSkinEndpointSize = 36;
    constexpr uint32_t kSkinEndpointTangent = 16;
    constexpr uint32_t kSkinEndpointJoints = 20;
    constexpr uint32_t kSkinEndpointWeights = 28;

    struct PatchSkinVertices
    {
        // Flags kSkinExtFlag: 말미 skin 앞 kSkinExtSize 바이트는 내부 표시/t와 원본 끝점 두 개다.
        std::vector<uint8_t> DiagnosticSkin; // 게시 진단용 최종 skin readback 사본이다.
        ByteAddressBuffer Data;
        uint32_t Flags = 0, Stride = 0;
        std::vector<Math::BoundingSphere> BindBounds;

        // 남은 길이 재분배(LW-2b) 계수: 0 재분배, 1 경계 유지, 2 합 0 폴백, 3 폴백 본 없음 유지, 4 비가역 유지, 5 변화 없음(재분배 대상 weight 없음), 6 법선 행렬 비가역이라 법선·탄젠트만 유지(LW-2c).
        // 7은 재분배로 법선 비트가 실제로 바뀐 수(LW-2c)이다. 8..15는 같은 순서의 끝점 레코드 계수이다(LW-3, 끝점 한 개를 한 건으로 센다).
        // LengthEnabled는 재분배 경로가 실제로 켜졌는지(표·플래그 크기가 맞는지)를 나타낸다.
        uint32_t LengthCounters[16] = {};
        bool LengthEnabled = false;
    };

    struct PatchSkinSnapshot
    {
        uint32_t AttachNode = UINT32_MAX;
        uint32_t MeshNode = UINT32_MAX; // 공통 N을 제공한 실제 추출 section의 meshCBV다.
        uint64_t SourceRevision = 0;
        Math::Matrix4 SourceFrame{ Math::kIdentity };
        bool SourceFrozen = false;
        Math::Matrix4 AttachAtCut{ Math::kIdentity };
        Math::Matrix4 MeshNodeAtCut{ Math::kIdentity };
        std::vector<Joint> JointsAtCut;
        std::vector<uint8_t> Frozen;
        bool SkinningAllowed = true;
        bool AnimFollow = false;                // 몸통 쪽 조각이 고정 joint의 애니메이션을 따를 수 있는지(AF-2a).
        std::vector<Math::Matrix4> AnimOffset;  // 고정 joint k의 O_k(AF-2a). 고정이 아닌 joint는 항등이다.
        std::vector<float> LengthBlendRatio;    // LB: A 팔레트별 P=r_P, 자손=0, 나머지=1. 재절단은 값 복사로 승계한다.
    };

    // 렌더 연결 전까지 조각의 skin 입력과 section별 유효 정점 범위를 함께 보관한다.
    struct PatchSkinPublication
    {
        struct Section
        {
            uint32_t FirstVertex, VertexCount;
        };
        struct RimCapPair
        {
            uint32_t Rim, Cap; // Data 정점 번호이며 누락 cap은 UINT32_MAX다.
            float DistanceAtCut; // t_cut Data에서 rim과 가장 가까운 cap 사이 거리(m).
            float BindPosition[3]; // rim의 K 슬롯 bind 위치(옵션 0의 K 위치 = K 프레임 · bind, AF-4 그루터기 추종 진단).
        };
        std::vector<RimCapPair> RimCapPairs;
        uint32_t Rims2 = 0, Caps3 = 0, FallbackK = 0; // AF-4: 끝점 보간 rim·cap 수와 옵션 1에서 K로 남은 rim·cap 수.
        PatchSkinSnapshot Snapshot;
        PatchSkinVertices Vertices;
        std::vector<Section> Sections;
        uint32_t VertexCount = 0;
        const char* Side = "D5";
    };

    // RS-2b 진단 전용: 요청 시점 N과 팔레트 전체의 posXform이다.
    struct RecutCheckInput
    {
        Math::Matrix4 Node{ Math::kIdentity };
        std::vector<Math::Matrix4> Palette;
        std::vector<Math::Matrix3> NormalPalette; // 혼합 위치 행렬을 역전치하지 않고 실제 법선을 보관한다.
    };

    // 재절단 skin 생성의 정점 구성과 readback 비용이다.
    struct RecutSkinStats
    {
        uint32_t Vertices = 0, Copied = 0, K = 0, BadK = 0, BadParent = 0;
        double ReadbackMs = 0;
        uint32_t CopyMismatch = 0;                 // RS-2b: 부모 레코드와 바이트가 다른 복사 정점 수.
        float KPositionMax = 0, KNormalMaxDeg = 0; // RS-2b: K 정점 위치 최대 오차(component-local)와 법선 각도 최대(도).
        uint32_t Skipped = 0;                      // RS-2b: 결과의 끝점 보간 종류 1(내부 교점) 정점 수.
        float CopiedSkinMax = 0, KFrameDiff = 0;   // RS-2b: 복사 정점 독립 스키닝 최대 오차(local)와 kFrame 대 N·palette[K] 최대 성분 차이.
        uint32_t SkippedRim = 0, SkippedCap = 0;   // AF-4: 결과의 끝점 보간 종류 2(rim)·3(cap) 정점 수.
        uint32_t Endpoint = 0;                     // AF-5: 새 split·cap 정점 중 끝점 레코드를 쓴 수(K - Endpoint는 K 폴백).
        float EndpointSplitMax = 0, EndpointCapMax = 0; // AF-5: 끝점 정점의 요청 시점 팔레트 스키닝·t 보간 위치와 구운 위치의 최대 오차(local).
        uint32_t FallbackInternal = 0, FallbackRange = 0, FallbackSection = 0; // AF-5: K 폴백 사유(끝점 internal ≠ 0, 끝점 범위 밖·잘못된 출처, cap의 다중 section). RS-2b 진단에서만 센다.
        bool Checked = false;                      // RS-2b: 진단 검증을 실제로 수행했는지.
    };

    // 부모 skin과 재절단 결과로 자식 skin publication을 만든다(PatchSkinRecutCS). 완료까지 기다려 부모·결과 buffer를 잡지 않는다.
    bool BuildRecutPatchSkinVertices(const PatchSkinPublication& parent, const GeometryBuffers& cutResult,
        const Math::Matrix4& kFrame, PatchSkinPublication& out, RecutSkinStats* stats = nullptr, const RecutCheckInput* check = nullptr);

    // -patch-anim-follow 옵션(기본 1)을 최초 호출에서 한 번만 읽어 반환한다.
    bool PatchAnimFollowEnabled();

    // -patch-length-weights 옵션을 최초 호출에서 한 번만 읽어 반환한다(0 끔, 1 자손만, 2 자손+P 비율).
    int PatchLengthWeightsMode();

    // -patch-length-blend 옵션(기본 0)을 한 번 읽고 LW와의 동시 사용을 거부한다.
    bool PatchLengthBlendEnabled();

    // 잘린 본 P_i의 선택 선분 snapshot이다(NodeId는 유효 부모, 교점과 joint 위치는 월드 공간).
    struct RemainLengthCut
    {
        uint32_t NodeId = UINT32_MAX, ChildNodeId = UINT32_MAX;
        Math::Vector3 Intersection{ Math::kZero };
    };

    // A 조각 팔레트 joint별 남은 길이 비율, 소속 P_i, 자손 여부다.
    // 크기는 JointsAtCut.size()와 같고, 섹션 중복 항목도 같은 값을 갖는다.
    // CutRoot는 cuts 배열의 0 기반 인덱스이며 소속이 없으면 -1이다. Descendant는 P_i의 자손(P_i 제외)이면 1이다.
    struct RemainLengthTable
    {
        std::vector<float> Ratio;
        std::vector<int> CutRoot;
        std::vector<uint8_t> Descendant;
        std::vector<int> Fallback; // 합 0 폴백용 같은 section 범위의 P_i 팔레트 인덱스(없으면 -1)
    };

    // P_i의 자손은 0, P_i는 r_P, 나머지는 1로 모드와 무관한 팔레트별 비율 표를 만든다.
    // jointNodes는 팔레트 순서의 NodeId, nodeGroups는 BuildCutBodyGroups의 노드 소속(0=A, i=B_i)이다.
    RemainLengthTable BuildRemainLengthTable(const std::vector<RemainLengthCut>& cuts,
        const std::vector<Math::Vector3>& positions, const std::vector<uint32_t>& jointNodes,
        const std::vector<uint32_t>& nodeGroups);

    // 패치 꼭짓점(추출 정점 번호 = 삼각형*3+corner)별로 원본에 남는 삼각형과 위치를 공유하면 1인 경계 플래그 표를 만든다.
    // patchTriangles는 패치 삼각형의 전역 번호, previousState는 기존 제거 상태(비어 있을 수 있다), sectionNodes는 section별 mesh node 행렬이다.
    std::vector<uint32_t> BuildPatchBoundaryFlags(const GeometryRevision& source,
        const std::vector<uint32_t>& patchTriangles, const std::vector<uint32_t>& previousState,
        const std::vector<Math::Matrix4>& sectionNodes);

    // 현재 팔레트의 고정 본을 부착 노드 상대 pose로 바꾸고 강체 슬롯 K를 덧붙인다.
    // animFollow가 켜지고 snapshot.AnimFollow와 애니메이션 입력이 있으면 고정 본은 C(t)·A_k(t)·O_k를 쓴다.
    void BuildPatchPalette(const PatchSkinSnapshot& snapshot, const Joint* currentJoints,
        const Math::Matrix4* currentNodes, std::vector<Joint>& out,
        const Joint* animJoints = nullptr, const Math::Matrix4* animNodes = nullptr, bool animFollow = false);

    // LB 위치·법선 식과 절단 시점 항등성, 행렬식 및 법선 유효성을 CPU에서 검사한다.
    std::string CheckLengthBlendPalette(const PatchSkinSnapshot& snapshot, const std::vector<Joint>& palette,
        const Math::Matrix4* nodes, const Joint* animJoints, const Math::Matrix4* animNodes,
        const char* side, int frame);

    // 원본 revision과 추출 출처를 이용해 조각의 skin VB를 만들고 GPU 완료 후 반환한다.
    // lengthTable이 있으면 lengthMeshes(piece.Meshes 번호, A 조각 section의 SourceMesh)에 속한 mesh의 복사 정점만
    // boundaryProvider가 주는 경계 플래그로 비경계 정점의 weight와 bind 위치를 남은 길이 비율로 재분배한다(검증이 통과한 뒤에만 호출).
    bool BuildPatchSkinVertices(const GeometryRevision& source, ByteAddressBuffer& triangleSources,
        const GeometryBuffers& piece, const PatchSkinSnapshot& snapshot, PatchSkinVertices& out,
        const std::vector<std::array<uint32_t, 2>>& triangleBodies,
        const RemainLengthTable* lengthTable = nullptr, const std::vector<uint32_t>* lengthMeshes = nullptr,
        const std::function<const std::vector<uint32_t>*()>& boundaryProvider = nullptr);
}

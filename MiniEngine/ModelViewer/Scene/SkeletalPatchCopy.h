#pragma once
#include "Scene.h"
#include "SegmentJointSelection.h"
#include "SkeletalPhysicsSystem.h"
#include "ReadbackBuffer.h"
#include "SkeletalBoundaryChecks.h"
#include "PatchSkinning.h"
#include "CrossingSnapshot.h"
#include "PostCutGraph.h"
#include "AnchorClassify.h"
#include "CollisionDebugDraw.h"
#include "ComponentOwnership.h"
#include "../../MeshCutting/Geometry/CutPlane.h"

namespace Viewer
{
    // 시작 시 스켈레탈 절단의 root signature와 PSO만 멱등적으로 준비한다.
    void PrewarmSkeletalCutPipelines();

    enum class SkeletalJointMode { Rig, Parent, Influence };
    // 모델 pose와 컴포넌트 section을 순수 선택 함수의 입력으로 바꾼다.
    SegmentJointSelection SelectSegmentJoint(const ModelInstance& pose, const MeshComponent& component,
        const SceneTransform& owner, const MeshCutting::CutPlaneData& plane, const ForcedSingleP* forced = nullptr);
    // 각 skin 모델의 골격에서 두 segment와 말단의 진단 평면을 배치한다.
    bool BuildSkeletalPatchDiagnosticPlane(const Scene& scene, uint32_t index, MeshCutting::CutPlaneData& plane);

    // break 진단과 시연의 기존 case 평면을 현재 pose에서 구성한다.
    MeshCutting::CutPlaneData BuildSkeletalBreakPlane(const GameObject& object, uint32_t index);

    // 두 node 사이의 지정 비율 위치에서 본 방향을 법선으로 하는 절단 평면을 구성한다.
    MeshCutting::CutPlaneData BuildSkeletalBonePlane(const GameObject& object, uint32_t node, uint32_t child, float fraction = 0.5f);

    struct SkeletalPatchResult
    {
        uint32_t PatchTriangles = 0;
    };

    struct SkeletalPatchBuffers
    {
        struct BoundarySkin
        {
            uint32_t Joints[4];
            uint16_t Weights[4];
        };
        std::shared_ptr<GeometryBuffers> Geometry;
        ByteAddressBuffer TriangleSources; // section, draw, triangle; 12 bytes per triangle
        ByteAddressBuffer LocalBounds; // 선택 수 0, 예약 영역 4..11(항상 0), local AABB 12..32, source world X min/max 36..40
        float SourceWorldWidth = 0;
        std::vector<uint32_t> Triangles;
        std::vector<std::array<uint32_t, 2>> IslandSources; // skin CPU section, section 로컬 삼각형
        std::string GraphFailure; // 진단 또는 소유권 입력 준비 실패 사유
        std::vector<PostCutGraph::Triangle> GraphTriangles; // 진단 또는 소유권 입력의 제출 상태와 패치 부호
        IslandLabels Islands; // snapshot 수집 뒤 재라벨하여 GPU 분류에 사용한다.
        struct CutCrossing
        {
            uint32_t Root = UINT32_MAX, Child = UINT32_MAX, ChildSide = 0;
            Math::Vector3 Point = Math::Vector3(Math::kZero);
            bool Valid = false;
        };
        std::vector<CutCrossing> Crossings; // 몸체 i+1의 제출 포즈 선분 snapshot이다.
        std::vector<CutCrossing> NestedCrossings; // 진단 또는 소유권 입력용 중첩 후보 교점이며 둘 다 꺼지면 비어 있다.
        std::vector<BoundaryVertex> Boundary; // 진단에서만 채우는 C 시점 바깥 경계 정점
        std::vector<BoundarySkin> BoundarySkins;
        std::vector<uint32_t> PreviousState; // 제출 시점의 기존 제거 상태(경계 플래그용, LW 옵션이 켜진 때만 채운다)
    };

    // 단일 제출 작업이다. 호출자는 UpdateFrame/Finish 후 component-local 평면을 전달한다.
    class SkeletalPatchJob
    {
    public:
        // 제출 자원이 GPU에서 해제될 때까지 수명을 보장한다.
        ~SkeletalPatchJob();
        // component-local 평면과 section 마스크 또는 P 집합의 자손 팔레트 합집합으로 추출한다.
        bool Submit(const MeshComponent& source, const MeshCutting::CutPlaneData& plane,
            const std::vector<std::vector<uint32_t>>& mask, const Math::Matrix4& world,
            uint32_t node = UINT32_MAX, bool diagnostic = false, bool influence = false,
            const std::vector<NodeId>& parents = {}, uint32_t child = UINT32_MAX,
            const std::vector<uint32_t>& unionRoots = {},
            const std::vector<uint32_t>& unionChildren = {});
        // 확대된 실제 복사본 평면으로 제출 포즈의 부호를 예측하고 진단 표만 보관한다.
        void DiagnoseIslands(SkeletalPatchBuffers& patch, const MeshCutting::CutPlaneData& plane,
            float offset, bool positiveA, const std::string& modelName);
        // fence 완료 후 카운터·로컬 경계와 GPU 출력을 수집하고 진단 모드에서 CPU 기준과 비교한다.
        bool Poll(SkeletalPatchResult& result, std::shared_ptr<SkeletalPatchBuffers>& patch);
        // 이전 작업을 무효화하고 제출 자원의 GPU 사용 완료를 보장한다.
        void Cancel();
        // 완료된 GPU 선택을 로깅에만 사용한다.
        uint32_t SelectedNode() const
        {
            // 추출과 같은 제출의 NodeId이다.
            return m_Node;
        }
        // 자동 진단이 완료 전에 다음 지역을 제출하지 않도록 상태를 읽는다.
        bool IsPending() const { return m_Fence != 0; }
    private:
        // 한 번의 진단에서 부호와 oracle 입력 및 거리 비교 결과를 공유한다.
        struct IslandDiagnosticState
        {
            std::vector<std::vector<int8_t>> Signs;
            std::vector<std::vector<float>> CpuDistances;
            std::vector<uint32_t> Frames;
            std::vector<uint32_t> JointGroups;
            bool CompareIslands = false;
            bool DistanceMatch = false;
        };
        // 제출 포즈의 패치 정점 부호와 비교용 거리를 준비한다.
        void PrepareIslandSigns(SkeletalPatchBuffers& patch, const MeshCutting::CutPlaneData& plane,
            float offset, IslandDiagnosticState& state);
        // 원본 삼각형의 미계산 정점을 재스키닝하여 부호를 공유한다.
        void PrepareIslandTriangleSigns(const std::array<uint32_t, 2>& source,
            const MeshCutting::CutPlaneData& plane, float offset, IslandDiagnosticState& state);
        // GPU 거리와 셀을 CPU 부호에 대조한다.
        void CompareIslandDistances(SkeletalPatchBuffers& patch, const MeshCutting::CutPlaneData& plane,
            float offset, IslandDiagnosticState& state);
        // 투표 그룹과 기본 및 중첩 교차 snapshot을 준비한다.
        void PrepareIslandCrossings(SkeletalPatchBuffers& patch, const MeshCutting::CutPlaneData& plane,
            float offset, IslandDiagnosticState& state);
        // CPU oracle 결과를 패치와 작업에 보관한다.
        void LabelIslandOracle(SkeletalPatchBuffers& patch, IslandDiagnosticState& state);
        // GPU 전용 회수 표를 검증하고 완성된 섬 표만 채택한다.
        bool BuildIslandsFromGpu(SkeletalPatchBuffers& patch);
        // 확정된 섬 표로 원본 상태와 패치 반평면 표를 준비한다.
        void PrepareIslandGraph(SkeletalPatchBuffers& patch, const MeshCutting::CutPlaneData& plane,
            float offset, IslandDiagnosticState& state);
        // GPU root와 번호 및 투표를 비교하여 mirror 채택을 판단한다.
        void CompareIslandGpu(SkeletalPatchBuffers& patch, IslandDiagnosticState& state);
        // 최종 섬 표의 요약과 상세 진단을 출력한다.
        void LogIslandDiagnostics(SkeletalPatchBuffers& patch, bool positiveA, const std::string& modelName);
        friend class SkeletalPatchCopy; // 분류는 소비 승인된 job 표만 참조한다.
        bool m_ClassifyGpuReady = false;
        // 같은 제출 명령에서 저장한 입력과 출처를 CPU 기준 함수와 비교한다.
        void Validate(const SkeletalPatchResult& result);
        // -ma-comp-extract 옵션이면 선택된 교차 성분의 State 번호 비트를 만들고 추출 사용 여부를 정한다.
        void BuildComponentMask(const MeshComponent& source, uint64_t triangles, bool influence);
        // 추출 결과에서 교차 성분 비트가 모두 포함됐는지 세어 MACOMPX 한 줄을 남긴다.
        void LogComponentExtract(uint32_t extracted);
        std::vector<uint32_t> m_CompBits; // State 번호 비트(32개씩 한 word), 사용 중일 때만 채운다
        CrossingSnapshot::Result m_CompResult; // 옵션 분석 결과이며 MACOMP 진단이 재사용한다
        bool m_CompOption = false, m_CompEnabled = false, m_CompAnalyzed = false;
        const char* m_CompReason = ""; // 추출을 쓰지 않은 사유이며 정적 문자열이다
        uint32_t m_CompBitCount = 0, m_CompAttempt = 0;
        uint64_t m_CompRequest = 0;
        std::vector<std::pair<uint32_t, uint32_t>> m_NestedCuts; // owner 입력과 MAANCH 진단의 교점을 구할 MASEL 중첩 후보(P, 자식)이며 Submit 전에 채운다.
        StructuredBuffer m_CornerDistance, m_CornerCell, m_IslandParent;
        StructuredBuffer m_IslandRootMin, m_IslandPrefix, m_TriangleSideIsland;
        StructuredBuffer m_VoteWeights, m_IslandVote;
        ReadbackBuffer m_VoteReadback;
        uint32_t m_VoteGroups = 0, m_VoteCapacity = 0;
        bool m_ConsumeGpu = false, m_VoteSupported = false;
        ReadbackBuffer m_NumberReadback;
        uint32_t m_GpuIslandCount = 0;
        bool m_IslandConverged = false;
        ByteAddressBuffer m_IslandStatus;
        ReadbackBuffer m_StatusReadback, m_ParentReadback;
        uint32_t m_IslandK = 32;
        bool m_IslandGpu = false;
        bool m_IslandDispatchLimited = false;
        const char* m_IslandPath = "cpu"; // 이번 요청의 실제 섬 판정 경로(cpu, gpu, gpu-fallback)이다.
        const char* m_IslandReason = "none"; // gpu-fallback일 때의 사유이며 정적 문자열만 가리킨다.
        // GPU 섬 판정을 요청한 경우에만 CPU 폴백과 그 사유를 기록한다.
        void MarkIslandFallback(const char* reason);
        ReadbackBuffer m_DistanceReadback, m_CellReadback; // verify 전용
        Math::Vector4 m_DistancePlane;
        bool m_IslandCompare = false; // CPU oracle 비교 요청
        bool m_IslandGpuOnly = false; // 기존 비교 옵션이 없는 GPU 전용 요청
        const char* m_IslandGpuOnlyFailure = nullptr; // 준비·상태 회수 실패 사유
        ReadbackBuffer m_Readback;
        ReadbackBuffer m_SourceReadback, m_PoseReadback, m_OriginsReadback;
        ReadbackBuffer m_OutputReadback;
        StructuredBuffer m_EmptyState;
        std::vector<uint32_t> m_State;
        std::vector<std::vector<uint32_t>> m_SelectionMasks;
        Math::Matrix4 m_SourceWorld;
        StructuredBuffer m_Descriptors, m_Masks;
        ByteAddressBuffer m_Scan, m_Votes, m_Selected;
        ByteAddressBuffer m_Bits; // 정점 선택 1비트 배열(재사용)
        uint32_t m_BitCapacity = 0;
        bool m_Influence = false;
        std::shared_ptr<SkeletalPatchBuffers> m_Output;
        std::shared_ptr<const GeometryRevision> m_Input;
        MeshCutting::CutPlaneData m_Plane;
        std::vector<uint32_t> m_PoseOffsets;
        std::vector<NodeId> m_Parents;
        std::vector<Joint> m_IslandJoints;
        std::vector<Math::Matrix4> m_IslandFrames;
        std::vector<Math::Matrix4> m_IslandNodes;
        std::vector<uint32_t> m_SkinSections;
        IslandLabels m_IslandLabels; // 출력 버퍼 해제 뒤에도 다음 요청까지 결과를 보관한다.
        uint32_t m_Node = UINT32_MAX;
        std::vector<uint32_t> m_CutRoots, m_CutChildren;
        bool m_OwnershipEnabled = false; // MA 요청의 유효 owner 옵션을 제출 전에 고정한다.
        bool m_UnionSubmit = false; // 합집합 제출이면 P_i를 제출 인자로 고정한다.
        bool m_Diagnostic = false;
        uint64_t m_Fence = 0;
    };
    class PhysicsSystem;
    // MI-3d는 공유 geometry의 몸체별 section 부분집합을 게시하고 skin 입력으로 사용한다.
    struct PatchBodyResult
    {
        std::shared_ptr<GeometryBuffers> Geometry;
        std::vector<std::vector<uint32_t>> Sections;
        std::vector<uint32_t> Triangles;
    };
    enum class PatchBodyState { None, InProgress, Done, Failed };
    class CuttingSystem;
    struct CutResultEntry;
    // 현재 owner의 자동 rig를 등록하며 이미 등록되어 있으면 그대로 성공한다.
    bool RegisterAutoRig(const Scene& scene, ObjectId owner, SkeletalPhysicsSystem& skeletal);
    // 실제 Rig 선택이 Head D5인 진단 평면을 구성한다.
    bool BuildRigBoneCutPlane(const Scene& scene, PhysicsSystem& physics, MeshCutting::CutPlaneData& plane, bool joint);
    struct RigBoneCutPublication
    {
        ObjectId Owner = InvalidObjectId;
        ComponentId Component = InvalidComponentId;
        MeshCutting::CutPlaneData Plane;
        uint64_t EditGeneration = 0, Revision = 0;
        uint32_t Node = UINT32_MAX;
    };

    struct SkeletalPatchRequestConstraints
    {
        std::set<uint32_t> ExcludedParents;
        bool HasForcedSingle = false;
        ForcedSingleP ForcedSingle;
        ObjectId Owner = InvalidObjectId; // 제약 요청은 이전 요청의 대상을 명시적으로 고정한다.
        ComponentId Component = InvalidComponentId;
    };

    // 추출 요청의 배치 snapshot과 단 하나의 게시 owner를 소유한다.
    class SkeletalPatchCopy
    {
    public:
        // MA 옵션으로 추가 loop snapshot과 파일 진단을 명시적으로 활성화한다.
        static void EnableLoopDiagnostics(bool enabled);
        // 추출 옵션과 함께 켜진 성분 소유권 입력 보관을 설정한다.
        static void EnableComponentOwnership(bool enabled, bool componentExtract);
        // MA 시작 인자와 평면 진단도 기존 SP6 파일·디버그 출력 경로를 사용한다.
        static void LogDiagnostic(const char* format, ...) noexcept;
        // RS 자식 설치 때 부모 요청 이후의 분리 이력을 반영하고 진단한다.
        void ApplyRecutDetachHistory(Scene& scene, GameObject& owner, MeshComponent& child, const SkeletalRigState& rig);
        // 새 C의 Static 후보 조회 전에 이전 작업과 owner를 공통 삭제 경로로 정리한다.
        void Reset(Scene& scene, PhysicsSystem& physics, CuttingSystem& cutting);
        // 현재 skin 대상과 본을 선택하고 GPU 추출 및 배치 snapshot을 저장한다.
        void Request(const Scene& scene, const MeshCutting::CutPlaneData& plane, bool diagnostic,
            SkeletalJointMode mode = SkeletalJointMode::Rig, uint32_t diagnosticCase = UINT32_MAX,
            PhysicsSystem* physics = nullptr, const SkeletalPatchRequestConstraints& constraints = {});
        // 실제 C 경로로 두 모델의 break와 거절 조건을 순서대로 검증한다.
        bool RunBreakChecks(Scene& scene, PhysicsSystem& physics, CuttingSystem& cutting);
        // SP7e2 실패 집계를 진단 프로세스의 종료 판정에 전달한다.
        bool HasBoundaryCheckFailure() const
        {
            // case의 Reset 이후에도 보존한 실패 횟수를 읽는다.
            return m_BoundaryFailed != 0;
        }
        // 복사본을 준비하고 Static batch 뒤 절단하여 최종 완료를 반환한다.
        bool Update(Scene& scene, CuttingSystem& cutting, SkeletalPatchResult& result);
        // 복사본 결과를 소비하여 Static 집계와 격리한다.
        bool OnCutResult(Scene& scene, const CuttingSystem& cutting, const CutResultEntry& result);
        // 진단의 중복 제출을 막기 위해 현재 요청 상태를 읽는다.
        bool IsPending() const
        {
            // 추출부터 절단 결과 소비까지 같은 요청으로 취급한다.
            return m_Retry.Scheduled || m_ReadyCut || m_Job.IsPending() || m_CutPending || m_CutInFlight || m_Completed || m_RequestId || m_BoundaryWait;
        }
        // 마지막 최종 거절 사유를 다음 성공 게시까지 HUD에 제공한다.
        const std::string& GetLastRejectionReason() const
        {
            // 요청과 예외 문자열의 수명에 의존하지 않는 소유 문자열이다.
            return m_LastRejectionReason;
        }
        // 제거 상태를 게시하지 않는 unmask 시연의 후속 C 차단 여부를 읽는다.
        bool IsUnmaskDemoPublished() const
        {
            // 게시 이력은 Reset 이후에도 유지해 같은 실행의 재절단을 막는다.
            return m_DemoUnmask && m_DemoPublished;
        }
        // 시연 게시 직후 또는 진단 N 프레임 뒤의 모델별 캡처 번호를 한 번만 돌려준다.
        uint32_t TakeCaptureRequest()
        {
            // 요청이 없으면 0이며 읽은 요청은 즉시 지운다.
            const uint32_t request = m_CaptureRequest;
            m_CaptureRequest = 0;
            return request;
        }
        // 자동 Static batch 완료 집계에서 직접 절단 작업을 구별한다.
        bool IsCutInFlight() const
        {
            // 결과를 소비하기 전까지 복사본의 단독 작업이다.
            return m_ReadyCut || m_CutInFlight || !m_RetiredOwners.empty();
        }
        // -topology-island-viz가 만든 아일랜드별 색 월드 선분 snapshot을 읽는다.
        const std::vector<CollisionDebugDraw::WorldLine>& GetTopologyViz() const
        {
            // 요청이 없거나 시각화가 꺼져 있으면 빈 목록이다.
            return m_TopologyViz;
        }
        // 후속 AR 단계가 준비된 부착 패치와 요청 평면을 한 번 가져간다.
        bool TakeRigBoneCutPublication(RigBoneCutPublication& publication)
        {
            // 게시 결과는 Reset 또는 다음 요청 전까지 보존한다.
            if (!m_BonePublication.Component) return false;
            publication = m_BonePublication;
            m_BonePublication = {};
            return true;
        }
        // 후속 몸체별 게시는 완료 상태에서만 압축 결과를 사용할 수 있다.
        PatchBodyState GetBodyState() const
        {
            // 진행 중과 실패를 완료 결과와 구별한다.
            return m_BodyState;
        }
        // 완료된 몸체 메타데이터는 다음 요청이나 Reset까지 유지한다.
        const PatchBodyResult* GetBodyResult() const
        {
            // 미완료 결과를 게시 입력으로 노출하지 않는다.
            return m_BodyState == PatchBodyState::Done ? &m_BodyResult : nullptr;
        }
    private:
        // 절단 없이 위상 맵만 평면으로 갈라 아일랜드별 색 선분 snapshot과 요약 로그를 만든다.
        void BuildTopologyIslandViz(const GameObject& target, const MeshComponent& mesh,
            const Math::Matrix4& world, const MeshCutting::CutPlaneData& plane);
        // 소유권 계획의 CPU 표 또는 기존 GPU 섬 표로 출력 반공간의 몸체를 판정한다.
        void ClassifyCutBodies(const GeometryBuffers& geometry, const IslandLabels& islands,
            const std::vector<std::array<uint32_t, 2>>& capLoops, uint32_t side, uint32_t bodyCount, bool forceCpu);
        ByteAddressBuffer m_IslandTable, m_CapLoopTable;
        ByteAddressBuffer m_TriangleBodies[2]; // MI-3b 입력: side별 globalVertex / 3 인덱스, section 사이 빈 capacity 제외
        // 양쪽 실제 출력을 압축하고 완료된 몸체별 메타데이터만 보관한다.
        void CompactCutBodies(const std::shared_ptr<const GeometryBuffers> (&inputs)[2], uint32_t bodyCount);
        struct BodyCompactJob;
        std::shared_ptr<BodyCompactJob> m_BodyJob;
        std::vector<std::shared_ptr<BodyCompactJob>> m_RetiredBodyJobs;
        PatchBodyState m_BodyState = PatchBodyState::None;
        // 현재 결과를 무효화하고 진행 중인 자원은 완료 후 회수한다.
        void DiscardBodyCompaction();
        // 완료된 작업의 메타데이터와 취소된 작업을 회수한다.
        void PollBodyCompaction();
        PatchBodyResult m_BodyResult; // 게시 revision과 GPU 자원을 공유하며 다음 요청까지 유지한다.
        // 미게시 owner와 압축 자원을 폐기하고 준비 상태를 초기화한다.
        void DiscardPreparedBodies(Scene& scene);
        // 명시 다중 경로는 숨긴 몸체별 skin 준비와 원본 보존만 검증한다.
        void PrepareMultiBodies(Scene& scene);
        // batch 제출 전에 원래 owner에 게시할 component와 전체 삽입 용량을 준비한다.
        void PrepareMultiPublication(Scene& scene);
        std::vector<std::unique_ptr<MeshComponent>> m_MultiPieces;
        bool m_MultiPrepare = false;
        // 다중 batch 결과를 단일 소비 경로와 분리하여 원자적으로 게시한다.
        bool ConsumeMultiBreak(Scene& scene);
        std::vector<BreakRequest> m_MultiBreaks;
        std::vector<uint64_t> m_MultiBefore;
        size_t m_MultiConstraints = 0;
        // 압축 완료 뒤 스키닝과 break 준비를 이어서 수행한다.
        void FinishCutResult(Scene& scene, const CutResultEntry& result, uint32_t caps, uint32_t uncapped);
        // 미게시 요청의 추출·압축 자원과 준비 상태를 공통으로 폐기한다.
        void RejectCutResult(Scene& scene, const char* failure);
        // 장면 접근 없이 요청 전용 상태를 비우고 최종 거절을 기록한다.
        void FinishRejectedRequest(const char* failure, bool keepReason = false);
        // owner의 분리 이력이 하나라도 있으면 이전에 절단된 메시로 본다.
        bool HasDetachHistory(ObjectId owner) const;
        // 예외 경계 안에서 실행되는 실제 요청 본문이다.
        void RequestBody(const Scene& scene, const MeshCutting::CutPlaneData& plane, bool diagnostic,
            SkeletalJointMode mode, uint32_t diagnosticCase, PhysicsSystem* physics,
            const SkeletalPatchRequestConstraints& constraints);
        // 원본 revision 불일치 시 미게시 결과를 정리하고 취소 여부를 반환한다.
        bool DiscardStaleCutResult(Scene& scene);
        std::shared_ptr<CutResultEntry> m_ReadyCut;
        uint32_t m_ReadyCaps = 0, m_ReadyUncapped = 0;
        std::vector<ComponentId> m_PreparedIds; // body 순서이며 fallback에서만 side로 매핑한다.
        // 동기 skin VB 생성과 선택적 t_cut CPU 진단을 마친 뒤 조각에 입력을 보관한다.
        void BuildPieceSkin(MeshComponent& piece, const GeometryBuffers& geometry,
            SkeletalPatchBuffers& patch, uint32_t body);
        std::shared_ptr<SkeletalPatchBuffers> m_SkinPatch;
        // 요청 소유권 계획을 검증하고 부분 제거는 Missing 부모 목록으로 반환한다.
        bool PrepareOwnership(const CutResultEntry& result,
            std::vector<std::array<uint32_t, 2>>& capTable, bool& noSeparatedP,
            std::vector<uint32_t>& missingParents);
        struct OwnershipInput
        {
            PostCutGraph::Result Graph;
            std::vector<PostCutGraph::Triangle> GraphTriangles;
            std::vector<AnchorClassify::Cut> DedupCuts, NestedCuts;
            AnchorClassify::Result Dedup, Nested;
            bool Valid = false;
            std::string Fallback;
        };
        std::unique_ptr<OwnershipInput> m_Ownership; // 유효 옵션에서만 할당하며 다음 요청/Reset까지 보존한다.
        std::vector<ComponentOwnership::BodyKind> m_BodyKinds; // 독립 body가 있는 요청에서만 기존 분기를 대체한다.
        // 독립 body의 압축 Data와 요청 pose 스키닝 결과를 표본 비교한다(-ma-indep-checks 1 진단).
        void CheckIndependentBake(MeshComponent& piece, const GeometryBuffers& geometry, uint32_t body);
        struct IndependentFallBody
        {
            ComponentId Id = 0;
            uint32_t Body = 0;
            double OriginY = 0, ComY = 0; // 게시 시점 월드 원점 높이와 물리 등록 후 질량 중심 높이(m)다.
            bool HasCom = false;
        };
        struct IndependentFallCheck
        {
            bool Active = false;
            double StartMs = 0;
            ObjectId Owner = InvalidObjectId;
            std::vector<IndependentFallBody> Bodies;
        };
        IndependentFallCheck m_IndepFall; // 게시 2초 뒤 낙하·접촉을 한 번 기록한 뒤 비운다.
        // 게시한 독립 조각의 높이를 저장하고 낙하 점검을 예약한다.
        void StartIndependentFallCheck(const GameObject& owner);
        // 예약된 낙하 점검을 진행하고 2초 뒤 결과를 기록한다.
        void PollIndependentFall(Scene& scene);
        uint32_t m_IndepNoCollisionPending = 0; // 게시 전 시도에서 충돌 없이 준비한 독립 body 수이며 게시 성공 때 m_Retry로 옮긴다.
        // A/B 상태 뒤에 요청 pose 고정 독립 body의 배열 슬롯을 준비한다.
        void PrepareIndependentState(size_t breakCount, size_t independentCount);
        // 독립 계획의 종류 구성을 우선하고 기존 요청의 분기는 그대로 유지한다.
        bool UsesMultiBodyPlan() const;
        // 추출된 section의 공통 N을 확정하고 체크 실행에서만 PS-1 결과를 기록한다.
        void CheckPatchSkin(const SkeletalPatchBuffers& patch);
        struct DetachRecord
        {
            ObjectId Owner = InvalidObjectId;
            std::weak_ptr<const Model> SourceModel;
            uint32_t RootNode = UINT32_MAX;
            uint32_t OwnP = UINT32_MAX; // nested 자식 root의 P 부착도 제외한다. dedup은 기존 subtree 판정만 쓴다.
            std::vector<Joint> Palette, AnimPalette;
            std::vector<Math::Matrix4> Nodes, AnimNodes;
        };
        DetachRecord m_PendingDetach;
        // 별도 중첩 계획의 P별 자식 root와 같은 요청 snapshot으로 게시 후보만 만든다.
        std::vector<DetachRecord> BuildNestedDetachRecords() const;
        std::vector<uint32_t> m_PendingDetachRoots;
        std::vector<DetachRecord> m_NestedDetach; // nested 게시가 소비할 P별 후보이며 큐 제출 전에 만든다.
        std::vector<DetachRecord> m_DetachHistory;
        // 진단에서 snapshot과 이력의 각 필드를 패딩 없는 바이트열로 읽는다.
        std::vector<uint8_t> ReadDetachCheckBytes(const Scene& scene, ObjectId excluded = InvalidObjectId) const;
        std::vector<uint8_t> m_DetachCheckBefore, m_DetachOtherBefore;
        // 삭제된 owner와 만료된 모델의 게시 이력만 회수한다.
        void PruneDetachHistory(const Scene& scene);
        // 성공한 단일·다중 게시의 root별 이력과 이전 이력을 모든 대상 패치에 적용한다.
        void PublishDetachRecord(const Scene& scene, GameObject& owner, const MeshComponent& source,
            const MeshComponent* newA, const std::vector<ComponentId>& newPieces, uint64_t request);
        // 한 기록을 선택한 패치 또는 owner의 모든 활성 패치에 멱등 적용한다.
        void ApplyDetachRecord(GameObject& owner, const MeshComponent& source, const MeshComponent* newA,
            const DetachRecord& record, uint64_t request, const std::vector<ComponentId>* targets = nullptr);
        std::vector<PatchSkinSnapshot> m_SkinSnapshots;
        struct NestedRequestPlan
        {
            NestedBodyPlan Bodies;
            std::vector<uint32_t> DetachRoots; // Bodies.Roots의 P마다 선택된 자식 노드를 보존한다.
            std::vector<NodeAttachment> Attachments;
            std::vector<ComponentId> PieceIds;
            std::vector<PatchSkinSnapshot> SkinSnapshots;
            std::vector<float> SkinPaletteErrors;
            std::vector<RemainLengthTable> RemainLengthTables; // A만 채운다.
            std::vector<BreakRequest> Breaks; // Bodies.Roots의 P마다 요청 시점 세대로 준비한 incoming break이다.
        };
        std::unique_ptr<NestedRequestPlan> m_NestedPlan; // 소유권 성공 뒤 body 상태와 P별 break를 소비한다.
        bool m_NestedBodiesActive = false; // 소유권이 nested body로 전환된 요청 단위 표시이다.
        bool m_NestedPlanPending = false; // 집합 차이를 발견한 뒤 계획 성공 또는 실패 진단까지 유지한다.
        // 별도 계획을 비우고 아직 준비하지 못한 중첩 입력의 실패를 한 번만 진단한다.
        void ClearNestedPlan(const char* reason = nullptr);
        std::vector<CollisionDebugDraw::WorldLine> m_TopologyViz; // -topology-island-viz가 만든 색 선분 snapshot이다.
        std::vector<RemainLengthTable> m_RemainLengthTables; // body별 남은 길이 비율 표(LW-1). 일반 절단 A는 항상 저장하며 B·D5 bone-cut·influence·offset-copy 경로에서만 비어 있다.
        std::vector<uint32_t> m_PatchBoundaryFlags; // A 조각 패치 꼭짓점(추출 정점 번호)별 경계 플래그(LW-2a). 일반 절단 A는 항상 저장하며 B·D5 bone-cut·influence·offset-copy 경로에서만 비어 있다.
        // A 조각 정점 중 SP7e2 경계 짝과 경계 플래그를 대조해 누락·초과 수를 기록한다.
        void CheckBoundaryFlags(const MeshComponent& pieceA);
        std::vector<Math::Matrix4> m_SkinSectionNodes;
        std::vector<float> m_SkinPaletteErrors;
        uint32_t m_SkinCheckCase = 0;
        // break 없이 추출된 패치를 원래 owner에 부착하고 원본 영역을 숨긴다.
        void PublishRigBonePatch(Scene& scene, const SkeletalPatchResult& result,
            const std::shared_ptr<SkeletalPatchBuffers>& patch);
        bool m_BonePending = false;
        ObjectId m_BoneOwner = InvalidObjectId;
        NodeAttachment m_BoneAttachment{};
        RigBoneCutPublication m_BonePublication{};
        // 원본 mask·부착 id·물리 상태를 비교 가능한 정수열로 읽는다.
        std::vector<uint64_t> ReadOriginalState(const Scene& scene, PhysicsSystem& physics) const;
        // 현재 프레임의 A/B 외곽 경계 최대 오차를 기록한다.
        void MeasureBoundaryAt(const Scene& scene, const char* label);
        // 강제 Stale 요청의 결과가 원본을 바꾸지 않았는지 확인한다.
        void VerifyStale(const Scene& scene, PhysicsSystem& physics);
        // 최종 컴포넌트 수와 cap 진단을 기록한다.
        void LogCutResult(const Scene& scene, const char* reason, uint32_t caps, uint32_t uncapped, uint32_t error);
        struct MultiRetryState
        {
            SkeletalPatchRequestConstraints Constraints;
            MeshCutting::CutPlaneData Plane; // 추출 뒤 넓힌 평면과 별개인 원래 요청 사각형이다.
            SkeletalJointMode Mode = SkeletalJointMode::Rig;
            bool Diagnostic = false, Scheduled = false, Restarting = false;
            uint32_t DiagnosticCase = UINT32_MAX, Attempt = 0, MaskRevision = 0;
            std::shared_ptr<const GeometryRevision> Revision;
            PhysicsSystem* Physics = nullptr;
            double StartedMs = 0, FirstMs = 0, RetryStartedMs = 0;
            // 사용자 요청 하나를 가리키는 논리 번호와 CUTEND 계산용 시작값이다. 재시도에서는 유지한다.
            uint64_t LogicalId = 0, StartFrame = 0, StartFlushes = 0;
            float StartCamera[7] = {};
            bool StartCameraValid = false; // 요청 시작 때 카메라 표본이 있었는지 나타낸다.
            double EndMs = 0; // 비예약 최종 거절 시각이며 MAREJ·MASTAT·CUTEND가 같은 값을 쓴다.
            uint64_t EndFrame = 0;
            char FinalReason[160] = {}; // StoreRejectionReason이 마지막으로 저장한 HUD 사유다(따옴표·줄바꿈은 치환).
            bool Logged = false;
            bool ReasonStored = false; // 이번 요청의 최종 거절 사유를 이미 HUD에 저장했는지 나타낸다.
            uint64_t Index = 0, Cut = 0; // quiet가 아닐 때만 갱신하는 요청·물리 cut 번호다.
            uint32_t Uncapped = 0, SkinStale = 0;
            uint32_t IndepNoCollision = 0; // 충돌 없이 게시한 독립 body 수이며 0이 아닐 때만 MASTAT에 남긴다.
            bool UncappedKnown = false, SkinChecked = false;
            char Model[128] = {}; // 로그용 이름 복사 때문에 재시도에 새 할당을 추가하지 않는다.
            const char* Outcome = "PublishFailed"; // 실제 게시 지점에서만 성공으로 바꾼다.
        };
        MultiRetryState m_Retry;
        std::string m_LastRejectionReason;
        // 모든 거절의 중첩 계획을 비우고 재시도 예약 중에는 HUD 사유를 보존한다.
        void StoreRejectionReason(const char* failure);
        // 실패 종류와 예약 여부 및 각 시도 시간을 기존 파일 로그에 남긴다.
        void LogMultiRetry(const char* failure);
        // 논리 요청 하나의 최종 결과를 CUTEND 한 줄로 성능 로그에 남긴다.
        // abortReason이 있으면 outcome=aborted로 기록한다.
        void LogCutEnd(const char* abortReason = nullptr);
        // 완료 알림 없이 끝난 최종 거절이 남아 있으면 rejected CUTEND를 한 번 남기고 true를 돌려준다.
        bool FlushRejectedCutEnd();
        SkeletalPatchJob m_Job;
        PhysicsSystem* m_Physics = nullptr;
        std::shared_ptr<const GeometryRevision> m_SourceRevision;
        ComponentId m_SourceMesh = 0;
        uint32_t m_MaskRevision = 0;
        std::vector<uint32_t> m_Removal;
        std::vector<NodeAttachment> m_Attachments;
        std::vector<uint32_t> m_BodySides{ 0, 1 }; // 기존 side 폴백용 몸체별 반공간이다.
        bool m_MASelectionUsed = false; // 미사용과 MA P=0을 구분한다.
        uint32_t m_SelectionPCount = 0; // 게시용 중복 제거 집합의 실제 P 수다.
        std::vector<std::pair<uint32_t, uint32_t>> m_NestedCuts; // MASEL 중첩 후보(P, 자식)이며 owner 입력과 MAANCH 진단에 쓴다.
        bool m_ForcedSingle = false; // MASEL 단일 P는 Missing loop도 게시 전 실패로 처리한다.
        bool m_OffsetCopy = false, m_DemoUnmask = false;
        uint32_t m_Demo = 0;
        bool m_DemoPublished = false;
        BreakRequest m_Break;
        BreakStatus m_LastBreakStatus = BreakStatus::NotReady;
        IncomingJointResult m_Incoming;
        uint64_t m_RequestId = 0;
        unsigned m_DynamicBefore = 0;
        uint32_t m_BreakCheck = 0;
        bool m_BreakReady = false, m_CheckAwaiting = false;
        uint32_t m_StaleStage = 0, m_BoundaryWait = 0, m_CaptureRequest = 0;
        bool m_ForceStale = false;
        // 경계 측정의 PASS·FAIL·N/A 횟수는 다음 case의 Reset 이후에도 유지한다.
        uint32_t m_BoundaryPassed = 0, m_BoundaryFailed = 0, m_BoundaryNotApplicable = 0;
        std::vector<uint64_t> m_StaleBefore;
        std::vector<BoundaryVertex> m_Boundary;
        std::vector<SkeletalPatchBuffers::BoundarySkin> m_BoundarySkins;
        std::vector<BoundaryPair> m_BoundaryPairs;
        std::vector<ComponentId> m_PieceIds;
        double m_SkinCpuMs = 0.0;
        double m_SkinGpuMs = 0.0;
        uint32_t m_SkinTimingFrames = 0;
        MeshCutting::CutPlaneData m_Plane;
        SkeletalPatchResult m_Result;
        std::vector<ObjectId> m_RetiredOwners;
        bool m_CutPending = false, m_CutInFlight = false, m_Completed = false;
        ObjectId m_CopyOwner = 0;
        SceneTransform m_World;
        std::string m_Name, m_ModelName;
        uint32_t m_SelectedNode = UINT32_MAX, m_DiagnosticCase = UINT32_MAX;
        SkeletalJointMode m_Mode = SkeletalJointMode::Rig;
        float m_Offset = 0;
        bool m_Diagnostic = false;
    };
}

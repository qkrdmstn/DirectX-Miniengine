#pragma once
#include "Scene.h"
#include "PhysicsSystem.h"
#include "CutTransaction.h"
#include "../../MeshCutting/GPU/GpuMeshCutter.h"
#include <array>
#include <deque>
#include <chrono>
#include <memory>
#include <utility>
#include <vector>

namespace Viewer
{
    // 절단 결과의 종류다. Published만 Scene을 바꾼다.
    enum class CutResultStatus { Published, Measured, NoSplit, Cancelled, Failed };

    // 완료된 절단 하나의 소비용 기록이다. Other는 새 조각 B이며 Published일 때만 유효하다.
    struct CutResultEntry
    {
        ObjectId Owner = InvalidObjectId;
        ComponentId Mesh = InvalidComponentId;
        ComponentId Other = InvalidComponentId;
        uint64_t RevisionId = 0;    // Published면 A의 새 revision, 아니면 입력 revision
        CutResultStatus Status = CutResultStatus::NoSplit;
        uint32_t Error = 0;
        uint32_t FailedEarSegments = 0, BadBoundaryMask = 0; // 해당 작업의 cap 실패 진단이다.
        uint32_t Uncapped = 0; // 해당 작업에서 이미 계산한 열린 경계 수를 진단에 보존한다.
        const char* Reason = nullptr;   // Failed일 때 정적 문자열 이유
        double GpuMs = 0;
        double ReadyMs = 0;
        std::array<double, 4> StageMs{};  // clip, boundary, cap, finalize GPU ms
        std::vector<std::array<uint32_t, 8>> CapSegments; // 출처·leader·active(bit0)/cap완료(bit1)·bad 및 float 비트의 2D 양 끝점
        uint32_t Loops = 0, CapMaxLoop = 0, CapMappedLoops = 0, CapRounds = 0;  // cap 루프 크기와 Mapped 경로 진단
    };

    class SkeletalPatchCopy;
    // Scene 변경은 완료된 GPU 작업을 프레임 입력 경계에서 게시할 때만 수행한다.
    class CuttingSystem
    {
    public:
        // 절단 장면·물리와 선택적인 RS 게시 이력 관리자를 연결한다.
        explicit CuttingSystem(Scene& scene, PhysicsSystem& physics, SkeletalPatchCopy* patches = nullptr)
            : m_Scene(scene), m_Physics(physics), m_Patches(patches)
        {
            // 이력 관리자는 호출자가 소유하며 절단 시스템보다 오래 유지한다.
        }
        // section 행렬이 준비된 Static 컴포넌트와 평면을 고정해 작업을 시작한다.
        bool Request(ObjectId owner, ComponentId mesh, const MeshCutting::CutPlaneData& plane, bool publish = true, float worldEpsilon = 1.0e-5f, uint32_t capMode = 0, bool captureLoops = false);
        // 현재 절단 영역의 Static 후보를 고정하고 이후 프레임에서 제한된 수만큼 제출한다.
        bool RequestAll(const MeshCutting::CutPlaneData& plane, uint32_t capMode = 0);
        // Scene.Update 뒤 revision과 section 행렬로 다음 후보를 제출한다.
        void SubmitPending();
        // 삭제 대상의 대기 후보를 결과 기록 없이 제거한다.
        void CancelTarget(ObjectId owner, ComponentId mesh);
        // 작은 상태를 비동기로 수집하고 아직 같은 입력일 때만 A/B를 함께 적용한다.
        bool Update();
        // 쌓인 완료 결과를 모두 넘겨 비운다. 소비자는 Last* 대신 이 목록을 읽는다.
        std::vector<CutResultEntry> DrainResults();
        // 소비되지 않아 버려진 가장 오래된 결과의 누적 수를 읽는다.
        uint32_t GetDroppedResults() const { return m_DroppedResults; }
        // 원본과 결과가 제출된 GPU 작업을 참조하는 동안 작업을 유지한다.
        void Clear();
        // 진행 중 작업이 있는지 확인한다.
        bool IsBusy() const
        {
            // 제출된 작업 또는 아직 소비하지 않은 후보가 있는지 확인한다.
            return !m_Active.empty() || !m_Pending.empty();
        }
        // 입력 거절과 마지막 작업 결과를 화면에 표시한다.
        const char* GetStatusText() const { return m_StatusText; }
        // 마지막 완료 작업의 GPU 및 요청→완료 시간을 읽는다.
        bool ValidateResults = false;
        uint32_t ExpectedMinimumLoops = 0;
        double LastGpuMs = 0, LastReadyMs = 0, LastAppliedMs = 0;
        uint32_t LastSegments = 0, LastCaps = 0, LastUncapped = 0, LastError = 0;
        // 진단 로그 전용이다. 결과 소비는 DrainResults를 쓴다.
        ComponentId LastOther = InvalidComponentId;
        ObjectId LastOwner = InvalidObjectId;
        // 진단 전용 주입이다. 지정한 쪽(0 A, 1 B)의 계승 충돌을 비워 빈 쪽 게시를 강제한다. 기본은 -1(꺼짐)이다.
        int DiagEmptySide = -1;
        // 진단용으로 프레임당 새 body 상한을 낮출 수 있게 예산을 노출한다.
        CutBudget& GetBudget() { return m_Budget; }
        // 컴포넌트 로컬 위치 집합에서 kdop 충돌(퇴화 시 bounds box)을 만들며 실패하면 예외를 던진다.
        static void BuildCollisionFromPoints(const std::vector<MiniCollision::Vec3d>& points, MiniCollision::AggregateGeom& out);

    private:
        friend class EditDeleteChecks;
        struct ActiveCut
        {
            std::unique_ptr<MeshCutting::CutJob> Job;
            ObjectId Owner = InvalidObjectId;
            ComponentId Mesh = InvalidComponentId;
            std::shared_ptr<const GeometryRevision> Input;
            Math::Matrix4 World;
            std::shared_ptr<const NodeAttachment> AttachmentSnapshot; // C++14: optional 대신 불변 snapshot을 공유한다.
            int32_t NodeSide = -1;
            std::shared_ptr<const PatchSkinPublication> ParentSkin; // RS-1: 재절단 skin 승계용 보관이며 아직 쓰지 않는다.
            Math::Matrix4 RecutKFrame{ Math::kIdentity };           // RS-1: 요청 시점 N·D이며 아직 쓰지 않는다.
            std::shared_ptr<const RecutCheckInput> RecutCheck;      // RS-2b 진단 전용 N·팔레트 보관이다.
            uint64_t EditGeneration = 0;
            uint64_t ReservedBytes = 0;
            bool Publish = true;
        };
        // 단일 요청과 대기열 내부 제출이 공유하는 GPU 작업 시작 경로다.
        bool Submit(ObjectId owner, ComponentId mesh, const MeshCutting::CutPlaneData& plane,
            bool publish, float worldEpsilon, uint32_t capMode, const CutCandidate* candidate = nullptr, bool captureLoops = false);
        // 예외 원인을 소유 버퍼에 보존하고 대상·용량 진단을 할당 없이 기록한다.
        void RejectInput(ObjectId owner, ComponentId mesh, const GeometryRevision& geometry,
            uint64_t requestedWorking, const char* reason) noexcept;
        // 완료된 반대쪽 결과의 위치를 읽어 독립 조각 충돌을 만든다.
        bool BuildDetachedCollision(MeshCutting::CutJob& job, uint32_t side, MiniCollision::AggregateGeom& out);
        // Update에서 front 하나의 완료 결과만 장면에 반영한다.
        bool UpdateOne();
        // 여러 후보 중 하나라도 성공했으면 마지막 비교차 후보가 성공 안내를 덮지 않는다.
        void FinishBatch();
        Scene& m_Scene;
        PhysicsSystem& m_Physics;
        SkeletalPatchCopy* m_Patches = nullptr;
        std::deque<ActiveCut> m_Active;
        CutBudget m_Budget;
        // 결과 목록에 한 칸을 확보한다. 가득 차 있으면 가장 오래된 결과를 버리며 게시 전에 호출해 이후 push가 할당하지 않게 한다.
        void ReserveResultSlot();
        static constexpr size_t MaxPendingResults = 256;
        std::vector<CutResultEntry> m_Results;
        uint32_t m_DroppedResults = 0;
        bool m_DropLogged = false;
        std::deque<CutCandidate> m_Pending;
        MeshCutting::CutPlaneData m_PendingPlane{};
        uint32_t m_PendingCapMode = 0;
        const char* m_StatusText = "Ready";
        char m_RejectionText[256]{};
        bool m_SubmissionDeferred = false;
        bool m_BatchActive = false;
        uint32_t m_BatchApplied = 0;
        double m_BatchGpuMs = 0;
        char m_BatchText[192]{};
        std::chrono::steady_clock::time_point m_BatchStarted{};
        uint32_t m_PeakInFlight = 0;
        uint32_t m_InFlightLimit = 2;
        uint64_t m_MemoryLimitBytes = 1024ull * 1024 * 1024;
        uint64_t m_ReservedBytes = 0;
        uint64_t m_PeakReservedBytes = 0;
        uint64_t m_PeakRetiredBytes = 0;
        double m_UpdateMaxMs = 0;
        uint32_t m_ProcessedMaxPerFrame = 0;
    };
}

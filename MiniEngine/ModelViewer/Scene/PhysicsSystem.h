#pragma once

#include "Scene.h"
#include "PhysicsStepClock.h"
#include "SkeletalPhysicsSystem.h"
#include "../../Physics/PhysicsWorld.h"
#include "../../MeshCutting/Geometry/CutPlane.h"
#include <map>
#include <memory>

namespace Viewer
{
    // 절단 대상의 불변 입력을 보관한다. Jolt body 포인터는 전달하지 않는다.
    struct CutCandidate
    {
        ObjectId Owner;
        ComponentId Mesh;
        std::shared_ptr<const GeometryRevision> Geometry;
        uint64_t EditGeneration;
        uint64_t PhysicsPoseGeneration;   // 물리 pose 기록용이며 절단 자격이나 stale 판정에는 쓰지 않는다.
        Math::Matrix4 World;
        // snapshot 유무로 부착 입력을 구별하며 local 계수는 요청 당시 월드 거리 단위를 유지한다.
        std::shared_ptr<const NodeAttachment> AttachmentSnapshot; // C++14: optional 대신 불변 snapshot을 공유한다.
        MeshCutting::CutPlaneData LocalPlane{};
        int32_t NodeSide = -1; // 요청 시점 node 쪽 결과 side이며 비부착은 -1이다.
        std::shared_ptr<const PatchSkinPublication> ParentSkin; // bake 직전 부모 skin이며 null이면 기존 정적 경로다.
        Math::Matrix4 RecutKFrame{ Math::kIdentity };           // 요청 시점 N(t_req)·D(t_req)이다.
        std::shared_ptr<const RecutCheckInput> RecutCheck;      // RS-2b 진단 전용 N·팔레트 보관이다.
    };

    // Scene의 collider 참조를 Jolt 조회 body에 연결하고 절단 후보 API를 제공한다.
    class PhysicsSystem
    {
    public:
        // 조회를 위한 장면 소유자를 연결한다.
        explicit PhysicsSystem(Scene& scene) : m_Scene(scene) {}
        // collider 참조를 Scene보다 먼저 정리한다.
        ~PhysicsSystem();
        // SDK 조회 사용 여부와 진단용 body 예산을 정한다.
        void Initialize(bool useJolt = true, uint32_t capacity = 4096, bool simulate = false);
        // GPU 준비와 무관하게 충돌이 있는 정적 메시를 등록하고 오래된 body를 step 전에 제거한다.
        void SyncBodies();
        // 삭제 대상의 simulation과 query 참조를 즉시 제거한다.
        void RemoveTarget(ObjectId owner, ComponentId mesh);
        // 독립 메시의 shape와 pose를 먼저 갱신한 뒤 편집 세대를 게시한다.
        bool ApplyMeshEdit(Scene& scene, ObjectId owner, ComponentId mesh, const SceneTransform& world);
        // 공통 world를 한 번 진행한다. 호출자는 고정 간격과 프레임당 step 수를 관리한다.
        bool StepSimulation(float seconds);
        // body 원점 pose를 독립 메시 컴포넌트에 반영한다.
        void ApplyBodyPoses();
        // 초기화 실패 또는 명시적 비활성 여부를 읽는다.
        bool IsSimulationEnabled() const { return m_SimulationEnabled; }
        // 실행/일시정지 전환 시 누적 시간만 버리고 body 속도와 sleep은 유지한다.
        void SetSimulationRunning(bool running);
        // 프레임 경계에서 body 정리·최대 네 고정 step·pose 반영을 수행한다.
        unsigned AdvanceSimulation(double deltaSeconds);
        // 켜면 pause 프레임에서도 대기 break를 시간 진행 없이 적용한다. 대화형 뷰어만 켠다.
        void SetFlushBreaksWhilePaused(bool enabled) { m_FlushBreaksWhilePaused = enabled; }
        // 공통 simulation 진행과 렌더 프레임의 GPU 준비를 함께 조율한다.
        unsigned UpdateFrame(GraphicsContext& context, double deltaSeconds, float animationSeconds);
        // 다음 fixed step에서 처리하며 keepResult인 요청만 결과를 소비할 때까지 보관한다.
        uint64_t QueueBreak(const BreakRequest& request, bool keepResult = false);
        // 요청 순서를 보존하는 batch를 다음 실제 substep에 제출한다.
        uint64_t QueueBreaks(const std::vector<BreakRequest>& requests, bool keepResult = false);
        // 완료된 batch 결과 배열을 한 번 소비한다.
        bool TryGetBreakResults(uint64_t requestId, std::vector<BreakStatus>& statuses);
        // 완료된 요청 결과를 한 번 소비하며 실제 substep 전에는 false를 반환한다.
        bool TryGetBreakResult(uint64_t requestId, BreakStatus& status);
        // 아직 실행하지 않은 요청과 보관 결과를 폐기한다. 적용된 break는 되돌리지 않는다.
        void CancelBreak(uint64_t requestId);
        // 큐에서 실제 처리한 요청과 그중 NotFound 결과의 누적 수다. Clear 뒤에도 보존한다.
        struct QueuedBreakDiagnostics
        {
            uint64_t Processed = 0;
            uint64_t NotFound = 0;
        };
        // world를 노출하지 않고 큐 소비 결과만 읽는다.
        QueuedBreakDiagnostics GetQueuedBreakDiagnostics() const { return m_QueuedBreakDiagnostics; }
        // 실행한 고정 step 수를 진단에서 읽는다.
        uint64_t GetSimulationStepCount() const { return m_StepCount; }
        // 등록된 동적 메시 body 수를 읽는다.
        size_t GetSimulationBodyCount() const;
        // 실행 중인지 읽는다. 일시정지 중에는 깨어 있는 body도 멈춘 것으로 본다.
        bool IsSimulationRunning() const { return m_Running; }
        // 등록된 메시 body 중 깨어 있는 수를 읽는다. 진단 절단이 모두 sleep할 때까지 기다리는 데 쓴다.
        size_t GetAwakeBodyCount() const;
        // 등록된 메시 body가 깨어 있는지 읽는다.
        bool IsSimulationAwake(ObjectId owner, ComponentId mesh) const;
        // 디버그 표시용 body 상태다. None은 body 없음이다.
        enum class BodyState { None, Awake, Asleep };
        // 등록된 메시 body의 깨움/수면/없음 상태를 읽는다.
        BodyState GetBodyState(ObjectId owner, ComponentId mesh) const;
        // 해당 메시가 물리 바닥의 렌더 메시인지 읽는다.
        bool IsFloorMesh(ObjectId owner, ComponentId mesh) const;
        // 바닥 Static Box의 중심과 반크기를 읽는다. 바닥 body가 없으면 false다.
        bool GetFloorBox(std::array<double, 3>& center, std::array<double, 3>& half) const;
        // 공통 world의 body·관절 디버그 선을 현재 프레임 기준으로 수집한다.
        void CollectDebugLines(std::vector<MiniPhysics::DebugLine>& out) const
        {
            // scene 갱신과 고정 step이 끝난 overlay 경로에서만 읽는다.
            m_World.CollectDebugLines(out, true, true);
        }
        // 진단: 조회·simulation·준비 중 body의 용량 예약 합계를 읽는다.
        size_t GetReservedBodyCount() const { return m_World.GetReservedCount(); }
        // 종료 진단에 사용할 sensor 접촉 시작 횟수를 읽는다.
        uint32_t SensorContactCount() const
        {
            // world가 닫히기 전에 누적 계수를 읽는다.
            return m_World.SensorContactCount();
        }
        // 종료 로그에 사용할 초기 겹침 쌍의 누적 분리 해제 수를 읽는다.
        uint32_t SensorOverlapReleasedCount() const
        {
            // world를 닫기 전에 분리 해제 계수를 전달한다.
            return m_World.SensorOverlapCount(true);
        }
        // 등록된 메시 body의 월드 질량 중심을 읽는다.
        bool GetSimulationCenterOfMass(ObjectId owner, ComponentId mesh, std::array<double, 3>& com) const;
        // 등록된 메시 body의 선속도와 각속도를 읽는다.
        bool GetSimulationVelocity(ObjectId owner, ComponentId mesh, std::array<double, 3>& linear, std::array<double, 3>& angular) const;
        // 진단용 body 변경 허용 주입점이며 기본값은 꺼짐이다.
        static bool DiagAllowBodyMutation;
        // 진단이 허용되면 body를 lift(m)만 위로 순간이동해 깨운다.
        // lift가 0이면 깨우기만 하며 진단이 꺼져 있으면 false다.
        bool NudgeBodyForDiagnostic(ObjectId owner, ComponentId mesh, double lift);
        // 정지 중인 진단 부모를 같은 shape와 pose의 지정 속도 body로 교체한다.
        // 진단이 꺼져 있으면 아무것도 바꾸지 않고 false를 반환한다.
        bool SeedVelocityForDiagnostic(ObjectId owner, ComponentId mesh, const std::array<double, 3>& linear, const std::array<double, 3>& angular);
        // 시작 배치 이후 별도 표시용 객체와 고정 Box 바닥을 함께 만든다.
        bool CreateFloor(std::shared_ptr<const Model> model);
        // 준비된 Static 메시 경계를 등록·갱신하고 삭제된 body를 정리한다.
        void SyncColliders();
        // 요청 대상만 현재 PG로 굽고 유한 평면 후보를 반환한다. 대상 생략 시 전부 조회한다.
        std::vector<CutCandidate> QueryCutCandidates(const MeshCutting::CutPlaneData& plane,
            float worldEpsilon = 1.0e-5f, ObjectId targetOwner = 0, ComponentId targetMesh = 0) const;
        // 남은 Scene 참조와 SDK world를 정리한다.
        void Clear();
        // 실제 Jolt body 수를 읽는다.
        size_t GetColliderCount() const { return m_World.GetColliderCount(); }
        // SDK 미사용·용량 초과 등으로 기존 경계 검사를 사용하는 수를 읽는다.
        size_t GetFallbackCount() const;
        // 진단 모드에서 기존 전수 검사와 결과가 같은지 대조한다.
        bool ValidateQueries = false;
        // 모호한 node 측으로 거절된 후보의 누적 수를 진단에서 확인한다.
        uint64_t GetAmbiguousNodeSideCount() const
        {
            // 요청 전후의 차이로 실제 거절 분기 통과 여부를 확인한다.
            return m_AmbiguousNodeSideCount;
        }
        // 같은 world를 쓰는 skeletal rig 등록자다.
        // world 자체는 공개하지 않는다.
        SkeletalPhysicsSystem& GetSkeletalPhysics() { return m_Skeletal; }
        // 장면 스레드에서 공유 world의 Moving shape 조회만 전달한다.
        void CollideOrientedBox(const std::array<double, 3>& center, const std::array<double, 4>& rotation,
            const std::array<double, 3>& halfExtents, std::vector<MiniPhysics::BodyHandle>& hits) const
        {
            // world 소유권과 Jolt 타입은 공개하지 않는다.
            m_World.CollideOrientedBox(center, rotation, halfExtents, hits);
        }

    private:
        // 끊긴 관절이 없는 rig의 공통 배율이 달라지면 현재 장면 pose로 다시 등록한다.
        bool RefreshPreloadedRig(const GameObject& object);
        // 실제 스킨 section의 공통 E와 애니메이션 node pose를 검증한다.
        bool ReadSkeletalPose(const GameObject& object, Math::Matrix4& frame,
            std::vector<Math::Matrix4>& nodes) const;
        // 일반 owner와 물리 owner의 최종 pose를 각각 한 번 확정한다.
        void FinalizeSimulationPoses();
        std::vector<std::pair<uint64_t, std::vector<BreakRequest>>> m_PendingBreaks;
        std::map<uint64_t, std::vector<BreakStatus>> m_BreakResults;
        uint64_t m_NextBreakRequest = 1;
        QueuedBreakDiagnostics m_QueuedBreakDiagnostics;
        bool m_FlushBreaksWhilePaused = false;
        // fixed step의 목표 갱신 뒤 대기 batch를 하나씩 처리한다.
        void ProcessQueuedBreaks();
        // 실행 상태와 무관하게 대기 batch를 적용한다.
        void ApplyQueuedBreaks();
        friend class QueuedBreakChecks;
        friend class CutTransaction;
        friend class EditApplyChecks;
        friend class EditDeleteChecks;
        friend class SkeletalLifetimeChecks;
        using Key = std::pair<ObjectId, ComponentId>;
        struct Entry
        {
            CutCandidate Candidate{};
            MiniPhysics::QueryBounds Bounds;
            Math::BoundingSphere Sphere{Math::kZero};
            MiniPhysics::ColliderHandle Handle = MiniPhysics::InvalidCollider;
            ComponentId Collider = InvalidComponentId;
            bool Seen = false;
        };
        struct BodyEntry
        {
            MiniPhysics::BodyHandle Handle = MiniPhysics::InvalidBody;
            std::shared_ptr<const GeometryRevision> Geometry;
            uint64_t EditGeneration = 0;
            size_t ReservedAtFailure = 0;
            Math::Matrix4 World{Math::kIdentity};
        };
        // 메시 준비 여부와 Static section 조건을 공통으로 검사한다.
        static bool IsEligible(const MeshComponent& mesh);
        // 기존 경계 구와 유한 사각형 AABB 검사를 유지한다.
        static bool Intersects(const Entry& entry, const MeshCutting::CutPlaneData& plane,
            const MiniPhysics::QueryBounds& rectangle, float epsilon);
        // ID·revision·편집·월드 배치가 현재 장면과 일치하는지 검사한다.
        bool IsCurrent(const Entry& entry) const;
        // 삭제·교체 시 참조와 SDK body를 함께 정리한다.
        void RemoveEntry(Entry& entry);
        Scene& m_Scene;
        MiniPhysics::PhysicsWorld m_World;
        // m_World 뒤에 선언해 world보다 먼저 파괴한다.
        SkeletalPhysicsSystem m_Skeletal{ m_World };
        std::map<Key, Entry> m_Entries;
        std::map<MiniPhysics::ColliderHandle, Key> m_Handles;
        std::vector<Key> m_FallbackKeys;
        std::map<Key, BodyEntry> m_Bodies;
        bool m_UseJolt = true;
        mutable uint64_t m_AmbiguousNodeSideCount = 0;
        bool m_SimulationEnabled = false;
        ObjectId m_FloorOwner = InvalidObjectId;
        ComponentId m_FloorMesh = InvalidComponentId;
        MiniPhysics::BodyHandle m_FloorBody = MiniPhysics::InvalidBody;
        std::array<double, 3> m_FloorCenter{};
        std::array<double, 3> m_FloorHalf{};
        PhysicsStepClock m_StepClock;
        bool m_Running = true;
        uint64_t m_StepCount = 0;
    };
}

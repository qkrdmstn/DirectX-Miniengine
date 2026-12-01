#pragma once

#include "PickHit.h"
#include "../../Physics/PhysicsWorld.h"
#include "../../Model/SkeletonPose.h"
#include "VectorMath.h"
#include <map>
#include <vector>

namespace Viewer
{
    // 선택 후보 선분의 본 번호와 월드 본 원점 및 조회 실패 여부다.
    struct RigSegment
    {
        uint32_t ParentNode, ChildNode, JointId;
        Math::Vector3 ParentWorld, ChildWorld;
        bool PoseLookupFailed = false, ConstraintLookupFailed = false;
    };

    // 다음 step의 body 원점 목표와 COM 선속도·월드 각속도를 보관한다.
    struct SkeletalBodyTarget
    {
        MiniPhysics::SkeletalRigidFrame Frame;
        MiniPhysics::SkeletalRigidFrame AnimationFrame;
        std::array<double, 3> Linear{}, Angular{};
        float Scale = 1;
    };

    struct BreakRequest
    {
        ObjectId Owner = InvalidObjectId;
        uint32_t JointId = MiniPhysics::InvalidSkeletalId;
        uint64_t ExpectedRigGeneration = 0, ExpectedTopologyGeneration = 0;
        std::array<float, 3> WorldImpulse{}, WorldPoint{};
    };

    // 렌더 진단은 목표가 아니라 step 이후 실제 body 상태를 읽는다.
    struct SkeletalBodyState
    {
        uint32_t Node = MiniPhysics::InvalidSkeletalId;
        MiniPhysics::SkeletalRigidFrame Frame;
        std::array<double, 3> CenterOfMass{}, Linear{}, Angular{};
        MiniPhysics::BodyMotion Motion = MiniPhysics::BodyMotion::Kinematic;
    };

    struct SkeletalJointState
    {
        bool Broken = false;
        MiniPhysics::ConstraintState Solver;
        Math::Vector3 ParentAnchor{ Math::kZero }, ChildAnchor{ Math::kZero };
    };

    struct SkeletalRigState
    {
        std::vector<SkeletalBodyState> Bodies;
        std::vector<SkeletalJointState> Joints;
    };

    enum class BreakStatus
    {
        Prepared, Applied, NotFound, AlreadyBroken, Stale,
        UnsupportedTopology, UnsupportedFrame, UnsupportedPose, InvalidInput, NotReady,
        // batch에서 이 요청은 통과했지만 다른 요청이 거절되어 함께 commit하지 않았다는 뜻이다.
        BatchRejected
    };

    // 사전 검증을 통과한 단일 break의 commit 입력이다.
    // rig 상태를 바꾸지 않고 만들어진다.
    // 공개 CommitBreak는 준비 뒤에 다른 break가 끼면 Stale로 거절한다.
    struct PreparedBreak
    {
        ObjectId Owner = InvalidObjectId;
        uint32_t JointId = MiniPhysics::InvalidSkeletalId;
        // 준비 시점의 rig 세대와 topology 세대다.
        // 공개 CommitBreak는 둘 다 현재 값과 같아야 한다.
        uint64_t RigGeneration = 0, TopologyGeneration = 0;
        MiniPhysics::PreparedConstraintBreak World;
    };

    enum class IncomingJointStatus { Ok, NoBody, RigRoot, AlreadyBroken, NotRegistered };
    struct IncomingJointResult
    {
        IncomingJointStatus Status = IncomingJointStatus::NotRegistered;
        uint32_t JointId = UINT32_MAX, ChildBody = UINT32_MAX, ParentBody = UINT32_MAX, ParentNode = UINT32_MAX;
    };

    // owner별 skeletal rig의 body·관절·인접 pair 수명을 관리한다.
    // world는 PhysicsSystem이 소유하고 여기서는 참조만 한다.
    class SkeletalPhysicsSystem
    {
    public:
        // 공유 world를 연결하며 소유권은 갖지 않는다.
        explicit SkeletalPhysicsSystem(MiniPhysics::PhysicsWorld& world) : m_World(world) {}
        // 남은 rig를 world보다 먼저 해제한다.
        ~SkeletalPhysicsSystem() { Clear(); }
        SkeletalPhysicsSystem(const SkeletalPhysicsSystem&) = delete;
        SkeletalPhysicsSystem& operator=(const SkeletalPhysicsSystem&) = delete;
        // 자산을 검증하고 body별 초기 월드 원점 frame으로 Kinematic body·관절·인접 pair 제외를 만든다.
        // 어느 단계든 실패하면 이미 만든 자원을 역순으로 정리하고 false를 반환한다.
        bool Register(ObjectId owner, const MiniPhysics::SkeletalPhysicsAsset& asset,
            const std::vector<uint32_t>& nodeParents,
            const std::vector<MiniPhysics::SkeletalRigidFrame>& bodyWorldFrames);
        // E와 본 pose에서 배율을 분리하고 Kinematic rig를 등록한다.
        bool RegisterFromPose(ObjectId owner, const MiniPhysics::SkeletalPhysicsAsset& asset,
            const std::vector<uint32_t>& nodeParents, const Math::Matrix4& modelToWorld,
            const std::vector<Math::Matrix4>& nodePoses);
        // 모든 frame·handle을 선검증하고 Kinematic 목표만 갱신한다.
        bool UpdateKinematicTargets(ObjectId owner, const Math::Matrix4& modelToWorld,
            const std::vector<Math::Matrix4>& nodePoses, float fixedDt);
        // 저장한 목표와 COM 속도를 읽으며 실패하면 출력을 보존한다.
        bool GetBodyTarget(ObjectId owner, uint32_t bodyId, SkeletalBodyTarget& target) const;
        // 진단 평면 배치를 위해 BuildBoxBody의 월드 중심과 축별 전체 크기를 읽는다.
        bool GetBodyBox(ObjectId owner, uint32_t node, Math::Vector3& center, Math::Vector3& size) const
        {
            // 등록된 자산에서 요청한 본의 convex 상자를 찾는다.
            const auto found = m_Rigs.find(owner);
            if (found == m_Rigs.end()) return false;
            const auto& rig = found->second;
            for (size_t i = 0; i < rig.Asset.Bodies.size(); ++i)
            {
                const auto& body = rig.Asset.Bodies[i];
                if (body.Node != node) continue;

                // body 원점이 상자 중심이며 크기는 등록된 미터 단위를 그대로 쓴다.
                std::array<double, 3> position;
                std::array<double, 4> rotation;
                if (!m_World.GetBodyPose(rig.Bodies[i], position, rotation)) return false;
                center = Math::Vector3(float(position[0]), float(position[1]), float(position[2]));
                size = Math::Vector3(float(body.HalfExtentMeters[0] * 2),
                    float(body.HalfExtentMeters[1] * 2), float(body.HalfExtentMeters[2] * 2));
                return true;
            }
            return false;
        }
        // 등록된 runtime body를 owner와 자산 body 및 node 번호로 역조회한다.
        bool FindBody(MiniPhysics::BodyHandle body, ObjectId& owner, uint32_t& bodyId, uint32_t& nodeId) const;
        // 선택 body가 Kinematic이고 incoming이 살아 있는 선분을 모으며 root는 기존 조건을 쓴다.
        void BuildKinematicSegments(ObjectId owner, std::vector<RigSegment>& out,
            std::vector<RigSegment>* unavailable = nullptr) const;
        // 실제 pose·COM·속도·양쪽 anchor를 읽으며 실패하면 출력 전체를 보존한다.
        bool ReadDiagnosticState(ObjectId owner, SkeletalRigState& output) const;
        // 현재 Dynamic body만 등록 배율을 복원한 model node override로 수집한다.
        // 실패하면 호출자의 override 배열을 보존한다.
        bool CollectPoseOverrides(ObjectId owner, const Math::Matrix4& modelToWorld,
            std::vector<NodePhysicsPose>& overrides) const;
        // fixed substep 경계에서 선택 관절만 제거하고 연결된 자식 body들을 물리로 전환한다.
        BreakStatus BreakConstraint(const BreakRequest& request);
        // 상태를 전혀 바꾸지 않고 break 요청을 검증한다.
        // 통과하면 Prepared와 commit 입력을 주고 거절하면 out은 그대로다.
        BreakStatus PrepareBreak(const BreakRequest& request, PreparedBreak& out) const;
        // 검증된 break만 게시하고 topology 세대를 올린다.
        // rig나 body·관절이 사라졌거나 준비 뒤 topology 세대가 바뀌었으면(Stale) 변경 없이 거절한다.
        BreakStatus CommitBreak(PreparedBreak&& prepared);
        // 요청 전체를 먼저 검증하고 겹침이 없을 때만 순차 commit한다.
        // 성공한 break마다 topology 세대가 1씩 오른다.
        // statuses는 요청 순서로 채운다.
        // 하나라도 거절이면 아무것도 바꾸지 않고 false이며 통과한 요청은 BatchRejected다.
        // 서로 겹치는 요청(같은 관절·Remove/Enable 관절·body 공유)은 양쪽 모두 InvalidInput이다.
        // batch 뒤 SensorOverlapCount는 마지막 commit의 값이다.
        bool BreakConstraints(const std::vector<BreakRequest>& requests, std::vector<BreakStatus>& statuses);
        // 선택 본의 body와 가장 가까운 body 조상을 연결하는 incoming 관절을 조회한다.
        IncomingJointResult FindIncomingJoint(ObjectId owner, uint32_t nodeId) const;
        // 성공한 break마다 증가한 topology 번호를 읽으며 미등록 owner이면 0이다.
        uint64_t GetTopologyGeneration(ObjectId owner) const;
        // 관절을 먼저 제거하고 body를 파괴해 pair 제외까지 정리한다.
        // 미등록 owner는 false다.
        bool Unregister(ObjectId owner);
        // 모든 rig를 해제한다.
        // world Shutdown 전에 호출한다.
        void Clear();
        // owner에 등록된 rig가 있는지 읽는다.
        bool IsRegistered(ObjectId owner) const { return m_Rigs.count(owner) != 0; }
        // 등록된 rig 수를 읽는다.
        size_t GetRigCount() const { return m_Rigs.size(); }
        // 등록마다 새로 발급한 번호를 읽으며 미등록이면 0이다.
        uint64_t GetRigGeneration(ObjectId owner) const;
        // 자산 body ID의 runtime handle을 읽으며 없으면 InvalidBody다.
        MiniPhysics::BodyHandle GetBodyHandle(ObjectId owner, uint32_t bodyId) const;
        // 등록된 owner의 실제 sensor body 수를 센다.
        size_t GetSensorCount(ObjectId owner) const;
        // 자산 joint ID의 runtime handle을 읽으며 없으면 InvalidConstraint다.
        MiniPhysics::ConstraintHandle GetConstraintHandle(ObjectId owner, uint32_t jointId) const;
        // 진단용 실패 주입점이다.
        // n번째 자원 생성 단계 직전에 실패하며 0이면 꺼짐이다.
        static uint32_t DiagFailRegistrationStep;

    private:
        friend class PhysicsSystem;
        // 중첩 배치에서만 분할 계획과 함께 제거할 경계를 사용한다.
        BreakStatus PrepareBreak(const BreakRequest& request, PreparedBreak& out,
            const struct BoundaryBreak* plan, const std::vector<MiniPhysics::ConstraintHandle>& removes,
            MiniPhysics::ConstraintBreakDesc* deferred = nullptr) const;
        // 게시 직전 조건을 변경 없이 확인하며 통과하면 Prepared다.
        BreakStatus CheckCommittable(const PreparedBreak& prepared, bool requireTopology) const;
        // 검사 뒤 world에 게시하고 topology 세대를 올린다.
        // requireTopology가 false면 세대 일치를 요구하지 않는다.
        BreakStatus CommitPrepared(PreparedBreak&& prepared, bool requireTopology);
        struct Rig
        {
            uint64_t Generation = 0;
            uint64_t TopologyGeneration = 1;
            std::vector<MiniPhysics::BodyHandle> Bodies;
            std::vector<MiniPhysics::ConstraintHandle> Joints;
            MiniPhysics::SkeletalPhysicsAsset Asset;
            std::vector<uint32_t> NodeParents;
            std::vector<SkeletalBodyTarget> Targets;
            Math::Matrix4 ModelToWorld{ Math::kIdentity };
            float FrameScale = 1;
        };
        // 관절→body 역순으로 world 자원을 정리한다. body 파괴가 pair 제외도 지운다.
        void ReleaseRig(Rig& rig);
        MiniPhysics::PhysicsWorld& m_World;
        std::map<ObjectId, Rig> m_Rigs;
        uint64_t m_NextGeneration = 1;
    };
}

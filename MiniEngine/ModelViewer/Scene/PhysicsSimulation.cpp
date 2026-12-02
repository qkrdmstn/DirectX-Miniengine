#include "PhysicsSystem.h"
#include "Utility.h"
#include "SkeletalPhysicsFrames.h"
#include "SkeletalPatchCopy.h"
#include "SkeletalAutoRig.h"
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace Viewer
{
    // 물리 갱신을 먼저 완료하고 같은 body를 유지한 채 메시 편집을 게시한다.
    bool PhysicsSystem::ApplyMeshEdit(Scene& scene, ObjectId owner, ComponentId meshId, const SceneTransform& world)
    {
        // 다른 장면이나 잠긴 객체, 종속 메시, 잘못된 TRS는 변경 전에 거절한다.
        auto* object = scene.FindObject(owner);
        auto* mesh = object ? object->FindMeshComponent(meshId) : nullptr;
        SceneTransform normalized = world;
        if (&scene != &m_Scene || !object || !object->IsEditable() || !mesh ||
            mesh->GetTransformMode() != MeshTransformMode::WorldIndependent || !normalized.Normalize()) return false;

        // scale의 실제 세 성분을 비트 단위로 비교한다.
        DirectX::XMFLOAT3 oldScale, scale, position;
        DirectX::XMFLOAT4 rotation;
        DirectX::XMStoreFloat3(&oldScale, mesh->GetTransform().GetScale());
        DirectX::XMStoreFloat3(&scale, normalized.GetScale());
        DirectX::XMStoreFloat3(&position, normalized.GetTranslation());
        DirectX::XMStoreFloat4(&rotation, normalized.GetRotation());
        auto entry = m_Bodies.find(Key(owner, meshId));
        const bool hasBody = entry != m_Bodies.end() && entry->second.Handle;
        const bool reshape = hasBody && std::memcmp(&oldScale, &scale, sizeof(scale)) != 0;

        // 정규화된 TRS의 위치 한계를 shape 변경 전에 검사해 실패 시 sleep 상태도 보존한다.
        if (hasBody)
            for (const double p : { double(position.x), double(position.y), double(position.z) })
                if (std::abs(p) > MiniPhysics::PhysicsWorld::MaxBodyPosition) return false;

        // cook 실패는 렌더와 세대를 건드리지 않고 반환한다.
        if (reshape && !m_World.SetBodyShape(entry->second.Handle, mesh->GetCollision(),
            { scale.x, scale.y, scale.z }, MiniPhysics::BodyDesc().MassScale)) return false;

        // 순간이동 실패 시 이전 scale의 shape와 질량으로 복구한다.
        if (hasBody && !m_World.SetBodyTransform(entry->second.Handle,
            { position.x, position.y, position.z }, { rotation.x, rotation.y, rotation.z, rotation.w }))
        {
            if (reshape && !m_World.SetBodyShape(entry->second.Handle, mesh->GetCollision(),
                { oldScale.x, oldScale.y, oldScale.z }, MiniPhysics::BodyDesc().MassScale))
                throw std::runtime_error("Mesh edit shape rollback failed");
            return false;
        }

        // 검증된 TRS를 게시하고 SyncBodies가 기존 body를 유지하도록 세대를 맞춘다.
        if (!mesh->SetTransform(normalized, MeshTransformMode::WorldIndependent)) return false;
        if (hasBody) entry->second.EditGeneration = mesh->GetEditGeneration();
        return true;
    }

    // 삭제·geometry/편집 변경 body를 제거한 뒤 CPU 충돌을 가진 메시를 독립 강체로 등록한다.
    void PhysicsSystem::SyncBodies()
    {
        // 이전 body를 다음 step 전에 정리하고 컴포넌트의 소유 표시도 해제한다.
        for (auto it = m_Bodies.begin(); it != m_Bodies.end();)
        {
            auto* object = m_Scene.FindObject(it->first.first);
            auto* mesh = object ? object->FindMeshComponent(it->first.second) : nullptr;
            const bool current = mesh && !mesh->Attachment && mesh->GetGeometry() == it->second.Geometry &&
                mesh->GetEditGeneration() == it->second.EditGeneration;
            if (current) { ++it; continue; }
            m_World.DestroyBody(it->second.Handle);
            if (mesh) mesh->m_Simulating = false;
            it = m_Bodies.erase(it);
        }
        if (!m_SimulationEnabled) return;

        // 삭제된 바닥 body도 다음 step 전에 정리한다.
        const auto* floor = m_Scene.FindObject(m_FloorOwner);
        if (m_FloorBody && (!floor || !floor->FindMeshComponent(m_FloorMesh)))
        {
            m_World.DestroyBody(m_FloorBody);
            m_FloorBody = MiniPhysics::InvalidBody;
            if (!floor) m_FloorOwner = InvalidObjectId;
            m_FloorMesh = InvalidComponentId;
        }

        // GPU pose 준비 여부와 무관하게 현재 충돌 hull로 등록한다.
        for (const auto& object : m_Scene.GetObjects())
            for (const auto& mesh : object->GetMeshComponents())
            {
                if (object->GetId() == m_FloorOwner) continue;
                const bool detached = std::strcmp(mesh->GetCollisionReason(), "detached kdop") == 0;
                if (mesh->Attachment || !mesh->PublishVisible ||
                    (!detached && mesh->GetCollision().ConvexElems.empty())) continue;
                const Key key(object->GetId(), mesh->GetId());
                const Math::Matrix4 matrix(mesh->GetWorldTransform(object->GetTransform()));
                const auto previous = m_Bodies.find(key);
                if (previous != m_Bodies.end())
                {
                    if (previous->second.Handle || (previous->second.ReservedAtFailure == m_World.GetReservedCount() &&
                        std::memcmp(&previous->second.World, &matrix, sizeof(matrix)) == 0))
                        continue;
                    m_Bodies.erase(previous);
                }

                // 실패 요청도 기록해 같은 입력을 매 프레임 재시도하거나 로그를 반복하지 않는다.
                auto& entry = m_Bodies[key];
                entry.Geometry = mesh->GetGeometry();
                entry.EditGeneration = mesh->GetEditGeneration();
                entry.World = matrix;
                entry.ReservedAtFailure = m_World.GetReservedCount();

                // 부착 해제 조각의 실패만 200자 이내로 식별해 기록한다.
                const auto logDetachedFailure = [&](const char* reason)
                {
                    // 두 ID가 최대 길이여도 전체 로그가 200자를 넘지 않게 제한한다.
                    if (detached)
                        Utility::Printf("Detached piece body failed: owner=%llu mesh=%llu %.100s\n",
                            key.first, key.second, reason);
                };
                if (detached && mesh->GetCollision().ConvexElems.empty())
                {
                    logDetachedFailure("collision unavailable");
                    continue;
                }

                // 기존 TRS 거절 경로에서도 부착 해제 조각의 출처를 기록한다.
                SceneTransform world;
                if (!SceneTransform::TryFromAffine(mesh->GetWorldTransform(object->GetTransform()), world))
                {
                    logDetachedFailure("unsupported world TRS");
                    Utility::Printf("Physics body rejected: owner=%llu mesh=%llu unsupported world TRS\n", key.first, key.second);
                    continue;
                }

                // cook과 용량 예약을 먼저 완료해 실패 시 컴포넌트의 기존 배치를 보존한다.
                using namespace DirectX;
                XMFLOAT3 p, s;
                XMFLOAT4 q;
                XMStoreFloat3(&p, world.GetTranslation());
                XMStoreFloat3(&s, world.GetScale());
                XMStoreFloat4(&q, world.GetRotation());
                MiniPhysics::BodyDesc desc;
                desc.Geometry = &mesh->GetCollision();
                desc.Position = { p.x, p.y, p.z };
                desc.Scale = { s.x, s.y, s.z };
                desc.Rotation = { q.x, q.y, q.z, q.w };

                // 부착 해제 조각만 같은 owner의 rig와 충돌을 제외한다.
                if (detached) desc.CollisionGroup = { object->GetId(), 1 };
                MiniPhysics::PreparedBody prepared;
                std::string error;
                if (!m_World.PrepareBody(desc, prepared, &error))
                {
                    logDetachedFailure(error.c_str());
                    Utility::Printf("Physics body rejected: owner=%llu mesh=%llu %s\n", key.first, key.second, error.c_str());
                    continue;
                }

                // 준비가 끝난 body와 월드 독립 배치를 같은 장면 경계에서 게시한다.
                if (!mesh->MakeWorldIndependent(object->GetTransform()))
                {
                    logDetachedFailure("world independent placement failed");
                    continue;
                }
                entry.Handle = m_World.CommitBody(std::move(prepared), true);
                mesh->m_Simulating = entry.Handle != MiniPhysics::InvalidBody;
                entry.EditGeneration = mesh->GetEditGeneration();
                if (detached && !mesh->m_Simulating)
                {
                    logDetachedFailure("body commit failed");
                    continue;
                }
                Utility::Printf("Physics body registered: owner=%llu mesh=%llu body=%llu\n", key.first, key.second, entry.Handle);
            }
    }

    // 하나의 공통 world에서 조회 body를 격리한 채 simulation을 진행한다.
    bool PhysicsSystem::StepSimulation(float seconds)
    {
        // 비활성 world는 SDK에 진입하지 않는다.
        if (!m_SimulationEnabled || !m_World.Step(seconds)) return false;
        ++m_StepCount;
        return true;
    }

    // 실행 상태가 실제로 바뀔 때만 시계를 비워 pause 시간을 다음 step에 섞지 않는다.
    void PhysicsSystem::SetSimulationRunning(bool running)
    {
        // body의 pose·속도·sleep은 변경하지 않는다.
        if (running == m_Running) return;
        m_Running = running;
        m_StepClock.Reset();
        Utility::Printf("Physics simulation: %s\n", running ? "running" : "paused");
    }

    // 요청을 보관하고 결과 보관 여부를 지정해 다음 실제 substep에서 처리한다.
    uint64_t PhysicsSystem::QueueBreak(const BreakRequest& request, bool keepResult)
    {
        // 단일 요청도 같은 batch 경로와 번호 발급을 사용한다.
        return QueueBreaks({ request }, keepResult);
    }

    // batch 입력을 복사해 제출 시점의 요청별 기대 세대를 보존한다.
    uint64_t PhysicsSystem::QueueBreaks(const std::vector<BreakRequest>& requests, bool keepResult)
    {
        // zero-step과 pause 프레임에서는 요청을 소비하지 않는다.
        const uint64_t id = m_NextBreakRequest++;
        m_PendingBreaks.emplace_back(keepResult ? id : 0, requests);
        return id;
    }

    // 완료된 break 결과를 호출자에게 전달하고 보관 항목을 제거한다.
    bool PhysicsSystem::TryGetBreakResult(uint64_t requestId, BreakStatus& status)
    {
        // 빈 batch에는 단일 결과가 없으므로 소비하지 않는다.
        const auto found = m_BreakResults.find(requestId);
        if (found == m_BreakResults.end() || found->second.empty()) return false;

        // 기존과 같이 성공한 조회에서만 결과를 소비한다.
        std::vector<BreakStatus> statuses;
        if (!TryGetBreakResults(requestId, statuses)) return false;
        status = statuses[0];
        return true;
    }

    // 완료된 batch 결과를 순서대로 전달하고 보관 항목을 제거한다.
    bool PhysicsSystem::TryGetBreakResults(uint64_t requestId, std::vector<BreakStatus>& statuses)
    {
        // 실제 substep 전에는 결과를 만들지 않는다.
        const auto found = m_BreakResults.find(requestId);
        if (found == m_BreakResults.end()) return false;
        statuses = std::move(found->second);
        m_BreakResults.erase(found);
        return true;
    }

    // 새 C로 폐기한 준비물의 대기 요청과 미소비 결과를 함께 제거한다.
    void PhysicsSystem::CancelBreak(uint64_t requestId)
    {
        // 결과를 보관하는 요청 번호만 취소하며 일반 무번호 요청은 유지한다.
        if (!requestId) return;
        for (auto it = m_PendingBreaks.begin(); it != m_PendingBreaks.end();)
            if (it->first == requestId) it = m_PendingBreaks.erase(it);
            else ++it;
        m_BreakResults.erase(requestId);
    }

    // 모든 body가 Kinematic인 rig만 배율 변경 시 해제하고 현재 pose로 다시 등록한다.
    bool PhysicsSystem::RefreshPreloadedRig(const GameObject& object)
    {
        // 모델 없는 fixture와 Dynamic body가 있는 rig는 기존 갱신 경로를 유지한다.
        const auto* instance = object.GetModelInstance();
        if (!instance) return true;
        const auto& rig = m_Skeletal.m_Rigs.at(object.GetId());
        for (const auto body : rig.Bodies)
        {
            MiniPhysics::BodyMotion motion;
            if (!m_World.GetBodyMotion(body, motion) || motion != MiniPhysics::BodyMotion::Kinematic) return true;
        }

        // 등록과 같은 첫 skin section의 E로 배율을 비교한다.
        for (const auto& component : object.GetMeshComponents())
            for (size_t section = 0; section < component->GetGeometry()->GetSections().size(); ++section)
            {
                const auto& mesh = component->GetGeometry()->GetMesh(section);
                if (!mesh.numJoints) continue;
                if (mesh.meshCBV >= instance->GetModel()->m_NumNodes) return true;
                const Math::Matrix4 frame = Math::Matrix4(component->GetWorldTransform(object.GetTransform())) *
                    Math::Matrix4(Math::Invert(component->GetDeformBinding().SourceFrame.ToAffine())) *
                    instance->GetNodeTransforms()[mesh.meshCBV];
                MiniPhysics::SkeletalRigidFrame rigid;
                float scale = 0;
                if (SkeletalFrames::TrySplitUniformFrame(frame, rigid, scale) &&
                    std::abs(scale - rig.FrameScale) <= rig.FrameScale * 1e-4f) return true;

                // 비균일 배율도 등록을 시도하고 실패하면 해제 상태로 이번 owner 갱신을 건너뛴다.
                DirectX::XMFLOAT3 ownerScale;
                DirectX::XMStoreFloat3(&ownerScale, object.GetTransform().GetScale());
                m_Skeletal.Unregister(object.GetId());
                try
                {
                    // 기존 자동 등록 경로가 새 shape와 관절을 현재 배율로 생성한다.
                    if (RegisterAutoRig(m_Scene, object.GetId(), m_Skeletal))
                    {
                        Utility::Printf("RigPreload re-register owner=%s scale=%.6f,%.6f,%.6f\n",
                            object.GetName().c_str(), ownerScale.x, ownerScale.y, ownerScale.z);
                        return true;
                    }
                }
                catch (const std::exception& error)
                {
                    // 등록 도중 예외도 이 owner의 실패 로그로 남긴다.
                    Utility::Printf("RigPreload re-register owner=%s exception=%s\n",
                        object.GetName().c_str(), error.what());
                }

                // 실패한 rig가 writeback에서 다시 예외를 만들지 않도록 남은 등록도 정리한다.
                m_Skeletal.Unregister(object.GetId());
                Utility::Printf("RigPreload re-register owner=%s scale=%.6f,%.6f,%.6f failed; skip kinematic update\n",
                    object.GetName().c_str(), ownerScale.x, ownerScale.y, ownerScale.z);
                return false;
            }
        return true;
    }

    // 실행 중에만 대기 batch를 적용하고 pause 중에는 다음 실행까지 그대로 보관한다.
    void PhysicsSystem::ProcessQueuedBreaks()
    {
        // pause 중에는 batch 전체를 다음 실행까지 그대로 보관한다.
        if (!m_Running) return;
        ApplyQueuedBreaks();
    }

    // 대기 batch를 처리하고 기존 요청별 로그와 진단 계수를 보존한다.
    void PhysicsSystem::ApplyQueuedBreaks()
    {
        // 요청별로 break를 적용하고 결과를 기록한다.
        for (const auto& pending : m_PendingBreaks)
        {
            // 실제 반환값으로 처리 수와 NotFound 수를 함께 기록한다.
            std::vector<BreakStatus> statuses;
            m_Skeletal.BreakConstraints(pending.second, statuses);
            for (size_t index = 0; index < pending.second.size(); ++index)
            {
                const auto& request = pending.second[index];
                const auto status = statuses[index];

                // 적용 직후 owner의 Dynamic body와 실제 sensor 해제 수를 다시 읽는다.
                if (status == BreakStatus::Applied)
                {
                    size_t dynamic = 0, sensorOff = 0;
                    const auto& rig = m_Skeletal.m_Rigs.at(request.Owner);
                    for (auto body : rig.Bodies)
                    {
                        MiniPhysics::BodyMotion motion;
                        if (m_World.GetBodyMotion(body, motion) && motion == MiniPhysics::BodyMotion::Dynamic)
                        {
                            ++dynamic;
                            if (!m_World.IsSensor(body)) ++sensorOff;
                        }
                    }
                    const auto* object = m_Scene.FindObject(request.Owner);
                    // 같은 break의 초기 겹침 쌍 수를 기존 진단 출력에 남긴다.
                    WriteRigPreloadLogSafely([&]
                    {
                        // 진단 문자열 할당도 예외 경계 안에서 수행한다.
                        return "RigSensor overlapIgnore owner=" + (object ? object->GetName() : std::to_string(request.Owner)) +
                            " pairs=" + std::to_string(m_World.SensorOverlapCount()) + "\n";
                    });

                    // 같은 owner의 Dynamic body와 sensor 해제 수를 기록한다.
                    WriteRigPreloadLogSafely([&]
                    {
                        // 진단 문자열 할당도 예외 경계 안에서 수행한다.
                        return "RigSensor break owner=" + (object ? object->GetName() : std::to_string(request.Owner)) +
                            " dynamic=" + std::to_string(dynamic) + " sensorOff=" + std::to_string(sensorOff) + "\n";
                    });
                }

                // 기존 요청 결과와 진단 계수를 갱신한다.
                ++m_QueuedBreakDiagnostics.Processed;
                if (status == BreakStatus::NotFound)
                    ++m_QueuedBreakDiagnostics.NotFound;
                Utility::Printf("Skeletal break: owner=%llu status=%u\n", request.Owner, unsigned(status));
            }
            // 요청별 결과를 batch 하나로 보관한다.
            if (pending.first) m_BreakResults.emplace(pending.first, std::move(statuses));
        }
        m_PendingBreaks.clear();
    }

    // 실제 렌더 section에서 공통 E를 구하고 물리 본에 종속된 Nmesh는 거절한다.
    bool PhysicsSystem::ReadSkeletalPose(const GameObject& object, Math::Matrix4& frame,
        std::vector<Math::Matrix4>& nodes) const
    {
        // 모델 없는 fixture는 Scene pose를 확정할 수 없으므로 등록 대상에서 제외한다.
        const auto* instance = object.GetModelInstance();
        if (!instance) return false;
        const auto& model = *instance->GetModel();
        nodes.assign(instance->GetNodeTransforms(), instance->GetNodeTransforms() + model.m_NumNodes);
        const auto& rig = m_Skeletal.m_Rigs.at(object.GetId());
        frame = Math::Matrix4(object.GetTransform().ToAffine());
        bool found = false;

        // 모든 스킨 section의 E와 본 ancestry를 검사한다.
        for (const auto& component : object.GetMeshComponents())
            for (size_t section = 0; section < component->GetGeometry()->GetSections().size(); ++section)
            {
                const auto& mesh = component->GetGeometry()->GetMesh(section);
                if (!mesh.numJoints) continue;
                if (mesh.meshCBV >= nodes.size() || rig.NodeParents.size() != nodes.size()) return false;
                for (NodeId node = NodeId(mesh.meshCBV); node != MiniPhysics::InvalidSkeletalId; node = rig.NodeParents[node])
                    for (const auto& body : rig.Asset.Bodies)
                        if (body.Node == node) return false;
                const Math::Matrix4 current = Math::Matrix4(component->GetWorldTransform(object.GetTransform())) *
                    Math::Matrix4(Math::Invert(component->GetDeformBinding().SourceFrame.ToAffine())) * nodes[mesh.meshCBV];
                MiniPhysics::SkeletalRigidFrame rigid;
                float scale = 0;
                if (!SkeletalFrames::TrySplitUniformFrame(current, rigid, scale)) return false;
                if (found)
                {
                    DirectX::XMFLOAT4X4 delta;
                    DirectX::XMStoreFloat4x4(&delta, Math::Invert(frame) * current);
                    for (unsigned row = 0; row < 4; ++row)
                        for (unsigned col = 0; col < 4; ++col)
                            if (std::abs(delta.m[row][col] - (row == col ? 1.0f : 0.0f)) > 1e-4f) return false;
                }
                frame = current;
                found = true;
            }
        return true;
    }

    // 물리 override를 animation local에 합성하고 모든 팔레트를 한 번만 확정한다.
    void PhysicsSystem::FinalizeSimulationPoses()
    {
        // 등록 owner는 Dynamic 본만 덮어쓰고 나머지 owner는 기존 평가 결과를 확정한다.
        for (const auto& object : m_Scene.GetObjects())
        {
            if (!object->GetModelInstance()) continue;
            std::vector<NodePhysicsPose> overrides;
            if (m_Skeletal.IsRegistered(object->GetId()))
            {
                Math::Matrix4 frame(Math::kIdentity);
                std::vector<Math::Matrix4> nodes;
                if (!ReadSkeletalPose(*object, frame, nodes) ||
                    !m_Skeletal.CollectPoseOverrides(object->GetId(), frame, overrides))
                    throw std::runtime_error("Unsupported skeletal writeback frame");
            }
            if (!m_Scene.FinalizeObjectPose(object->GetId(), overrides.data(), uint32_t(overrides.size())))
                throw std::runtime_error("Simulation pose finalization failed");
        }
    }

    // 실제 뷰어와 진단이 같은 프레임 경로에서 simulation과 GPU 준비를 수행한다.
    unsigned PhysicsSystem::UpdateFrame(GraphicsContext& context, double deltaSeconds, float animationSeconds)
    {
        // 삭제 body 정리와 고정 substep을 먼저 완료한다.
        const unsigned steps = AdvanceSimulation(deltaSeconds);

        // 물리 여부에 맞는 pose를 렌더 프레임당 한 번 준비한다.
        if (IsSimulationEnabled())
            m_Scene.PrepareMeshes(context);
        else
            m_Scene.Update(context, animationSeconds);
        return steps;
    }

    // 공통 fixed clock 안에서 animation부터 최종 pose까지 진행하고 GPU 준비는 호출자에게 남긴다.
    unsigned PhysicsSystem::AdvanceSimulation(double deltaSeconds)
    {
        // pause 또는 zero-step 프레임에서도 삭제 body는 먼저 제거한다.
        for (auto it = m_Skeletal.m_Rigs.begin(); it != m_Skeletal.m_Rigs.end();)
        {
            const ObjectId owner = it->first;
            ++it;
            if (!m_Scene.FindObject(owner)) m_Skeletal.Unregister(owner);
        }
        SyncBodies();
        const unsigned steps = m_StepClock.Advance(deltaSeconds, m_SimulationEnabled && m_Running);

        // animation 평가와 Kinematic 목표 뒤에 요청을 처리하고 world는 substep마다 한 번만 진행한다.
        for (unsigned i = 0; i < steps; ++i)
        {
            // 이번 substep의 animation pose를 평가한다.
            const float dt = float(PhysicsStepClock::FixedSeconds);
            m_Scene.EvaluateAnimations(dt);

            // 평가된 pose로 모든 Kinematic 목표와 상속 속도를 갱신한다.
            for (const auto& object : m_Scene.GetObjects())
                if (m_Skeletal.IsRegistered(object->GetId()))
                {
                    // 사전 등록 뒤 편집된 배율을 반영하고 재등록 실패 owner는 건너뛴다.
                    if (!RefreshPreloadedRig(*object)) continue;

                    // 기존 frame 검증과 Kinematic 목표 갱신은 그대로 수행한다.
                    Math::Matrix4 frame(Math::kIdentity);
                    std::vector<Math::Matrix4> nodes;
                    if (!ReadSkeletalPose(*object, frame, nodes) ||
                        !m_Skeletal.UpdateKinematicTargets(object->GetId(), frame, nodes, dt))
                        throw std::runtime_error("Unsupported skeletal target frame");
                }

            // 최신 목표를 사용해 대기 중인 break를 소비한다.
            ProcessQueuedBreaks();

            // 공통 world를 고정 시간으로 한 번 진행한다.
            if (!StepSimulation(dt))
                throw std::runtime_error("Physics simulation step failed");

            // 물리 pose를 기록하고 owner별 node와 팔레트를 확정한다.
            ApplyBodyPoses();
            FinalizeSimulationPoses();
        }

        // 대화형 pause에서는 시간 진행 없이 대기 break만 적용해 절단이 게시되게 한다.
        if (steps == 0 && !m_Running && m_FlushBreaksWhilePaused && m_SimulationEnabled && !m_PendingBreaks.empty())
            ApplyQueuedBreaks();

        // 처음 생성된 모델만 dt=0으로 준비하며 기존 zero-step pose와 animation 시간은 보존한다.
        if (m_SimulationEnabled && steps == 0)
            m_Scene.InitializePoses();
        return steps;
    }

    // COM을 보정하지 않고 Jolt가 반환한 body 원점 T/R을 메시의 물리 pose로 기록한다.
    void PhysicsSystem::ApplyBodyPoses()
    {
        // 살아 있는 등록 body만 읽고 scale은 컴포넌트에 남긴다.
        for (const auto& entry : m_Bodies)
        {
            if (!entry.second.Handle) continue;
            auto* object = m_Scene.FindObject(entry.first.first);
            auto* mesh = object ? object->FindMeshComponent(entry.first.second) : nullptr;
            std::array<double, 3> p;
            std::array<double, 4> q;
            if (mesh && m_World.GetBodyPose(entry.second.Handle, p, q))
                mesh->SetPhysicsPose(Math::Vector3(float(p[0]), float(p[1]), float(p[2])),
                    Math::Quaternion(DirectX::XMVectorSet(float(q[0]), float(q[1]), float(q[2]), float(q[3]))));
        }
    }

    // 실패를 기록한 항목을 제외하고 실제 동적 메시 body만 센다.
    size_t PhysicsSystem::GetSimulationBodyCount() const
    {
        // 유효 handle 하나가 메시 body 하나에 대응한다.
        size_t count = 0;
        for (const auto& entry : m_Bodies) if (entry.second.Handle) ++count;
        return count;
    }

    // 등록된 메시 body 중 깨어 있는 것만 센다.
    size_t PhysicsSystem::GetAwakeBodyCount() const
    {
        // 유효 handle 중 Jolt가 활성으로 보고하는 body를 합산한다.
        size_t count = 0;
        for (const auto& entry : m_Bodies)
            if (entry.second.Handle && m_World.IsBodyAwake(entry.second.Handle)) ++count;
        return count;
    }

    // Scene ID로 대응하는 body의 월드 질량 중심을 읽는다.
    bool PhysicsSystem::GetSimulationCenterOfMass(ObjectId owner, ComponentId mesh, std::array<double, 3>& com) const
    {
        // 유효 handle이 있을 때만 world에서 읽는다.
        const auto entry = m_Bodies.find(Key(owner, mesh));
        return entry != m_Bodies.end() && entry->second.Handle && m_World.GetBodyCenterOfMass(entry->second.Handle, com);
    }

    // Scene ID로 대응하는 body의 속도를 읽는다. 등록되지 않았으면 false다.
    bool PhysicsSystem::GetSimulationVelocity(ObjectId owner, ComponentId mesh, std::array<double, 3>& linear, std::array<double, 3>& angular) const
    {
        // 유효 handle이 있을 때만 world에서 읽는다.
        const auto entry = m_Bodies.find(Key(owner, mesh));
        return entry != m_Bodies.end() && entry->second.Handle && m_World.GetBodyVelocity(entry->second.Handle, linear, angular);
    }

    // 정지 중인 진단 부모를 기존 준비 API로 복제해 지정 속도를 부여한다.
    bool PhysicsSystem::SeedVelocityForDiagnostic(ObjectId owner, ComponentId meshId,
        const std::array<double, 3>& linear, const std::array<double, 3>& angular)
    {
        // 진단 시나리오가 허용하지 않았으면 body를 변경하지 않는다.
        if (!DiagAllowBodyMutation)
            return false;

        // 정지된 유효 부모만 대상으로 삼고 기존 body를 보존한 채 준비한다.
        const auto entry = m_Bodies.find(Key(owner, meshId));
        const auto* object = m_Scene.FindObject(owner);
        const auto* mesh = object ? object->FindMeshComponent(meshId) : nullptr;
        if (IsSimulationRunning() || entry == m_Bodies.end() || !entry->second.Handle || !mesh)
            return false;
        SceneTransform world;
        if (!SceneTransform::TryFromAffine(mesh->GetWorldTransform(object->GetTransform()), world))
            return false;

        // 원래 충돌과 월드 배치를 사용하고 미게시 body에만 속도를 쓴다.
        DirectX::XMFLOAT3 p;
        DirectX::XMFLOAT3 scale;
        DirectX::XMFLOAT4 q;
        DirectX::XMStoreFloat3(&p, world.GetTranslation());
        DirectX::XMStoreFloat3(&scale, world.GetScale());
        DirectX::XMStoreFloat4(&q, world.GetRotation());
        MiniPhysics::BodyDesc desc;
        desc.Geometry = &mesh->GetCollision();
        desc.Position = { p.x, p.y, p.z };
        desc.Scale = { scale.x, scale.y, scale.z };
        desc.Rotation = { q.x, q.y, q.z, q.w };
        MiniPhysics::PreparedBody prepared;
        if (!m_World.PrepareBody(desc, prepared) || !m_World.SetPreparedVelocity(prepared, linear, angular))
            return false;

        // 준비가 성공한 뒤 부모 매핑의 body만 교체한다.
        m_World.DestroyBody(entry->second.Handle);
        entry->second.Handle = m_World.CommitBody(std::move(prepared), true);
        return true;
    }

    // 진단용으로 현재 pose에서 위로 lift만큼 옮겨 body를 깨우고, 옮겼으면 컴포넌트 pose에도 바로 반영한다.
    bool PhysicsSystem::NudgeBodyForDiagnostic(ObjectId owner, ComponentId mesh, double lift)
    {
        // 진단 시나리오가 허용하지 않았으면 body를 변경하지 않는다.
        if (!DiagAllowBodyMutation)
            return false;

        // 등록된 body의 현재 pose를 읽는다.
        const auto entry = m_Bodies.find(Key(owner, mesh));
        std::array<double, 3> position;
        std::array<double, 4> rotation;
        if (entry == m_Bodies.end() || !entry->second.Handle || !m_World.GetBodyPose(entry->second.Handle, position, rotation))
            return false;

        // 같은 pose 또는 lift만큼 올린 pose로 순간이동하면 body가 깨어난다.
        position[1] += lift;
        if (!m_World.SetBodyTransform(entry->second.Handle, position, rotation))
            return false;

        // 올렸다면 pose 세대가 바로 바뀌도록 컴포넌트에 반영한다.
        if (lift != 0.0)
            ApplyBodyPoses();
        return true;
    }

    // Scene ID로 대응하는 body의 sleep 상태를 읽는다.
    bool PhysicsSystem::IsSimulationAwake(ObjectId owner, ComponentId mesh) const
    {
        // 없거나 등록에 실패한 항목은 깨어 있지 않다.
        const auto entry = m_Bodies.find(Key(owner, mesh));
        return entry != m_Bodies.end() && m_World.IsBodyAwake(entry->second.Handle);
    }

    // 등록된 메시 body의 상태를 디버그 표시 색 구분용으로 읽는다.
    PhysicsSystem::BodyState PhysicsSystem::GetBodyState(ObjectId owner, ComponentId mesh) const
    {
        // body가 없거나 handle이 비면 None이다.
        const auto entry = m_Bodies.find(Key(owner, mesh));
        if (entry == m_Bodies.end() || !entry->second.Handle)
            return BodyState::None;

        // 유효한 body는 Jolt의 활성 여부로 Awake/Asleep을 나눈다.
        return m_World.IsBodyAwake(entry->second.Handle) ? BodyState::Awake : BodyState::Asleep;
    }

    // 바닥 렌더 메시인지 소유 ID로 비교한다.
    bool PhysicsSystem::IsFloorMesh(ObjectId owner, ComponentId mesh) const
    {
        // 바닥 body가 살아 있고 두 ID가 일치할 때만 참이다.
        return m_FloorBody && owner == m_FloorOwner && mesh == m_FloorMesh;
    }

    // CreateFloor가 만든 Static Box의 중심과 반크기를 돌려준다.
    bool PhysicsSystem::GetFloorBox(std::array<double, 3>& center, std::array<double, 3>& half) const
    {
        // 바닥 body가 없으면 읽을 값이 없다.
        if (!m_FloorBody)
            return false;

        // 저장해 둔 Static Box 값을 복사한다.
        center = m_FloorCenter;
        half = m_FloorHalf;
        return true;
    }
}

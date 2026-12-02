//
// Copyright (c) Microsoft. All rights reserved.
// This code is licensed under the MIT License (MIT).
// THIS CODE IS PROVIDED *AS IS* WITHOUT WARRANTY OF
// ANY KIND, EITHER EXPRESS OR IMPLIED, INCLUDING ANY
// IMPLIED WARRANTIES OF FITNESS FOR A PARTICULAR
// PURPOSE, MERCHANTABILITY, OR NON-INFRINGEMENT.
//
// Developed by Minigraph
//
// Author:  James Stanard
//

#include "GameCore.h"
#include "CameraController.h"
#include "BufferManager.h"
#include "Camera.h"
#include "CommandContext.h"
#include "TemporalEffects.h"
#include "MotionBlur.h"
#include "DepthOfField.h"
#include "PostEffects.h"
#include "SSAO.h"
#include "FXAA.h"
#include "SystemTime.h"
#include "TextRenderer.h"
#include "ParticleEffectManager.h"
#include "GameInput.h"
#include "SponzaRenderer.h"
#include "glTF.h"
#include "Renderer.h"
#include "Model.h"
#include "ModelLoader.h"
#include "ShadowCamera.h"
#include "Display.h"
#include "Scene/ObjectSelection.h"
#include "Scene/GoodCutCases.h"
#include "Scene/TransformGizmo.h"
#include "Scene/CutPlaneSystem.h"
#include "Scene/CutPlaneRenderer.h"
#include "Scene/CuttingSystem.h"
#include "Scene/SkeletalPatchCopy.h"
#include "Scene/CutPerfLog.h"
#include "Scene/PatchSkinning.h"
#include "Scene/SkeletalMaskChecks.h"
#include "Scene/CollisionDebugDraw.h"
#include <algorithm>
#include "Scene/tests/MeshComponentChecks.h"
#include "Scene/tests/PhysicsQueryChecks.h"
#include "Scene/tests/PhysicsSimChecks.h"
#include "Scene/tests/EditTargetChecks.h"
#include "Scene/tests/XbotArmChecks.h"
#include "Scene/tests/SkeletalPhysicsChecks.h"
#include "Scene/SkeletalAutoRig.h"
#include "Scene/tests/EditApplyChecks.h"
#include "Scene/tests/EditDeleteChecks.h"
#include "Scene/tests/RetiredResourceChecks.h"
#include "Scene/tests/AttachedRecutChecks.h"
#include "Scene/tests/RigBoneCutChecks.h"
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cwchar>
#include <stdexcept>
#include <shellapi.h>

using namespace GameCore;
using namespace Math;
using namespace Graphics;
using namespace std;

using Renderer::MeshSorter;

namespace
{
    struct MAPlaneOptions
    {
        struct Entry
        {
            Vector3 Center{ kZero }, Normal{ kYUnitVector };
            float HalfWidth = 0, HalfHeight = 0;
        };

        bool Enabled = false, IsList = false;
        Vector3 Center{ kZero }, Normal{ kYUnitVector };
        float HalfWidth = 0, HalfHeight = 0;
        std::vector<Entry> Entries;

        // 숫자 전체가 유한한 실수인지 확인한다.
        static float ReadFinite(const std::wstring& text)
        {
            // 빈 값과 숫자 뒤의 불필요한 문자를 거절한다.
            size_t end = 0;
            const float value = std::stof(text, &end);
            if (end != text.size() || !std::isfinite(value))
                throw std::invalid_argument("MA plane values must be finite numbers");
            return value;
        }

        // 쉼표로 구분한 정확히 세 성분을 모델 공간 벡터로 읽는다.
        static Vector3 ReadVector(const std::wstring& text)
        {
            // 구분자 개수를 먼저 확인하고 각 성분 전체를 검증한다.
            const size_t first = text.find(L',');
            const size_t second = first == std::wstring::npos ? first : text.find(L',', first + 1);
            if (second == std::wstring::npos || text.find(L',', second + 1) != std::wstring::npos)
                throw std::invalid_argument("MA plane vectors require x,y,z");
            const float x = ReadFinite(text.substr(0, first));
            const float y = ReadFinite(text.substr(first + 1, second - first - 1));
            const float z = ReadFinite(text.substr(second + 1));
            return Vector3(x, y, z);
        }

        // 원본 토큰의 MA 값 누락을 검사하고 네 평면 인자를 함께 검증한다.
        void Parse()
        {
            // 공통 GPU 절단의 loop 내부 교차 판정은 기본으로 켜며 명시한 값 0에서만 끈다.
            uint32_t loopLocalCross = 1;
            CommandLineArgs::GetInteger(L"cap-loop-local-cross", loopLocalCross);
            MeshCutting::SetCapLoopLocalCross(loopLocalCross == 1);

            // loop 진단은 평면 지정 여부와 무관하게 명시한 값 1에서만 켠다.
            uint32_t loopDiagnostics = 0;
            CommandLineArgs::GetInteger(L"ma-loop-diag", loopDiagnostics);
            Viewer::SkeletalPatchCopy::EnableLoopDiagnostics(loopDiagnostics == 1);

            // 성분 소유권 입력과 성분 추출은 기본으로 켜며 명시한 값 0으로 각각 끈다.
            uint32_t componentOwner = 1, componentExtract = 1;
            CommandLineArgs::GetInteger(L"ma-comp-owner", componentOwner);
            CommandLineArgs::GetInteger(L"ma-comp-extract", componentExtract);
            Viewer::SkeletalPatchCopy::EnableComponentOwnership(componentOwner == 1, componentExtract == 1);

            // 원본 토큰에서 마지막 키와 다음 옵션에 가려진 값 누락을 찾는다.
            const wchar_t* keys[] = { L"ma-plane-center", L"ma-plane-normal",
                L"ma-plane-half-width", L"ma-plane-half-height", L"ma-plane-list" };
            int argc = 0;
            LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
            if (!argv)
                throw std::invalid_argument("MA plane command line tokenization failed");
            bool missingValue = false;
            for (int i = 1; i < argc; ++i)
            {
                // MA 키 바로 뒤의 음수 숫자는 옵션이 아닌 값으로 취급한다.
                for (const wchar_t* key : keys)
                {
                    if (argv[i][0] != L'-' || std::wcscmp(argv[i] + 1, key) != 0)
                        continue;
                    const wchar_t* next = i + 1 < argc ? argv[i + 1] : nullptr;
                    if (!next || (next[0] == L'-' &&
                        !((next[1] >= L'0' && next[1] <= L'9') || next[1] == L'.')))
                        missingValue = true;
                }
            }

            // 예외를 던지기 전에 토큰 메모리를 해제해 기존 거절 경로로 넘긴다.
            LocalFree(argv);
            if (missingValue)
                throw std::invalid_argument("MA plane argument requires a value");

            // 단일 인자와 목록 인자의 지정 여부를 수집해 혼용과 일부 입력을 거절한다.
            std::wstring values[4];
            std::wstring listText;
            unsigned count = 0;
            for (unsigned i = 0; i < 4; ++i)
                count += CommandLineArgs::GetString(keys[i], values[i]) ? 1u : 0u;
            IsList = CommandLineArgs::GetString(keys[4], listText);
            if (IsList && count)
                throw std::invalid_argument("MA plane list cannot be combined with single ma-plane arguments");
            if (!IsList && !count)
                return;
            if (!IsList && count != 4)
                throw std::invalid_argument("MA plane requires all four ma-plane arguments");

            // 목록 모드는 프레임 캡처와 함께 쓸 수 없어 거절한다.
            std::wstring value;
            if (IsList && CommandLineArgs::GetString(L"capture", value))
                throw std::invalid_argument("MA plane list cannot be combined with capture");

            // 기존 시연만 허용하며 본 선택 및 자동 카메라 이동과의 혼용을 막는다.
            if (!CommandLineArgs::GetString(L"skeletal-break-demo", value) || (value != L"1" && value != L"2"))
                throw std::invalid_argument("MA plane requires skeletal-break-demo 1 or 2");
            for (const wchar_t* key : { L"skeletal-break-demo-bone", L"skeletal-break-demo-bone-fraction",
                L"skeletal-break-demo-tilt" })
                if (CommandLineArgs::GetString(key, value))
                    throw std::invalid_argument("MA plane cannot be combined with bone/fraction/tilt");
            if (CommandLineArgs::GetString(L"skeletal-break-demo-cut-time", value) && value == L"auto")
                throw std::invalid_argument("MA plane cannot be combined with cut-time auto");
            if (Viewer::CutPerf::Value(L"cut-perf-focus", 0) != 0)
                throw std::invalid_argument("MA plane cannot be combined with cut-perf-focus");

            // 목록이면 ';'로 항목을 나누고, 단일 인자면 한 항목으로 같은 검증을 거친다.
            if (!IsList)
            {
                Entries.push_back(ReadEntry(values[0], values[1], values[2], values[3]));
            }
            else
            {
                size_t begin = 0;
                while (true)
                {
                    const size_t end = listText.find(L';', begin);
                    Entries.push_back(ReadListEntry(listText.substr(begin, end == std::wstring::npos ? end : end - begin)));
                    if (end == std::wstring::npos)
                        break;
                    begin = end + 1;
                }
            }

            // 첫 항목을 현재 평면으로 선택하고 활성화한다.
            Select(0);
            Enabled = true;
        }

        // 'cx,cy,cz/nx,ny,nz/halfWidth/halfHeight' 항목을 네 값으로 나눠 검증한다.
        static Entry ReadListEntry(const std::wstring& text)
        {
            // 구분자 '/'가 정확히 세 개인 항목만 허용한다.
            std::wstring parts[4];
            size_t begin = 0;
            for (unsigned i = 0; i < 3; ++i)
            {
                const size_t end = text.find(L'/', begin);
                if (end == std::wstring::npos)
                    throw std::invalid_argument("MA plane list entry requires center/normal/halfWidth/halfHeight");
                parts[i] = text.substr(begin, end - begin);
                begin = end + 1;
            }
            parts[3] = text.substr(begin);
            if (parts[3].find(L'/') != std::wstring::npos)
                throw std::invalid_argument("MA plane list entry requires center/normal/halfWidth/halfHeight");
            return ReadEntry(parts[0], parts[1], parts[2], parts[3]);
        }

        // 중심·법선·크기 문자열을 검증하고 정규화한 한 항목으로 만든다.
        static Entry ReadEntry(const std::wstring& center, const std::wstring& normal,
            const std::wstring& halfWidth, const std::wstring& halfHeight)
        {
            // 중심과 크기를 검증하고 법선 길이는 double로 계산해 제곱의 범위 손실을 피한다.
            Entry entry;
            entry.Center = ReadVector(center);
            entry.Normal = ReadVector(normal);
            entry.HalfWidth = ReadFinite(halfWidth);
            entry.HalfHeight = ReadFinite(halfHeight);
            if (entry.HalfWidth <= 0 || entry.HalfHeight <= 0
                || !std::isfinite(2 * entry.HalfWidth) || !std::isfinite(2 * entry.HalfHeight))
                throw std::invalid_argument("MA plane half sizes must be positive with finite full sizes");
            const double x = float(entry.Normal.GetX());
            const double y = float(entry.Normal.GetY());
            const double z = float(entry.Normal.GetZ());
            const double length = std::sqrt(x * x + y * y + z * z);
            if (length == 0)
                throw std::invalid_argument("MA plane normal must be non-zero");
            entry.Normal = Vector3(float(x / length), float(y / length), float(z / length));
            return entry;
        }

        // 순서 번호의 항목을 Build와 로그가 읽는 현재 평면 값으로 복사한다.
        void Select(size_t index)
        {
            // 현재 값만 바꾸고 항목 목록은 유지한다.
            const Entry& entry = Entries[index];
            Center = entry.Center;
            Normal = entry.Normal;
            HalfWidth = entry.HalfWidth;
            HalfHeight = entry.HalfHeight;
        }

        // 모델 공간 기저를 owner affine과 합성해 기존 평면 스냅샷을 만든다.
        bool Build(const AffineTransform& owner, MeshCutting::CutPlaneData& plane) const
        {
            // 법선과 평행하지 않은 결정적 보조축으로 오른손 X/Y/Z 기저를 만든다.
            const Vector3 helper = std::abs(float(Normal.GetY())) < 0.9f
                ? Vector3(kYUnitVector) : Vector3(kXUnitVector);
            const Vector3 axisX = Normalize(Cross(helper, Normal));
            const Vector3 axisZ = Cross(axisX, Normal);
            const AffineTransform local(Matrix3(axisX, Normal, axisZ), Center);

            // 크기와 역전치 법선 및 모서리 검증은 기존 Geometry API에 맡긴다.
            return MeshCutting::TryBuildCutPlaneData({ 2 * HalfWidth, 2 * HalfHeight }, owner * local, plane);
        }
    };

    // -good-cut-demo 사례를 기존 골격 시연 인수로 풀어 인수 표에 채운다.
    // 다른 시연·평면·캡처 인수와 함께 지정하면 거절하고 알 수 없는 사례는 가능한 이름을 알려준다.
    void ApplyGoodCutDemo()
    {
        // 인수가 없으면 아무 것도 바꾸지 않는다.
        std::wstring name;
        if (!CommandLineArgs::GetString(L"good-cut-demo", name))
            return;

        // 직접 지정하는 시연·평면·캡처 인수와의 혼용을 거절한다.
        std::wstring ignored;
        for (const wchar_t* key : { L"skeletal-break-demo", L"skeletal-break-demo-bone", L"skeletal-break-demo-bone-fraction",
            L"ma-plane-center", L"ma-plane-normal", L"ma-plane-half-width", L"ma-plane-half-height",
            L"ma-plane-list", L"capture", L"skeletal-break-demo-cut-time", L"skeletal-break-demo-tilt",
            L"skeletal-break-demo-anim", L"skeletal-break-demo-next", L"skeletal-break-demo-switch",
            L"skeletal-break-demo-unmask" })
            if (CommandLineArgs::GetString(key, ignored))
                throw std::invalid_argument("good-cut-demo cannot be combined with skeletal-break-demo, bone, ma-plane or capture");

        // 사례 이름을 찾고 없으면 가능한 이름 전체를 메시지에 담는다.
        const Viewer::GoodCutCase* found = Viewer::FindGoodCutCase(name);
        if (!found)
        {
            std::string message = "unknown good-cut-demo case; valid:";
            for (const Viewer::GoodCutCase& entry : Viewer::kGoodCutCases)
                message += " " + std::string(entry.Name, entry.Name + std::wcslen(entry.Name));
            throw std::invalid_argument(message);
        }

        // 모델·시작 pose 절단·평면 목록을 직접 지정한 것과 같게 채우고 간격은 지정이 없을 때만 2초로 둔다.
        CommandLineArgs::Set(L"skeletal-break-demo", std::to_wstring(found->DemoModel));
        CommandLineArgs::Set(L"skeletal-break-demo-cut-time", L"0");
        CommandLineArgs::Set(L"ma-plane-list", found->PlaneList);
        if (!CommandLineArgs::GetString(L"skeletal-break-demo-delay", ignored))
            CommandLineArgs::Set(L"skeletal-break-demo-delay", L"2");

        // 분리 충격량은 사용자가 지정하지 않았을 때만 기본값으로 채운다.
        if (!CommandLineArgs::GetString(L"cut-break-impulse", ignored))
            CommandLineArgs::Set(L"cut-break-impulse", L"1.5");
    }
}

class ModelViewer : public GameCore::IGameApp
{
public:

    ModelViewer( void ) {}

    virtual void Startup( void ) override;
    virtual void Cleanup( void ) override;

    virtual void Update( float deltaT ) override;
    virtual void RenderScene( void ) override;
    virtual void RenderUI(GraphicsContext& context) override;
    // 정상 종료 뒤 MA 평면 실패와 기존 자동 판정 결과를 종료 코드로 바꾼다.
    int DiagnosticExitCode() const
    {
        // MA 인자 거절도 정상 정리 뒤 실패 종료 코드로 보고한다.
        if (m_MAArgumentsFailed)
            return 1;

        // MA 평면을 사용하는 시연 실패만 추가로 실패 종료 코드에 반영한다.
        if (m_MAPlane.Enabled && m_SkeletalDemoFailed)
            return 1;

        // 재현은 두 번째 게시까지 통과해야 성공 종료 코드다.
        if (m_RecutRepro)
            return m_RecutApplied[1] && !m_RecutFailed[0] && !m_RecutFailed[1] ? 0 : 1;

        // break 진단과 patch-check 진단의 경계 FAIL을 기존 자동 판정과 함께 종료 코드에 반영한다.
        if ((m_SkeletalPatchBreakChecks || m_SkeletalPatchChecks) && m_SkeletalPatchCopy.HasBoundaryCheckFailure())
        {
            return 1;
        }

        // 중도 종료도 미완료 검사 실패로 처리한다.
        if (m_RigBoneCutChecks.Enabled)
        {
            for (bool pass : m_RigBoneCutChecks.Passed)
            {
                if (!pass)
                    return 1;
            }

            // 모든 판정 통과 후 완료 여부를 확인한다.
            return m_RigBoneCutChecks.Done ? 0 : 1;
        }

        // 재절단 진단도 누락된 판정을 실패로 처리한다.
        if (!m_AttachedRecutChecks.Enabled)
            return 0;
        for (bool pass : m_AttachedRecutChecks.Passed)
        {
            if (!pass)
                return 1;
        }
        if (m_AttachedRecutChecks.Mode >= 2 && !m_AttachedRecutChecks.SecondPassed)
            return 1;

        // 재절단 진단의 완료 여부를 종료 코드로 변환한다.
        return m_AttachedRecutChecks.Done ? 0 : 1;
    }
    // 진단 종료 프레임 이후 GPU 절단 완료를 기다리고 정상 종료한다.
    virtual bool IsDone() override
    {
        // 재현은 결과 이후 최대 120프레임만 관찰하고 독립적으로 종료한다.
        if (m_RecutRepro)
            return (m_RecutResultFrame && m_QueryFrame >= m_RecutResultFrame + 120)
                || IGameApp::IsDone();

        // 재절단 검사는 모든 판정을 기록한 뒤 기존 정리 경로로 종료한다.
        if (m_RigBoneCutChecks.Enabled)
            return m_RigBoneCutChecks.Done;
        if (m_AttachedRecutChecks.Enabled)
            return m_AttachedRecutChecks.Done;

        // 시연 요청 거절이나 게시 실패는 캡처를 기다리지 않고 정리 후 종료한다.
        if (m_SkeletalDemoFailed)
            return true;

        // Xbot 진단 완료 또는 기존 자동 검사 종료 조건을 확인한다.
        if (m_SkeletalMaskDone || m_SkeletalPatchBreakDone || m_XbotArmChecked || m_XbotArmFailed || m_SkeletalChecks.Done || (m_SkeletalPatchChecks && m_SkeletalPatchCheckIndex == 20 && (m_CapturePath.empty() || m_CaptureComplete)))
            return true;

        // 벤치마크 결과 파일을 쓴 뒤에는 남은 GPU 절단이 끝나면 종료한다.
        if (m_BenchmarkWritten && !m_Cutting.IsBusy())
            return true;

        // 시연 연속 캡처를 마친 뒤 기존 자동 종료 조건을 평가한다.
        const bool demoReady = !m_SkeletalBreakDemo || m_MASeqDone || (m_DemoAppliedFrame && (m_CapturePath.empty() || m_DemoCaptured == (m_CaptureCount ? m_CaptureCount : 8u)));

        // 기존 GPU 작업 완료와 사용자 종료 요청을 확인한다.
        return (demoReady && m_QueryExitFrame && m_QueryFrame >= m_QueryExitFrame && !m_Cutting.IsBusy() && !m_AutoCuts && !m_BenchmarkRemaining && m_EditTargetChecks.Finished() && m_EditApplyChecks.Finished() && m_EditDeleteChecks.Finished())
            || (!m_EscapeConsumed && IGameApp::IsDone());
    }

private:

    Viewer::AttachedRecutChecks m_AttachedRecutChecks;
    Viewer::RigBoneCutChecks m_RigBoneCutChecks;

    uint32_t m_SkeletalPatchChecks = 0, m_SkeletalPatchCheckIndex = 0, m_SkeletalPatchCaptured = 0;
    uint32_t m_SkeletalMaskChecks = 0;
    bool m_SkeletalMaskDone = false;
    uint32_t m_SkeletalPatchBreakChecks = 0;
    bool m_SkeletalPatchBreakDone = false;
    uint32_t m_SkeletalBreakDemo = 0, m_DemoAppliedFrame = 0, m_DemoCaptured = 0;
    bool m_SkeletalDemoRequested = false, m_SkeletalDemoFailed = false;
    MAPlaneOptions m_MAPlane;
    bool m_MAArgumentsFailed = false;
    // 목록 절단의 발행 수, 최종 결과 집계, 진행 상태와 직전 최종 결과 시각이다.
    size_t m_MASeqIssued = 0, m_MASeqPublished = 0, m_MASeqRejected = 0;
    bool m_MASeqActive = false, m_MASeqGotPublish = false, m_MASeqDone = false;
    std::chrono::steady_clock::time_point m_MASeqFinishedTime;
    bool m_CutPerfSecondDone = false; // -cut-perf-second-bone의 두 번째 절단을 이미 요청했는지
    bool m_CutPerfThirdDone = false; // ST-4 세 번째 본 진단을 이미 요청했는지
    std::wstring m_CutPerfSecondBone; // 초기화 때 한 번 읽은 두 번째 본
    std::wstring m_CutPerfThirdBone; // 초기화 때 한 번 읽은 선택적 세 번째 본
    float m_DemoDelay = 0, m_DemoCutTime = -1, m_DemoSwitchDelay = 1, m_DemoTilt = 0, m_DemoBoneFraction = 0.5f;
    float m_DemoPlayback = 0, m_DemoPreviousTime = 0;
    uint32_t m_DemoStartClip = 0, m_DemoNextClip = 0, m_DemoStartFrame = 0;
    bool m_DemoSwitched = false;
    std::wstring m_DemoAnim, m_DemoCut, m_DemoNext;
    std::chrono::steady_clock::time_point m_DemoFirstFrame, m_DemoAppliedTime;
    // 시연 클립을 검증하고 자동 절단 시각을 임시 pose에서 선택한다.
    void ConfigureDemoAnimation(Viewer::GameObject& object);
    uint32_t m_RecutRepro = 0, m_RecutRequested[2]{}, m_RecutApplied[2]{};
    uint32_t m_RecutResultFrame = 0, m_RecutCaptured = 0, m_AttachedRecutFrame = 0;
    Viewer::ObjectId m_RecutOwner = Viewer::InvalidObjectId;
    size_t m_RecutBeforePieces = 0;
    bool m_RecutFailed[2]{};
    std::wstring m_RecutBones[2], m_RecutMode;
    // 재현 실패의 요청 번호와 이유를 한 번 기록하고 종료 관찰을 시작한다.
    void FailRecut(const char* reason, uint32_t request)
    {
        // 최초 실패만 최종 판정으로 보존한다.
        if (m_RecutResultFrame) return;
        m_RecutFailed[request - 1] = true;
        m_RecutResultFrame = m_QueryFrame;
        Utility::Printf("RecutRepro FAIL reason=%s request=%u frame=%u\n", reason, request, m_QueryFrame);
    }
    // 절단 대상에 카메라를 한 번 배치하고 다음 사용자 이동의 기준도 맞춘다.
    void FocusBreakCamera(const Vector3& center);
    // MA 평면 항목을 대상 객체의 절단 평면으로 만든다.
    bool BuildMAPlane(const Viewer::GameObject& object, size_t index, MeshCutting::CutPlaneData& plane);
    // MA 평면 목록의 다음 요청을 시점에 맞춰 발행하고 완료를 판정한다.
    void UpdateMAPlaneSequence();
    Viewer::SkeletalPatchCopy m_SkeletalPatchCopy;
    Viewer::SkeletalJointMode m_SkeletalJointMode = Viewer::SkeletalJointMode::Rig;
    Camera m_Camera;
    unique_ptr<CameraController> m_CameraController;

    // 겹친 평면과 스킨 메시의 클릭을 마지막 렌더 깊이로 판정한다.
    Viewer::PickHit PickAtCursor(float x, float y);
    Camera m_PickDepthCamera;
    bool m_PickDepthReady = false;
    ByteAddressBuffer m_PickDepthSample;
    ReadbackBuffer m_PickDepthReadback;
    D3D12_VIEWPORT m_MainViewport;
    D3D12_RECT m_MainScissor;

    Viewer::Scene m_Scene;
    Viewer::PhysicsSystem m_Physics{m_Scene};
    Viewer::CuttingSystem m_Cutting{m_Scene,m_Physics,&m_SkeletalPatchCopy};
    uint32_t m_UsePhysicsQuery = 1, m_PhysicsCapacity = 4096, m_QuerySelfTest = 0;
    uint32_t m_UsePhysicsSim = 1, m_PhysicsSimChecks = 0;
    uint32_t m_QueryExitFrame = 0, m_QueryFrame = 0;
    Viewer::ObjectId m_CutOwner = Viewer::InvalidObjectId, m_ActiveCutPlane = Viewer::InvalidObjectId;
    Viewer::ComponentId m_CutMesh = Viewer::InvalidComponentId;
    uint32_t m_AutoCuts = 0, m_BenchmarkRemaining = 0, m_BenchmarkWarmup = 3, m_AutoCutIndex = 0;
    float m_AutoCutY = 0, m_AutoCutWidth = 1000;
    uint32_t m_CapMode = 0;
    uint32_t m_RepeatCutPlane = 0;
    uint32_t m_CutScene = 0, m_CutOther = 0;
    float m_CutAngle = 0, m_CutStepY = 0;
    float m_CutGap = 0.0f;
    uint32_t m_ExpectedPublications = ~0u, m_Publications = 0;
    uint32_t m_PhysicsCutChecks = 0;
    Viewer::PhysicsCutScenario m_CutScenario;
    uint32_t m_CutWaitFrames = 0;
    uint32_t m_DemoTower = 0;
    float m_DemoCutSeconds = 3.0f;
    bool m_DemoCutDone = false;
    uint32_t m_CutSettleFrames = 0;
    size_t m_BodiesBeforeCuts = 0;
    bool m_PhysicsCutChecked = false;
    std::vector<double> m_CutGpuSamples, m_CutReadySamples;
    std::array<std::vector<double>, 4> m_CutStageSamples;
    char m_BenchmarkText[160] = {};
    char m_BenchmarkStageText[160] = {};
    char m_BenchmarkCapText[256] = {};
    std::wstring m_BenchmarkOutPath;
    bool m_BenchmarkWritten = false;
    std::string m_GpuName;
    Math::Vector3 m_LastCutNormal{Math::kYUnitVector};
    bool m_CaptureComplete = false;
    Viewer::CutPlaneSystem m_CutPlanes{m_Scene};
    Viewer::EditTarget m_Target;
    Viewer::EditTargetChecks m_EditTargetChecks;
    bool m_XbotArmChecked = false;
    bool m_XbotArmFailed = false;
    Viewer::EditApplyChecks m_EditApplyChecks;
    Viewer::EditDeleteChecks m_EditDeleteChecks;
    Viewer::TransformGizmo m_Gizmo;
    Viewer::CollisionDebugDraw m_CollisionDraw;
    Viewer::SkeletalPhysicsChecks m_SkeletalChecks;
    bool m_EscapeConsumed = false;
    Renderer::RenderMode m_RenderMode = Renderer::RenderMode::Solid;
    bool m_ViewDiagnosticPending = false;
    std::wstring m_CapturePath, m_ActiveCapturePath;
    uint32_t m_CaptureFrame = 0;
    uint32_t m_CaptureTargetFrame = 60;
    // 영상용 연속 캡처: -capture-count 장을 -capture-step 프레임 간격으로 저장한다(0이면 기존 단일·시연 규칙).
    uint32_t m_CaptureCount = 0, m_CaptureStep = 1, m_SequenceCaptured = 0;
    uint32_t m_AnimationStepMs = 0;
    bool m_CapturePostPending = false;
    bool m_ComponentChecksPending = false;
    ShadowCamera m_SunShadowCamera;
};

// 정상 자원 정리가 끝난 뒤 재절단 검사 결과를 프로세스 종료 코드로 반환한다.
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int show)
{
    // 엔진이 자원을 정리한 뒤 검사 전용 종료 코드를 반영한다.
    ModelViewer app;
    const int result = GameCore::RunApplication(app, L"ModelViewer", instance, show);
    return result ? result : app.DiagnosticExitCode();
}

ExpVar g_SunLightIntensity("Viewer/Lighting/Sun Light Intensity", 4.0f, 0.0f, 16.0f, 0.1f);
NumVar g_SunOrientation("Viewer/Lighting/Sun Orientation", -0.5f, -100.0f, 100.0f, 0.1f );
NumVar g_SunInclination("Viewer/Lighting/Sun Inclination", 0.75f, 0.0f, 1.0f, 0.01f );
BoolVar g_PhysicsRunning("Viewer/Physics/Running", false);
BoolVar g_ShowCollision("Viewer/Physics/ShowCollision", false);

void ChangeIBLSet(EngineVar::ActionType);
void ChangeIBLBias(EngineVar::ActionType);

DynamicEnumVar g_IBLSet("Viewer/Lighting/Environment", ChangeIBLSet);
std::vector<std::pair<TextureRef, TextureRef>> g_IBLTextures;
NumVar g_IBLBias("Viewer/Lighting/Gloss Reduction", 2.0f, 0.0f, 10.0f, 1.0f, ChangeIBLBias);

void ChangeIBLSet(EngineVar::ActionType)
{
    int setIdx = g_IBLSet - 1;
    if (setIdx < 0)
    {
        Renderer::SetIBLTextures(nullptr, nullptr);
    }
    else
    {
        auto texturePair = g_IBLTextures[setIdx];
        Renderer::SetIBLTextures(texturePair.first, texturePair.second);
    }
}

void ChangeIBLBias(EngineVar::ActionType)
{
    Renderer::SetIBLBias(g_IBLBias);
}

#include <direct.h> // for _getcwd() to check data root path

void LoadIBLTextures()
{
    char CWD[256];
    _getcwd(CWD, 256);

    Utility::Printf("Loading IBL environment maps\n");

    WIN32_FIND_DATA ffd;
    HANDLE hFind = FindFirstFile(L"Textures/*_diffuseIBL.dds", &ffd);

    g_IBLSet.AddEnum(L"None");

    if (hFind != INVALID_HANDLE_VALUE) do
    {
        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;

       std::wstring diffuseFile = ffd.cFileName;
       std::wstring baseFile = diffuseFile; 
       baseFile.resize(baseFile.rfind(L"_diffuseIBL.dds"));
       std::wstring specularFile = baseFile + L"_specularIBL.dds";

       TextureRef diffuseTex = TextureManager::LoadDDSFromFile(L"Textures/" + diffuseFile);
       if (diffuseTex.IsValid())
       {
           TextureRef specularTex = TextureManager::LoadDDSFromFile(L"Textures/" + specularFile);
           if (specularTex.IsValid())
           {
               g_IBLSet.AddEnum(baseFile);
               g_IBLTextures.push_back(std::make_pair(diffuseTex, specularTex));
           }
       }
    }
    while (FindNextFile(hFind, &ffd) != 0);

    FindClose(hFind);

    Utility::Printf("Found %u IBL environment map sets\n", g_IBLTextures.size());

    if (g_IBLTextures.size() > 0)
        g_IBLSet.Increment();
}

// 시연용 큐브 탑의 한 변 길이(m)와 층 사이 초기 틈이다.
constexpr float kDemoTowerSide = 1.6f;
constexpr float kDemoTowerGap = 0.02f;

// 시연용으로 Cube 모델 count개를 층마다 6도씩 비틀어 원점 위에 쌓는다.
void CreateDemoTower(Viewer::Scene& scene, const std::shared_ptr<const Model>& cube, uint32_t count)
{
    // 모델 경계 상자로 가장 긴 변이 kDemoTowerSide가 되는 배율과 중심을 구한다.
    const Vector3 dimensions = cube->m_BoundingBox.GetDimensions();
    const float longest = std::max(float(dimensions.GetX()), std::max(float(dimensions.GetY()), float(dimensions.GetZ())));
    const float scale = kDemoTowerSide / longest;
    const Vector3 center = cube->m_BoundingBox.GetCenter() * scale;

    // 층마다 작은 틈을 두고 Y축으로 조금씩 회전해 모델 중심을 탑 축에 맞춘다.
    for (uint32_t i = 0; i < count; ++i)
    {
        const Quaternion rotation(Vector3(kYUnitVector), float(i) * 6.0f * XM_PI / 180.0f);
        const Vector3 position(0.0f, (kDemoTowerSide + kDemoTowerGap) * (float(i) + 0.5f), 0.0f);
        auto& object = scene.CreateObject("TowerCube" + std::to_string(i), cube);
        object.SetTransform(Viewer::SceneTransform(rotation, Vector3(scale, scale, scale), position - rotation * center));
    }
}

// 벤치마크 화면에 남길 현재 D3D12 장치의 GPU 이름을 읽는다.
static std::string GetDeviceGpuName()
{
    // 장치의 LUID로 DXGI 어댑터를 찾는다.
    Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->EnumAdapterByLuid(Graphics::g_Device->GetAdapterLuid(), IID_PPV_ARGS(&adapter))))
        return "unknown";

    // 어댑터 설명을 UTF-8로 바꾼다. Utility::WideStringToUTF8은 잘못된 플래그로 실패해 쓰지 않는다.
    DXGI_ADAPTER_DESC1 desc;
    char name[128] = {};
    if (FAILED(adapter->GetDesc1(&desc)) ||
        !WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name), nullptr, nullptr))
        return "unknown";

    // 이름과 전용 메모리 크기를 한 줄로 만든다.
    return std::string(name) + " (" + std::to_string(desc.DedicatedVideoMemory >> 20) + " MB)";
}

// 시작 옵션과 모델·물리를 준비하고 최종 배치 pose로 skin owner의 rig를 사전 등록한다.
void ModelViewer::Startup( void )
{
    // 기존 옵션 파싱과 자원 준비 전에 MA 입력 오류를 시연 실패로 확정한다.
    try
    {
        // -good-cut-demo는 다른 옵션을 읽기 전에 기존 인수로 풀어 둔다.
        ApplyGoodCutDemo();
        m_MAPlane.Parse();
    }
    catch (const std::exception& error)
    {
        Viewer::SkeletalPatchCopy::LogDiagnostic("MA plane rejected: %s\n", error.what());
        m_MAArgumentsFailed = true;
        m_SkeletalDemoFailed = true;
        return;
    }

    // 명시한 측정 옵션만 적용하고 옵션이 없으면 기존 VSync 기본값을 유지한다.
    uint32_t vsync = 1;
    if (CommandLineArgs::GetInteger(L"vsync", vsync))
        Display::SetVSyncEnabled(vsync != 0);

    // 후속 본을 한 번 읽어 두 번째 절단 뒤 매 프레임 옵션 조회를 피한다.
    CommandLineArgs::GetString(L"cut-perf-second-bone", m_CutPerfSecondBone);
    CommandLineArgs::GetString(L"cut-perf-third-bone", m_CutPerfThirdBone);

    // 파이프라인 사전 준비보다 먼저 단면 스레드 그룹 크기를 적용한다.
    uint32_t capThreads = 512;
    CommandLineArgs::GetInteger(L"cap-threads", capThreads);
    MeshCutting::SetCapThreads(capThreads);

    // 재현 종속 옵션과 모델 번호를 부작용 전에 검증한다.
    std::wstring recutValue;
    if (CommandLineArgs::GetString(L"skeletal-recut-repro", recutValue))
    {
        if (recutValue != L"1" && recutValue != L"2")
            throw std::invalid_argument("skeletal-recut-repro must be 1 or 2");
        m_RecutRepro = recutValue == L"1" ? 1u : 2u;
    }
    const bool recutFirst = CommandLineArgs::GetString(L"skeletal-recut-repro-first", m_RecutBones[0]);
    const bool recutSecond = CommandLineArgs::GetString(L"skeletal-recut-repro-second", m_RecutBones[1]);
    const bool recutMode = CommandLineArgs::GetString(L"skeletal-recut-repro-mode", m_RecutMode);
    if (!m_RecutRepro && (recutFirst || recutSecond || recutMode))
        throw std::invalid_argument("skeletal-recut-repro-first/second/mode require skeletal-recut-repro");
    if (recutMode && m_RecutMode != L"rig" && m_RecutMode != L"parent")
        throw std::invalid_argument("skeletal-recut-repro-mode must be rig or parent");

    // 재현은 기존 데모 플래그를 켜지 않고 단독 실행만 허용한다.
    if (m_RecutRepro)
    {
        for (const wchar_t* option : { L"skeletal-break-demo", L"skeletal-break-demo-bone",
            L"skeletal-break-demo-delay", L"skeletal-break-demo-anim", L"skeletal-break-demo-cut-time",
            L"skeletal-break-demo-next", L"skeletal-break-demo-switch", L"skeletal-break-demo-tilt", L"skeletal-break-demo-bone-fraction",
            L"skeletal-break-demo-unmask", L"attached-recut-checks", L"rig-bone-cut-checks",
            L"skeletal-union-checks", L"skeletal-patch-offset-copy", L"model", L"demo-cut-sec",
            L"skeletal-multi-cut", L"skeletal-multi-stale", L"skeletal-multi-fail", L"skeletal-multi-reject",
            L"topology-island-viz" })
            if (CommandLineArgs::GetString(option, recutValue))
                throw std::invalid_argument("skeletal-recut-repro cannot be combined with other demos or checks");
    }

    // 원본 마스크 해제 옵션은 골격 절단 시연과 함께 지정해야 한다.
    CommandLineArgs::GetInteger(L"skeletal-break-demo", m_SkeletalBreakDemo);

    // 녹화 재현 옵션은 실제 시연과 함께 사용하고 시간 값 전체를 검증한다.
    std::wstring demoValue;
    for (const wchar_t* option : { L"skeletal-break-demo-delay", L"skeletal-break-demo-anim",
        L"skeletal-break-demo-cut-time", L"skeletal-break-demo-next", L"skeletal-break-demo-switch",
        L"skeletal-break-demo-tilt", L"skeletal-break-demo-bone-fraction" })
        if (CommandLineArgs::GetString(option, demoValue) && !m_SkeletalBreakDemo)
            throw std::invalid_argument("skeletal demo animation options require skeletal-break-demo");
    const auto readSeconds = [](const std::wstring& value)
    {
        // 음수, 비유한 값과 숫자 뒤의 불필요한 문자를 거절한다.
        size_t end = 0;
        const float seconds = std::stof(value, &end);
        if (end != value.size() || !std::isfinite(seconds) || seconds < 0)
            throw std::invalid_argument("skeletal demo seconds must be finite and nonnegative");
        return seconds;
    };
    if (CommandLineArgs::GetString(L"skeletal-break-demo-delay", demoValue)) m_DemoDelay = readSeconds(demoValue);
    if (CommandLineArgs::GetString(L"skeletal-break-demo-switch", demoValue)) m_DemoSwitchDelay = readSeconds(demoValue);
    if (CommandLineArgs::GetString(L"skeletal-break-demo-anim", m_DemoAnim) && m_DemoAnim.empty())
        throw std::invalid_argument("skeletal demo start clip must not be empty");
    if (CommandLineArgs::GetString(L"skeletal-break-demo-next", m_DemoNext) && m_DemoNext.empty())
        throw std::invalid_argument("skeletal demo next clip must not be empty");
    if (CommandLineArgs::GetString(L"skeletal-break-demo-cut-time", m_DemoCut) && m_DemoCut != L"auto")
        m_DemoCutTime = readSeconds(m_DemoCut);

    // 기울기는 양방향 각도를 허용하되 비유한 값과 숫자 뒤의 문자를 거절한다.
    if (CommandLineArgs::GetString(L"skeletal-break-demo-tilt", demoValue))
    {
        size_t end = 0;
        m_DemoTilt = std::stof(demoValue, &end);
        if (end != demoValue.size() || !std::isfinite(m_DemoTilt))
            throw std::invalid_argument("skeletal demo tilt must be finite degrees");
    }

    // 본 절단 위치는 명시한 본의 부모 관절에서 자식 방향으로 0~1 범위만 허용한다.
    if (CommandLineArgs::GetString(L"skeletal-break-demo-bone-fraction", demoValue))
    {
        std::wstring bone;
        if (!CommandLineArgs::GetString(L"skeletal-break-demo-bone", bone) || bone.empty())
            throw std::invalid_argument("skeletal-break-demo-bone-fraction requires skeletal-break-demo-bone");
        m_DemoBoneFraction = readSeconds(demoValue);
        if (m_DemoBoneFraction > 1)
            throw std::invalid_argument("skeletal demo bone fraction must be in [0,1]");
    }

    // 기존 독립 검사 옵션을 읽는다.
    uint32_t attachedRecut = 0;
    CommandLineArgs::GetInteger(L"attached-recut-checks", attachedRecut);
    m_AttachedRecutChecks.Enabled = attachedRecut != 0;
    m_AttachedRecutChecks.Mode = attachedRecut;

    // 본 내부 절단 진단은 별도 실행으로 제한한다.
    uint32_t rigBoneCut = 0;
    CommandLineArgs::GetInteger(L"rig-bone-cut-checks", rigBoneCut);
    m_RigBoneCutChecks.Enabled = rigBoneCut != 0;
    if (rigBoneCut && attachedRecut)
        throw std::invalid_argument("rig-bone-cut-checks cannot be combined with attached-recut-checks");

    // 위상 아일랜드 시각화는 절단을 하지 않으므로 부착 재절단 검사와 함께 쓰지 않는다.
    uint32_t topologyViz = 0;
    CommandLineArgs::GetInteger(L"topology-island-viz", topologyViz);
    if (topologyViz && attachedRecut)
        throw std::invalid_argument("topology-island-viz cannot be combined with attached-recut-checks");

    // 숨김 해제 옵션은 기존 시연의 실행 여부를 확인한다.
    std::wstring unmaskValue;
    if (CommandLineArgs::GetString(L"skeletal-break-demo-unmask", unmaskValue) && !m_SkeletalBreakDemo)
        throw std::invalid_argument("skeletal-break-demo-unmask requires skeletal-break-demo");

    // 시연과 자동 검사·벤치마크의 동시 지정을 부작용 발생 전에 거절한다.
    if (m_SkeletalBreakDemo || m_RecutRepro || m_AttachedRecutChecks.Enabled || m_RigBoneCutChecks.Enabled)
    {
        std::wstring value;
        for (const wchar_t* option : { L"skeletal-patch-break-checks", L"skeletal-patch-checks",
            L"skeletal-mask-checks", L"skeletal-auto-rig-checks", L"skeletal-break-checks",
            L"skeletal-break-xbot", L"xbot-arm-checks", L"edit-target-checks", L"edit-apply-checks",
            L"edit-delete-checks", L"retired-resource-checks", L"component-checks",
            L"physics-sim-checks", L"physics-query-checks", L"physics-query-self-test",
            L"physics-cut-checks", L"physics-cut-scenario", L"cut", L"cut-benchmark",
            L"cut-benchmark-out", L"cut-scene", L"cut-transform-checks", L"cut-validate",
            L"cut-expect-loops", L"cut-expect-publications", L"demo-tower" })
        {
            if (CommandLineArgs::GetString(option, value))
                throw std::invalid_argument("skeletal-break-demo/skeletal-recut-repro cannot be combined with automatic checks, cuts or benchmarks");
        }
    }

    // 검사 전용 실행은 외부 demo·장면·캡처 옵션을 거절하고 demo 1 준비를 재사용한다.
    if (m_AttachedRecutChecks.Enabled || m_RigBoneCutChecks.Enabled)
    {
        std::wstring value;
        for (const wchar_t* option : { L"skeletal-break-demo", L"skeletal-break-demo-unmask", L"model",
            L"skeletal-break-demo-delay", L"skeletal-break-demo-anim", L"skeletal-break-demo-cut-time",
            L"skeletal-break-demo-next", L"skeletal-break-demo-switch", L"skeletal-break-demo-tilt", L"skeletal-break-demo-bone-fraction",
            L"capture-frame", L"animation-step-ms", L"view", L"collision-draw", L"collision-draw-log",
            L"skeletal-patch-offset-copy", L"physics-query-exit", L"cut-y", L"cut-width", L"cut-repeat-plane",
            L"cut-other", L"cut-angle", L"cut-step-y", L"cut-gap", L"cap-mode", L"cut-count-first",
            L"cut-empty-side", L"collision-log", L"demo-cut-sec" })
            if (CommandLineArgs::GetString(option, value))
                throw std::invalid_argument("attached-recut-checks cannot be combined with diagnostics or demos");

        // 부착 재절단 검사만 기존 break 시연 준비를 사용한다.
        if (m_AttachedRecutChecks.Enabled)
            m_SkeletalBreakDemo = 1;
    }

    // 자동 rig 진단 옵션을 읽고 기존 종료 프레임 경로를 사용한다.
    uint32_t autoRigChecks = 0;
    CommandLineArgs::GetInteger(L"skeletal-auto-rig-checks", autoRigChecks);
    uint32_t physicsQueryChecks = 0;

    // 편집 대상 pick 진단 옵션을 읽는다.
    uint32_t editTargetChecks = 0;
    CommandLineArgs::GetInteger(L"edit-target-checks",editTargetChecks);
    m_EditTargetChecks.Enable(editTargetChecks != 0);
    uint32_t editApplyChecks = 0;
    CommandLineArgs::GetInteger(L"edit-apply-checks",editApplyChecks);
    m_EditApplyChecks.Enable(editApplyChecks != 0);

    // 조각과 owner 삭제 진단 옵션을 읽는다.
    uint32_t editDeleteChecks = 0;
    CommandLineArgs::GetInteger(L"edit-delete-checks",editDeleteChecks);
    m_EditDeleteChecks.Enable(editDeleteChecks != 0);

    // 물리 조회·시뮬레이션 옵션을 읽는다.
    CommandLineArgs::GetInteger(L"physics-query",m_UsePhysicsQuery);
    CommandLineArgs::GetInteger(L"physics-sim",m_UsePhysicsSim);
    CommandLineArgs::GetInteger(L"physics-sim-checks",m_PhysicsSimChecks);

    // 골격 진단은 공통 simulation을 켜고 fixture 또는 기존 Xbot을 검사한다.
    uint32_t skeletalChecks = 0;
    CommandLineArgs::GetInteger(L"skeletal-break-checks", skeletalChecks);
    m_SkeletalChecks.Enabled = skeletalChecks == 1;
    uint32_t skeletalXbot = 0;
    CommandLineArgs::GetInteger(L"skeletal-break-xbot", skeletalXbot);
    m_SkeletalChecks.Xbot = skeletalXbot == 1;
    m_SkeletalChecks.Enabled |= m_SkeletalChecks.Xbot;
    if (m_SkeletalChecks.Enabled) m_UsePhysicsSim = 1;

    // 충돌 표시와 물리 조회 진단 옵션을 읽는다.
    uint32_t collisionDraw = 0;
    if (CommandLineArgs::GetInteger(L"collision-draw",collisionDraw))
        g_ShowCollision = collisionDraw != 0;
    uint32_t collisionDrawLog = 0;
    CommandLineArgs::GetInteger(L"collision-draw-log",collisionDrawLog);
    m_CollisionDraw.SetLogging(collisionDrawLog != 0);
    CommandLineArgs::GetInteger(L"physics-query-checks",physicsQueryChecks);
    CommandLineArgs::GetInteger(L"physics-query-capacity",m_PhysicsCapacity);
    CommandLineArgs::GetInteger(L"physics-query-self-test",m_QuerySelfTest);
    CommandLineArgs::GetInteger(L"physics-query-exit",m_QueryExitFrame);
    m_Physics.Initialize(m_UsePhysicsQuery != 0,m_PhysicsCapacity);
    m_Physics.ValidateQueries = physicsQueryChecks != 0;
    CommandLineArgs::GetString(L"capture", m_CapturePath);
    uint32_t computePose;
    if (CommandLineArgs::GetInteger(L"compute-pose", computePose))
        Renderer::UseComputePose = computePose != 0;
    if (!m_CapturePath.empty())
    {
        uint32_t targetFrame;
        if (CommandLineArgs::GetInteger(L"capture-frame", targetFrame) && targetFrame > 0)
            m_CaptureTargetFrame = targetFrame;
        CommandLineArgs::GetInteger(L"animation-step-ms", m_AnimationStepMs);

        // 영상용 연속 캡처 장수와 간격을 읽는다.
        CommandLineArgs::GetInteger(L"capture-count", m_CaptureCount);
        CommandLineArgs::GetInteger(L"capture-step", m_CaptureStep);
        m_CaptureStep = std::max(1u, m_CaptureStep);
        Utility::Printf("ModelViewer capture: computePose=%u, frame=%u, animationStepMs=%u\n",
            Renderer::UseComputePose ? 1u : 0u, m_CaptureTargetFrame, m_AnimationStepMs);
    }
    uint32_t viewMode;
    if (CommandLineArgs::GetInteger(L"view", viewMode) && viewMode <= 2)
    {
        m_RenderMode = static_cast<Renderer::RenderMode>(viewMode);
        m_ViewDiagnosticPending = true;
        Utility::Printf("ModelViewer diagnostic: initial view=%u\n", viewMode);
    }

    if (!GameInput::SetMouseExclusive(false))
        Utility::Printf("Unable to enable the ModelViewer free cursor.\n");
    MotionBlur::Enable = false;
    // Camera-only velocity cannot reproject independently moving objects or skins.
    TemporalEffects::EnableTAA = false;
    FXAA::Enable = true;
    PostEffects::EnableHDR = true;
    PostEffects::EnableAdaptation = true;
    SSAO::Enable = true;

    Renderer::Initialize();
    m_GpuName = GetDeviceGpuName();

    // 요청된 경우 queue 자원 지연 해제 검사를 모델 로딩 전에 실행한다.
    uint32_t retiredResourceChecks = 0;
    if (CommandLineArgs::GetInteger(L"retired-resource-checks", retiredResourceChecks)
        && retiredResourceChecks == 1)
        Viewer::RetiredResourceChecks::Run();

    LoadIBLTextures();

    std::wstring gltfFileName;

    bool forceRebuild = false;
    uint32_t rebuildValue;
    if (CommandLineArgs::GetInteger(L"rebuild", rebuildValue))
        forceRebuild = rebuildValue != 0;

    // 큐브 탑 시연 옵션을 읽는다. 켜면 기본 모델 대신 탑만 만든다.
    CommandLineArgs::GetInteger(L"demo-tower", m_DemoTower);
    CommandLineArgs::GetFloat(L"demo-cut-sec", m_DemoCutSeconds);
    m_DemoTower = std::min(m_DemoTower, 16u);

    // 진단·자동 절단 옵션은 뒤에서 해석하더라도 추가 모델 로딩 전에 격리한다.
    CommandLineArgs::GetInteger(L"skeletal-mask-checks", m_SkeletalMaskChecks);
    CommandLineArgs::GetInteger(L"skeletal-patch-checks", m_SkeletalPatchChecks);
    CommandLineArgs::GetInteger(L"skeletal-patch-break-checks", m_SkeletalPatchBreakChecks);
    CommandLineArgs::GetInteger(L"skeletal-break-demo", m_SkeletalBreakDemo);
    if (m_SkeletalBreakDemo > 2) throw std::runtime_error("skeletal-break-demo must be 1 or 2");
    if (m_SkeletalBreakDemo) m_DemoTower = 0;

    // 실제 절단과 낙하 진단에는 물리 시뮬레이션을 준비한다.
    if (m_SkeletalPatchBreakChecks || m_SkeletalBreakDemo || m_RecutRepro || m_RigBoneCutChecks.Enabled)
        m_UsePhysicsSim = 1;

    // 시작 모드를 검증하며 생략 시 Rig를 유지한다.
    std::wstring jointMode;
    if (CommandLineArgs::GetString(L"skeletal-joint-mode", jointMode))
    {
        if (jointMode != L"rig" && jointMode != L"parent" && jointMode != L"influence")
            throw std::runtime_error("skeletal-joint-mode must be rig, parent or influence");
        m_SkeletalJointMode = jointMode == L"rig" ? Viewer::SkeletalJointMode::Rig : jointMode == L"influence" ? Viewer::SkeletalJointMode::Influence : Viewer::SkeletalJointMode::Parent;
    }
    bool diagnosticScene = false;
    std::wstring diagnosticValue;
    for (const wchar_t* option : { L"edit-target-checks", L"edit-apply-checks", L"edit-delete-checks",
        L"physics-sim-checks", L"skeletal-break-checks", L"skeletal-break-xbot", L"xbot-arm-checks",
        L"collision-draw", L"collision-draw-log", L"physics-query-checks", L"physics-query-self-test",
        L"physics-query-exit", L"view", L"skeletal-break-demo", L"skeletal-break-demo-unmask", L"skeletal-break-demo-bone",
        L"skeletal-break-demo-delay", L"skeletal-break-demo-anim", L"skeletal-break-demo-cut-time",
        L"skeletal-break-demo-next", L"skeletal-break-demo-switch", L"skeletal-break-demo-tilt", L"skeletal-break-demo-bone-fraction",
        L"capture", L"capture-frame", L"animation-step-ms",
        L"retired-resource-checks", L"component-checks", L"cut", L"cut-benchmark", L"cut-benchmark-out", L"cap-threads",
        L"cut-y", L"cut-width", L"cut-repeat-plane", L"cut-scene", L"cut-other", L"cut-angle",
        L"cut-step-y", L"cut-gap", L"cut-expect-publications", L"physics-cut-checks",
        L"physics-cut-scenario", L"cut-transform-checks", L"cut-validate", L"cut-expect-loops", L"cap-mode" })
        diagnosticScene |= CommandLineArgs::GetString(option, diagnosticValue);
    const bool defaultScene = m_SkeletalBreakDemo || m_RecutRepro || (!m_DemoTower && !CommandLineArgs::GetString(L"model", gltfFileName));

    if (m_DemoTower)
        CreateDemoTower(m_Scene, Renderer::LoadModel(L"Models/cube.glb", forceRebuild), m_DemoTower);
    else if (defaultScene)
    {
        // 기본 장면에 정적 대형 Dragon 모델을 포함해 여러 절단 후보를 함께 확인한다.
        m_Scene.CreateObject("Cube", Renderer::LoadModel(L"Models/cube.glb", forceRebuild));
        m_Scene.CreateObject("Bunny", Renderer::LoadModel(L"Models/bunny.glb", forceRebuild));
        m_Scene.CreateObject("Dragon", Renderer::LoadModel(L"Models/dragon.glb", forceRebuild));
        auto& xbot = m_Scene.CreateObject("Xbot", Renderer::LoadModel(L"Models/Xbot.glb", forceRebuild));
        if (m_SkeletalBreakDemo == 1) ConfigureDemoAnimation(xbot);
        else xbot.PlayAnimation(0);

        // 기존 네 모델 뒤에 연속 피부 검증 모델을 추가하고 첫 클립을 반복한다.
        if (!diagnosticScene || m_SkeletalPatchChecks || m_SkeletalPatchBreakChecks || m_SkeletalBreakDemo || m_RecutRepro || autoRigChecks)
        {
            const auto model = Renderer::LoadModel(L"Models/CesiumMan.glb", forceRebuild);
            auto& cesium = m_Scene.CreateObject("CesiumMan", model);
            if (m_SkeletalBreakDemo == 2) ConfigureDemoAnimation(cesium);
            else cesium.PlayAnimation(0);
            Utility::Printf("CesiumMan loaded: meshes=%u animations=%u\n", model->m_NumMeshes, model->m_NumAnimations);
        }
    }
    else
    {
        m_Scene.CreateObject("Model", Renderer::LoadModel(gltfFileName, forceRebuild)).LoopAllAnimations();
    }

    // 생성 표면/cap의 렌더 PSO도 첫 결과 게시가 아닌 로딩 단계에 준비한다.
    MeshCutting::GpuMeshCutter::Prepare();
    {
        // 첫 절단의 지연 초기화를 시작 시 옮기고 CPU 비용을 따로 기록한다.
        Viewer::CutPerf::Cpu cutPerfPrewarm("Prewarm-skeletal-cut");
        Viewer::PrewarmSkeletalCutPipelines();
    }
    Renderer::GetPSO(31);
    for (const auto& object : m_Scene.GetObjects())
        for (const auto& component : object->GetMeshComponents())
            for (size_t section=0;section<component->GetGeometry()->GetSections().size();++section)
            {
                const uint16_t flags=component->GetGeometry()->GetMesh(section).psoFlags;
                if (!(flags&PSOFlags::kHasSkin)) Renderer::GetPSO(uint16_t(flags|PSOFlags::kHasUV0));

                // 패치 추출과 cutter가 생성하는 표면·cap 레이아웃을 실제 mesh 없이 준비한다.
                Renderer::GetPSO(uint16_t((flags & ~PSOFlags::kHasSkin) | 31));
            }

    // 기본 장면 중심은 객체 수 대신 기존 네 모델의 고정 배치를 기준으로 정한다.
    size_t index = 0;
    for (const auto& object : m_Scene.GetObjects())
    {
        const ModelInstance* model = object->GetModelInstance();
        if (m_DemoTower || !model || float(model->GetModel()->m_BoundingSphere.GetRadius()) <= 0.0f)
            continue;
        const float scale = 2.0f / float(model->GetModel()->m_BoundingSphere.GetRadius());
        const float x = defaultScene ? -7.5f + float(index++) * 5.0f : 0.0f;
        object->SetTransform(UniformTransform(Quaternion(kIdentity), scale,
            Vector3(x, 0.0f, 0.0f) - model->GetModel()->m_BoundingSphere.GetCenter() * scale));
    }

    // 정규화된 기본 장면에서 진단하고 실패도 정상 정리 경로로 전달한다.
    try
    {
        m_XbotArmChecked = Viewer::RunXbotArmChecks(m_Scene);
    }
    catch (const std::exception& error)
    {
        // 실패 상태와 이유를 남기고 Startup을 마쳐 IsDone으로 종료한다.
        m_XbotArmFailed = true;
        Utility::Printf("BC-00 FAILED: %s\n", error.what());
        std::ofstream log("XbotArmChecks.log", std::ios::app);
        log << "BC-00 FAILED: " << error.what() << "\n";
    }

    uint32_t componentChecks = 0;
    if (CommandLineArgs::GetInteger(L"component-checks", componentChecks) && componentChecks == 1)
    {
        Viewer::PrepareMeshComponentChecks(m_Scene);
        m_ComponentChecksPending = true;
    }
    m_ActiveCutPlane = m_CutPlanes.CreatePlane({4.0f, 4.0f}, Viewer::SceneTransform(kIdentity));
    CommandLineArgs::GetInteger(L"cut", m_AutoCuts);
    CommandLineArgs::GetInteger(L"cut-benchmark", m_BenchmarkRemaining);
    CommandLineArgs::GetString(L"cut-benchmark-out", m_BenchmarkOutPath);
    CommandLineArgs::GetFloat(L"cut-y", m_AutoCutY);
    CommandLineArgs::GetFloat(L"cut-width",m_AutoCutWidth);
    CommandLineArgs::GetInteger(L"cut-repeat-plane",m_RepeatCutPlane);
    CommandLineArgs::GetInteger(L"cut-scene",m_CutScene);
    CommandLineArgs::GetInteger(L"cut-other",m_CutOther);
    CommandLineArgs::GetFloat(L"cut-angle",m_CutAngle);
    CommandLineArgs::GetFloat(L"cut-step-y",m_CutStepY);
    CommandLineArgs::GetFloat(L"cut-gap",m_CutGap);
    if (!std::isfinite(m_CutGap) || m_CutGap < 0)
        throw std::invalid_argument("cut-gap must be finite and nonnegative");
    CommandLineArgs::GetInteger(L"cut-expect-publications",m_ExpectedPublications);
    CommandLineArgs::GetInteger(L"physics-cut-checks",m_PhysicsCutChecks);
    std::wstring cutScenario;
    if (CommandLineArgs::GetString(L"physics-cut-scenario",cutScenario))
        m_CutScenario.Configure(cutScenario,m_Cutting);

    // 세 검사 옵션의 기본 실행 상태를 정하고 명시적인 시작 옵션을 우선 적용한다.
    uint32_t physicsRunning = (m_PhysicsSimChecks != 0 || m_PhysicsCutChecks != 0 || m_CutScenario.Active() || m_DemoTower != 0) ? 1u : 0u;
    CommandLineArgs::GetInteger(L"physics-running",physicsRunning);
    g_PhysicsRunning = m_SkeletalBreakDemo || m_RecutRepro || m_RigBoneCutChecks.Enabled || physicsRunning != 0;

    // 절단 대상의 변환 검사 옵션을 적용한다.
    uint32_t transformChecks = 0;
    if (CommandLineArgs::GetInteger(L"cut-transform-checks",transformChecks) && transformChecks)
    {
        for (const auto& object : m_Scene.GetObjects())
        {
            if (object->GetMeshComponents().empty()) continue;
            auto owner = object->GetTransform();
            owner.SetRotation(Quaternion(Vector3(kYUnitVector),0.4f)*Quaternion(Vector3(kXUnitVector),0.2f));
            owner.SetScale(owner.GetScale()*Vector3(0.8f,1.4f,0.6f));
            object->SetTransform(owner);
            Viewer::DeformBinding binding;
            binding.SourceFrame = Viewer::SceneTransform(Quaternion(Vector3(kZUnitVector),0.3f),Vector3(1.2f,0.9f,1.1f),Vector3(0.1f,0.05f,-0.1f));
            object->GetMeshComponents().front()->SetPlacement(binding.SourceFrame,Viewer::MeshTransformMode::Attached,binding);
        }
    }
    uint32_t validateCut = 0;
    CommandLineArgs::GetInteger(L"cut-validate", validateCut);
    m_Cutting.ValidateResults = validateCut != 0;
    CommandLineArgs::GetInteger(L"cut-expect-loops",m_Cutting.ExpectedMinimumLoops);
    CommandLineArgs::GetInteger(L"cap-mode", m_CapMode);
    m_CapMode = std::min(m_CapMode, 2u);
    if (m_CutScene && m_BenchmarkRemaining)
        throw std::invalid_argument("cut-scene and cut-benchmark cannot be combined");
    if (m_BenchmarkRemaining) m_BenchmarkRemaining += m_BenchmarkWarmup;
    for (const auto& object : m_Scene.GetObjects())
        if (!object->GetMeshComponents().empty())
        { m_CutOwner = object->GetId(); m_CutMesh = object->GetMeshComponents().front()->GetId(); break; }

    // 기본 장면과 큐브 탑에 맞는 시작 시점을 선택한다.
    if (m_DemoTower)
        m_Camera.SetEyeAtUp(Vector3(12.0f, 6.0f, 16.0f), Vector3(0.0f, 3.5f, 0.0f), Vector3(kYUnitVector));
    else
        m_Camera.SetEyeAtUp(Vector3(10.0f, 7.0f, 15.0f), Vector3(kZero), Vector3(kYUnitVector));

    // Xbot 진단은 객체 순서와 무관하게 실제 모델 중심에서 왼팔과 바닥을 크게 담는다.
    if (m_SkeletalChecks.Xbot)
        for (const auto& object : m_Scene.GetObjects())
            if (object->GetName() == "Xbot" && object->GetModelInstance())
            {
                const Vector3 center = object->GetTransform().ToAffine() *
                    object->GetModelInstance()->GetModel()->m_BoundingSphere.GetCenter();
                const Vector3 target = center + Vector3(0.5f, -0.15f, 0.0f);
                m_Camera.SetEyeAtUp(target + Vector3(0.0f, 0.0f, 2.8f), target, Vector3(kYUnitVector));
                break;
            }

    // 골격 파괴 시연은 대상 캐릭터 전신이 보이도록 시작 시점을 한 번만 고정하되 Xbot 진단 시점은 덮어쓰지 않는다.
    if ((m_SkeletalBreakDemo == 1 || m_SkeletalBreakDemo == 2) && !m_SkeletalChecks.Xbot)
        for (const auto& object : m_Scene.GetObjects())
            if (object->GetName() == (m_SkeletalBreakDemo == 1 ? "Xbot" : "CesiumMan") && object->GetModelInstance())
            {
                // 월드 경계구 중심과 비균일 스케일 중 최대값을 반영한 반지름을 구한다.
                const auto& sphere = object->GetModelInstance()->GetModel()->m_BoundingSphere;
                const Vector3 scale = object->GetTransform().GetScale();
                const float maxScale = std::max(float(scale.GetX()), std::max(float(scale.GetY()), float(scale.GetZ())));
                const Vector3 center = object->GetTransform().ToAffine() * sphere.GetCenter();
                const float radius = float(sphere.GetRadius()) * maxScale;

                // 반지름이 유효할 때만 중심에서 위·옆·앞으로 물러나 전신을 담고 이후 자동 이동은 하지 않는다.
                if (radius > 0.0f)
                    m_Camera.SetEyeAtUp(center + Vector3(0.6f * radius, 0.35f * radius, 2.4f * radius), center, Vector3(kYUnitVector));
                break;
            }

    // 확정된 시작 시점으로 이동 제어기를 초기화한다.
    m_Camera.SetZRange(0.1f, 1000.0f);
    auto controller = std::make_unique<FlyingFPSCamera>(m_Camera, Vector3(kYUnitVector));
    controller->EnableMomentum(false);
    controller->SetMoveSpeed(5.0f);
    const Vector3 forward = m_Camera.GetForwardVec();
    controller->SetHeadingPitchAndPosition(std::atan2(-float(forward.GetX()), -float(forward.GetZ())),
        std::asin(float(forward.GetY())), m_Camera.GetPosition());
    m_CameraController = std::move(controller);
    m_Camera.Update();

    // 조회 자가검사는 world를 재초기화하므로 simulation 등록보다 먼저 완료한다.
    if (m_QuerySelfTest)
    {
        Viewer::RunPhysicsQueryChecks(m_Scene, m_Physics, m_UsePhysicsQuery != 0, m_PhysicsCapacity);
        m_QuerySelfTest = 0;
    }

    // 모든 시작 배치가 확정된 뒤 첫 step 전에 바닥과 메시 body를 준비한다.
    if (m_UsePhysicsSim)
    {
        m_Physics.Initialize(m_UsePhysicsQuery != 0, m_PhysicsCapacity, true);
        if (m_Physics.IsSimulationEnabled() && m_CutGap > 0)
            throw std::invalid_argument("cut-gap requires physics-sim 0");
        if (m_Physics.IsSimulationEnabled() && !m_Physics.CreateFloor(Renderer::LoadModel(L"Models/cube.glb", false)))
        {
            Utility::Printf("Physics simulation disabled: floor preparation failed\n");
            m_Physics.Initialize(m_UsePhysicsQuery != 0, m_PhysicsCapacity, false);
        }
        m_Physics.SyncBodies();
        m_BodiesBeforeCuts = m_Physics.GetSimulationBodyCount();
    }

    // 패치 진단 원본은 보수적인 모델 경계까지 바닥 위에 두어 정적 복사본을 가리지 않게 한다.
    std::array<double, 3> patchFloorCenter{}, patchFloorHalf{};
    if (m_SkeletalPatchChecks && m_Physics.GetFloorBox(patchFloorCenter, patchFloorHalf))
        for (const auto& object : m_Scene.GetObjects())
        {
            const auto* pose = object->GetModelInstance();
            if (!pose || !pose->GetModel()->m_NumJoints) continue;
            const auto& model = *pose->GetModel();
            auto transform = object->GetTransform();
            const Vector3 scale = transform.GetScale();
            const float radius = float(model.m_BoundingSphere.GetRadius())
                * std::max({ float(scale.GetX()), float(scale.GetY()), float(scale.GetZ()) });
            const Vector3 center = transform.ToAffine() * model.m_BoundingSphere.GetCenter();
            const float lift = std::max(0.0f, float(patchFloorCenter[1] + patchFloorHalf[1]) + radius + 0.1f - float(center.GetY()));
            transform.SetTranslation(transform.GetTranslation() + Vector3(0, lift, 0));
            if (!object->SetTransform(transform)) throw std::runtime_error("Skeletal patch diagnostic placement failed");
            Utility::Printf("Skeletal patch diagnostic floor top=%.6f lift=%.6f model=%s\n",
                float(patchFloorCenter[1] + patchFloorHalf[1]), lift, object->GetName().c_str());
        }

    // 자동 rig 검사는 독립 pose만 평가하며 등록과 C 입력 경로는 사용하지 않는다.
    if (autoRigChecks)
    {
        Viewer::RunSkeletalAutoRigChecks(m_Scene);
        m_QueryExitFrame = 1;
    }
    // 진단 fixture는 기존 모델의 정규화와 물리 초기화가 끝난 뒤 추가한다.
    m_SkeletalChecks.Start(m_Scene, m_Physics);
    if (m_SkeletalChecks.Enabled) g_PhysicsRunning = true;

    // 시연 탑이 있으면 바닥 위 두 번째 층 중심을 지나는 45도 절단 평면을 배치한다.
    std::array<double, 3> floorCenter{}, floorHalf{};
    auto* demoPlane = m_DemoTower ? m_Scene.FindObject(m_ActiveCutPlane) : nullptr;
    if (demoPlane && m_Physics.GetFloorBox(floorCenter, floorHalf))
    {
        const float floorTop = float(floorCenter[1] + floorHalf[1]);
        const Quaternion tilt(Vector3(kZUnitVector), XM_PIDIV4);
        demoPlane->SetTransform(Viewer::SceneTransform(tilt, Vector3(1.0f, 1.0f, 1.0f),
            Vector3(0.0f, floorTop + kDemoTowerSide * 1.5f, 0.0f)));
    }
    if (m_PhysicsSimChecks) Viewer::RunPhysicsSimChecks(m_Scene, m_Physics);
    if (m_ViewDiagnosticPending)
        Utility::Printf("ModelViewer diagnostic: startup PSOs ready, view=%u\n", static_cast<unsigned>(m_RenderMode));

    // 자체 rig 진단을 제외하고 모든 초기화·배치가 끝난 pose에서 owner당 한 번 등록한다.
    if (m_Physics.IsSimulationEnabled() && !skeletalChecks && !skeletalXbot)
    {
        m_Scene.InitializePoses();
        for (const auto& object : m_Scene.GetObjects())
        {
            bool hasSkin = false;
            for (const auto& component : object->GetMeshComponents())
                for (size_t s = 0; s < component->GetGeometry()->GetSections().size(); ++s)
                    hasSkin |= component->GetGeometry()->GetMesh(s).numJoints != 0;
            if (!hasSkin) continue;

            // 한 owner의 생성 실패는 로그만 남기고 다음 owner로 진행한다.
            try
            {
                if (!Viewer::RegisterAutoRig(m_Scene, object->GetId(), m_Physics.GetSkeletalPhysics()))
                    Utility::Printf("RigPreload owner=%s failed: registration unavailable\n", object->GetName().c_str());
            }
            catch (const std::exception& error)
            {
                Utility::Printf("RigPreload owner=%s failed: %s\n", object->GetName().c_str(), error.what());
            }
        }
    }
}

// GPU 절단과 조회 body를 정리한 뒤 장면·렌더러를 종료한다.
void ModelViewer::Cleanup( void )
{
    // MA 인자 거절로 초기화하지 않은 장면 자원은 정리하지 않는다.
    if (m_MAArgumentsFailed)
        return;

    // 목록 절단이 모두 끝나기 전에 종료되면 완료 개수를 기록한다.
    if (m_MAPlane.Enabled && m_MAPlane.IsList && !m_MASeqDone)
        Viewer::SkeletalPatchCopy::LogDiagnostic("MASEQ incomplete done=%u/%u\n",
            unsigned(m_MASeqPublished + m_MASeqRejected), unsigned(m_MAPlane.Entries.size()));

    // 미게시 패치 작업과 출력 자원도 renderer 종료 전에 정리한다.
    m_SkeletalPatchCopy.Reset(m_Scene, m_Physics, m_Cutting);

    // world 종료 전에 sensor 접촉 누적 횟수를 두 진단 출력에 남긴다.
    Viewer::WriteRigPreloadLogSafely([&]
    {
        // 진단 문자열 할당도 예외 경계 안에서 수행한다.
        return "RigSensor contacts=" + std::to_string(m_Physics.SensorContactCount()) +
            " overlapReleased=" + std::to_string(m_Physics.SensorOverlapReleasedCount()) + "\n";
    });

    // 절단과 물리 자원을 장면보다 먼저 정리한다.
    m_Cutting.Clear();
    m_CutScenario.Shutdown();
    m_CollisionDraw.PrintSummary();
    m_Physics.Clear();
    Utility::Printf("Physics simulation cleanup: bodies=%zu\n", m_Physics.GetSimulationBodyCount());
    Utility::Printf("Physics query cleanup: registered=%zu fallback=%zu\n",m_Physics.GetColliderCount(),m_Physics.GetFallbackCount());
    m_Scene.Clear();
    m_CutPlanes.PruneStaleObjects();

    g_IBLTextures.clear();

    // GPU 읽기를 마친 선택 버퍼를 장치보다 먼저 해제한다.
    m_PickDepthSample.Destroy();
    m_PickDepthReadback.Destroy();
    Renderer::Shutdown();
}

namespace Graphics
{
    extern EnumVar DebugZoom;
}

// 겹친 평면과 스킨 메시의 클릭을 마지막 렌더 깊이로 판정한다.
Viewer::PickHit ModelViewer::PickAtCursor(float x, float y)
{
    // 직전 프레임의 깊이와 화면 크기가 맞으면 같은 픽셀 중앙에서 ray를 만든다.
    const unsigned width = g_SceneDepthBuffer.GetWidth();
    const unsigned height = g_SceneDepthBuffer.GetHeight();
    const bool depthReady = m_PickDepthReady && m_MainViewport.Width == float(width) && m_MainViewport.Height == float(height);
    const unsigned pixelX = std::min(unsigned(x * width), width - 1);
    const unsigned pixelY = std::min(unsigned(y * height), height - 1);
    const auto ray = depthReady ? Viewer::MakePickingRay(m_PickDepthCamera,
        (float(pixelX) + 0.5f - m_MainViewport.TopLeftX) / width,
        (float(pixelY) + 0.5f - m_MainViewport.TopLeftY) / height) : Viewer::MakePickingRay(m_Camera, x, y);

    // 일반 클릭은 기존 월드 거리로 비교한다.
    const auto object = Viewer::PickObject(m_Scene, ray);
    const auto plane = m_CutPlanes.Pick(ray);
    const auto nearest = Viewer::NearestPickHit(object, plane);
    if (!depthReady || !object.Id || !plane.Id)
        return nearest;

    // 스킨 섹션이 있는 원본의 경계 구가 겹친 경우에만 깊이를 확인한다.
    const auto& geometry = m_Scene.FindObject(object.Id)->FindMeshComponent(object.MeshId)->GetGeometry();
    size_t section = 0;
    while (section < geometry->GetSections().size() && !(geometry->GetMesh(section).psoFlags & PSOFlags::kHasSkin))
        ++section;
    if (section == geometry->GetSections().size())
        return nearest;

    // 평면 교점의 reversed-Z 깊이를 같은 픽셀의 장면 깊이와 비교한다.
    const Vector4 clip = m_PickDepthCamera.GetViewProjMatrix() * Vector4(ray.Origin + ray.Direction * plane.WorldT, 1.0f);
    if (clip.GetW() <= 0.0f)
        return object;
    const float planeDepth = float(clip.GetZ() / clip.GetW());
    const float sceneDepth = Viewer::ReadCutPlanePickDepth(pixelX, pixelY, m_PickDepthSample, m_PickDepthReadback);
    return Viewer::IsCutPlaneDepthVisible(planeDepth, sceneDepth) ? plane : object;
}

// 시작 클립과 전환 클립을 검증하고 한 주기의 가장 뒤쪽 무릎 pose를 찾는다.
void ModelViewer::ConfigureDemoAnimation(Viewer::GameObject& object)
{
    // 이름과 숫자 인덱스 모두 원본 GLB의 애니메이션 배열에 대응시킨다.
    const std::string path = "Models/" + object.GetName() + ".glb";
    const auto model = object.GetModelInstance()->GetModel();
    if (!m_DemoAnim.empty() || !m_DemoNext.empty())
    {
        const auto names = Viewer::ReadRigDiagnosticAnimationNames(path);
        const auto resolve = [&](const std::wstring& value)
        {
            // 이름을 먼저 찾고 순수 숫자만 인덱스로 허용한다.
            const std::string clip(value.begin(), value.end());
            const auto found = std::find(names.begin(), names.end(), clip);
            if (found != names.end()) return uint32_t(found - names.begin());
            if (!value.empty() && value.find_first_not_of(L"0123456789") == std::wstring::npos)
            {
                const auto index = std::stoul(value);
                if (index < model->m_NumAnimations) return uint32_t(index);
            }
            throw std::invalid_argument("skeletal demo clip not found: " + clip);
        };
        if (!m_DemoAnim.empty()) m_DemoStartClip = resolve(m_DemoAnim);
        if (!m_DemoNext.empty()) m_DemoNextClip = resolve(m_DemoNext);
    }
    object.PlayAnimation(m_DemoStartClip);
    if (m_DemoCut != L"auto") return;

    // 절단 본의 DFS 첫 자식과 Hips를 모델 공간에서 비교한다.
    const auto nodes = Viewer::ReadRigDiagnosticNodeNames(path);
    std::wstring bone = L"mixamorig:RightUpLeg";
    CommandLineArgs::GetString(L"skeletal-break-demo-bone", bone);
    const auto parent = std::find(nodes.begin(), nodes.end(), std::string(bone.begin(), bone.end()));
    const auto hips = std::find(nodes.begin(), nodes.end(), "mixamorig:Hips");
    if (parent == nodes.end() || parent + 1 == nodes.end() || hips == nodes.end())
        throw std::invalid_argument("skeletal demo auto requires a cut bone child and mixamorig:Hips");
    const uint32_t child = uint32_t(parent - nodes.begin()) + 1;
    const uint32_t root = uint32_t(hips - nodes.begin());
    const float duration = model->m_Animations[m_DemoStartClip].duration;
    if (!std::isfinite(duration) || duration <= 0)
        throw std::invalid_argument("skeletal demo auto requires a positive clip duration");

    // 모델 +Z를 전방으로 삼고 [0, duration)에서 같은 간격의 60개 pose를 평가한다.
    ModelInstance sample(model);
    sample.PlayAnimation(m_DemoStartClip, true);
    float minimum = FLT_MAX;
    for (uint32_t i = 0; i < 60; ++i)
    {
        // 실제 인스턴스를 건드리지 않고 가장 뒤쪽 자식의 시각을 보존한다.
        sample.Update(i ? duration / 60.0f : 0.0f);
        const auto pose = sample.GetNodeTransforms();
        const float back = float(Dot(Vector3(pose[child].GetW()) - Vector3(pose[root].GetW()), Vector3(kZUnitVector)));
        if (back < minimum)
        {
            minimum = back;
            m_DemoCutTime = sample.GetAnimationTime(m_DemoStartClip);
        }
    }
    Utility::Printf("Skeletal demo auto cut-time=%.6f clip=%u child=%u forward=+Z samples=60\n",
        m_DemoCutTime, m_DemoStartClip, child);
}

// 완료된 절단을 게시하고 최신 pose의 collider를 동기화한 뒤 후보를 제출한다.
void ModelViewer::Update( float deltaT )
{
    // MA 인자 거절 뒤 첫 프레임은 자원이나 카메라에 접근하지 않는다.
    if (m_MAArgumentsFailed)
        return;

    ScopedTimer _prof(L"Update State");
    ++m_QueryFrame;

    // 절단 성능 로그가 켜진 경우에만 직전 프레임 기록과 GPU 쿼리 회수를 하며, 이 호출은 Update CPU 측정 밖이다.
    Viewer::CutPerf::FrameBegin(m_Scene, m_QueryFrame, m_SkeletalBreakDemo ? (m_SkeletalBreakDemo == 1 ? "Xbot" : "CesiumMan") : nullptr);
    Viewer::CutPerf::FrameCpu cutPerfUpdateCpu(0);

    // -cut-perf-focus 1이면 3프레임째에 카메라를 데모 대상에 맞춰 화면 안에 둔다.
    if (Viewer::CutPerf::Enabled() && m_SkeletalBreakDemo && m_QueryFrame == 3 && Viewer::CutPerf::Value(L"cut-perf-focus", 0))
        for (const auto& object : m_Scene.GetObjects())
            if (object->GetName() == (m_SkeletalBreakDemo == 1 ? "Xbot" : "CesiumMan"))
                FocusBreakCamera(object->GetTransform().ToAffine() * object->GetModelInstance()->GetModel()->m_BoundingSphere.GetCenter());
    if (m_QuerySelfTest)
    {
        Viewer::RunPhysicsQueryChecks(m_Scene,m_Physics,m_UsePhysicsQuery != 0,m_PhysicsCapacity);
        m_QuerySelfTest = 0;
    }
    const bool wasCuttingBusy = m_Cutting.IsBusy();
    const bool wasPatchCutting = m_SkeletalPatchCopy.IsCutInFlight();
    const bool wasBenchmarkAtUpdateStart = m_BenchmarkRemaining != 0;
    // 사용하지 않던 J로 다음 C의 선택 모드를 전환한다.
    if (GameInput::IsFirstPressed(GameInput::kKey_j))
    {
        m_SkeletalJointMode = m_SkeletalJointMode == Viewer::SkeletalJointMode::Parent
            ? Viewer::SkeletalJointMode::Influence : m_SkeletalJointMode == Viewer::SkeletalJointMode::Influence
                ? Viewer::SkeletalJointMode::Rig : Viewer::SkeletalJointMode::Parent;
        Utility::Printf("Skeletal joint mode=%s\n", m_SkeletalJointMode == Viewer::SkeletalJointMode::Rig ? "Rig" : m_SkeletalJointMode == Viewer::SkeletalJointMode::Parent ? "Parent" : "Influence");
    }

    // 새 C는 모드를 기록하고 이전 복사본을 공통 삭제 경로로 무효화한다.
    bool cutKey = GameInput::IsFirstPressed(GameInput::kKey_c);
    if (cutKey && m_SkeletalPatchCopy.IsUnmaskDemoPublished())
    {
        Utility::Printf("Skeletal demo C rejected: unmask demo already published; restart to cut again\n");
        cutKey = false;
    }

    // 허용된 C만 이전 준비물을 정리하고 Static 절단 경로로 전달한다.
    if (cutKey)
    {
        Utility::Printf("Skeletal C mode=%s\n", m_SkeletalJointMode == Viewer::SkeletalJointMode::Rig ? "Rig" : m_SkeletalJointMode == Viewer::SkeletalJointMode::Parent ? "Parent" : "Influence");
        m_SkeletalPatchCopy.Reset(m_Scene, m_Physics, m_Cutting);
    }

    // 열린 패치에는 Static 전용 cap 최소 개수 검증을 적용하지 않고 설정은 보존한다.
    const uint32_t staticMinimumLoops = m_Cutting.ExpectedMinimumLoops;
    if (wasPatchCutting) m_Cutting.ExpectedMinimumLoops = 0;
    try
    {
        m_Cutting.Update();
    }
    catch (...)
    {
        m_Cutting.ExpectedMinimumLoops = staticMinimumLoops;
        throw;
    }
    m_Cutting.ExpectedMinimumLoops = staticMinimumLoops;
    for (const Viewer::CutResultEntry& cutResult : m_Cutting.DrainResults())
    {
        // 패치 결과는 Static publication·벤치마크·자동 재절단에서 제외한다.
        if (m_SkeletalPatchCopy.OnCutResult(m_Scene, m_Cutting, cutResult)) continue;
        m_RigBoneCutChecks.OnResult(m_Scene, cutResult);
        m_AttachedRecutChecks.OnResult(m_Scene, cutResult);
        m_CutScenario.OnResult(m_Scene, m_Physics, cutResult, m_Publications);
        if (m_BenchmarkRemaining)
        {
            if (m_BenchmarkWarmup) --m_BenchmarkWarmup;
            else
            {
                m_CutGpuSamples.push_back(cutResult.GpuMs);
                m_CutReadySamples.push_back(cutResult.ReadyMs);
                for (size_t stage = 0; stage < m_CutStageSamples.size(); ++stage)
                    m_CutStageSamples[stage].push_back(cutResult.StageMs[stage]);
            }
            --m_BenchmarkRemaining;
            if (!m_BenchmarkRemaining && !m_CutGpuSamples.empty())
            {
                std::sort(m_CutGpuSamples.begin(), m_CutGpuSamples.end());
                std::sort(m_CutReadySamples.begin(),m_CutReadySamples.end());
                const double medianGpu = m_CutGpuSamples[m_CutGpuSamples.size()/2];
                const double p95Gpu = m_CutGpuSamples[std::min(m_CutGpuSamples.size()-1, size_t(m_CutGpuSamples.size()*0.95))];
                const double medianReady = m_CutReadySamples[m_CutReadySamples.size()/2];
                Utility::Printf("Static cut benchmark: samples=%zu medianGpuMs=%.6f p95GpuMs=%.6f medianReadyMs=%.3f error=%u\n",
                    m_CutGpuSamples.size(), medianGpu, p95Gpu, medianReady, cutResult.Error);

                // 디버거가 없는 PC에서도 읽도록 같은 결과를 화면 텍스트로 남긴다.
                snprintf(m_BenchmarkText, sizeof(m_BenchmarkText),
                    "Cut benchmark: samples=%zu medianGpuMs=%.6f p95GpuMs=%.6f medianReadyMs=%.3f error=%u",
                    m_CutGpuSamples.size(), medianGpu, p95Gpu, medianReady, cutResult.Error);

                // 단계별 GPU 시간도 각각 정렬해 중앙값을 화면 텍스트로 남긴다.
                double stageMedian[4] = {};
                for (size_t stage = 0; stage < m_CutStageSamples.size(); ++stage)
                {
                    std::vector<double>& samples = m_CutStageSamples[stage];
                    std::sort(samples.begin(), samples.end());
                    stageMedian[stage] = samples[samples.size()/2];
                }
                snprintf(m_BenchmarkStageText, sizeof(m_BenchmarkStageText),
                    "Cut stages median ms: clip=%.4f boundary=%.4f cap=%.4f finalize=%.4f",
                    stageMedian[0], stageMedian[1], stageMedian[2], stageMedian[3]);

                // 정렬된 cap 시간의 분포와 루프 진단 및 스레드 수를 남긴다.
                const std::vector<double>& capSamples = m_CutStageSamples[2];
                const double p95Cap = capSamples[std::min(capSamples.size()-1, size_t(capSamples.size()*0.95))];
                snprintf(m_BenchmarkCapText, sizeof(m_BenchmarkCapText),
                    "Cut cap: medianMs=%.4f p95Ms=%.4f minMs=%.4f loops=%u maxLoop=%u mappedLoops=%u rounds=%u threads=%u",
                    stageMedian[2], p95Cap, capSamples.front(), cutResult.Loops, cutResult.CapMaxLoop,
                    cutResult.CapMappedLoops, cutResult.CapRounds, MeshCutting::GetCapThreads());

                // -cut-benchmark-out을 주면 화면과 같은 네 줄을 파일에 쓰고 종료를 요청한다.
                if (!m_BenchmarkOutPath.empty())
                {
                    std::ofstream out(m_BenchmarkOutPath, std::ios::trunc);
                    out << m_BenchmarkText << "\n" << m_BenchmarkStageText << "\n" << m_BenchmarkCapText
                        << "\nGPU: " << m_GpuName << "\n";
                    if (!out)
                        throw std::runtime_error("Failed to write cut benchmark output");
                    m_BenchmarkWritten = true;
                }
            }
        }
        // 기본은 위치 보존이며, 명시한 진단 간격만 새 B의 실제 Transform에 적용한다.
        if (cutResult.Status == Viewer::CutResultStatus::Published)
        {
            ++m_Publications;
            auto* owner = m_Scene.FindObject(cutResult.Owner);
            auto* piece = owner ? owner->FindMeshComponent(cutResult.Other) : nullptr;
            if (piece)
            {
                auto transform = piece->GetTransform();
                Vector3 delta = -m_LastCutNormal * m_CutGap;
                if (piece->GetTransformMode() == Viewer::MeshTransformMode::Attached)
                    delta = Vector3(Invert(Matrix4(owner->GetTransform().ToAffine())) * Vector4(delta, 0));
                if (m_CutGap > 0)
                {
                    transform.SetTranslation(transform.GetTranslation() + delta);
                    piece->SetTransform(transform, piece->GetTransformMode());
                }
                Utility::Printf("Static cut separation: owner=%llu mesh=%llu gap=%.6f delta=(%.6f,%.6f,%.6f) deltaSpace=%s\n",
                    static_cast<unsigned long long>(cutResult.Owner),static_cast<unsigned long long>(cutResult.Other),
                    m_CutGap,float(delta.GetX()),float(delta.GetY()),float(delta.GetZ()),
                    piece->GetTransformMode() == Viewer::MeshTransformMode::Attached ? "owner-local" : "world");
                if (m_CutOther) { m_CutOwner = cutResult.Owner; m_CutMesh = cutResult.Other; }
            }
        }
    }
    // 키보드와 디버그 UI는 같은 실행 플래그를 사용하며 world를 재생성하지 않는다.
    if (GameInput::IsFirstPressed(GameInput::kKey_p)) g_PhysicsRunning = !bool(g_PhysicsRunning);
    const int scenarioRunState = m_CutScenario.WantedRunState(m_Physics, m_CutOwner, m_CutMesh);
    if (scenarioRunState >= 0) g_PhysicsRunning = scenarioRunState != 0;
    if (!m_SkeletalPatchBreakChecks) m_Physics.SetSimulationRunning(g_PhysicsRunning);
    // SP7b 일시정지 검사 경로가 아닐 때만 pause 중에도 절단의 break를 적용한다.
    m_Physics.SetFlushBreaksWhilePaused(!m_SkeletalPatchBreakChecks);

    // H 키와 디버그 UI는 같은 충돌 표시 플래그를 토글한다.
    if (GameInput::IsFirstPressed(GameInput::kKey_h)) g_ShowCollision = !bool(g_ShowCollision);

    if (GameInput::IsFirstPressed(GameInput::kKey_v))
        m_RenderMode = static_cast<Renderer::RenderMode>((static_cast<unsigned>(m_RenderMode) + 1) % 3);

    if (GameInput::IsFirstPressed(GameInput::kLShoulder))
        DebugZoom.Decrement();
    else if (GameInput::IsFirstPressed(GameInput::kRShoulder))
        DebugZoom.Increment();

    m_Camera.SetAspectRatio(float(g_SceneColorBuffer.GetHeight()) / float(g_SceneColorBuffer.GetWidth()));
    m_Camera.Update();
    m_CutPlanes.PruneStaleObjects();

    // 삭제되거나 모드가 바뀐 편집 대상은 선택에서 해제한다.
    if (!m_Target.IsNone() && !Viewer::IsEditTargetValid(m_Scene, m_Target))
        m_Target = Viewer::EditTarget();

    // 드래그 밖의 Delete 입력은 공통 삭제를 거쳐 선택을 해제한다.
    if (!m_Gizmo.IsDragging() && GameInput::IsFirstPressed(GameInput::kKey_delete) &&
        Viewer::DeleteEditTarget(m_Scene, &m_Physics, &m_Cutting, m_Target))
        m_Target = Viewer::EditTarget();

    // 남은 선택으로 기즈모 입력을 처리한다.
    m_EscapeConsumed = m_Gizmo.IsDragging() && GameInput::IsFirstPressed(GameInput::kKey_escape);
    const bool gizmoInput = m_Gizmo.Update(m_Scene, m_Target, m_Camera,
        float(g_OverlayBuffer.GetWidth()), float(g_OverlayBuffer.GetHeight()), m_CutPlanes.Find(m_Target.Object) ? 5u : 7u, &m_Physics);
    // Hold the right button to navigate; the free cursor selects objects with the left button.
    if (!gizmoInput && !m_Gizmo.IsDragging() && GameInput::IsPressed(GameInput::kMouse1))
        m_CameraController->Update(deltaT);

    // 절단 성능 로그가 켜진 경우에만 이번 프레임의 카메라 변환을 읽기 전용으로 복사한다.
    Viewer::CutPerf::SampleCamera(m_Camera);

    // 클릭한 대상과 다음 절단에 사용할 메시 또는 평면을 갱신한다.
    float mouseX, mouseY;
    if (!gizmoInput && GameInput::IsFirstPressed(GameInput::kMouse0) && !GameInput::IsPressed(GameInput::kMouse1) &&
        GameInput::GetMousePosition(mouseX, mouseY))
    {
        const Viewer::PickHit hit = PickAtCursor(mouseX, mouseY);
        m_Target = Viewer::ResolveEditTarget(m_Scene, hit);
        if (hit.MeshId) { m_CutOwner = hit.Id; m_CutMesh = hit.MeshId; }
        if (m_CutPlanes.Find(hit.Id)) m_ActiveCutPlane = hit.Id;
    }

    // 첫 프레임부터 wall clock 지연 동안 모든 pose를 시작 클립의 시간 0에 둔다.
    const auto demoNow = std::chrono::steady_clock::now();
    if (m_SkeletalBreakDemo && m_QueryFrame == 1) m_DemoFirstFrame = demoNow;
    const bool demoHolding = m_SkeletalBreakDemo &&
        std::chrono::duration<float>(demoNow - m_DemoFirstFrame).count() < m_DemoDelay;
    if (m_SkeletalBreakDemo && !demoHolding && !m_DemoStartFrame)
    {
        m_DemoStartFrame = m_QueryFrame;
        Utility::Printf("Skeletal demo start frame=%u delay=%.2f\n", m_QueryFrame, m_DemoDelay);
        Viewer::CutPerf::Log("DEMOSTART frame=%llu\n", Graphics::GetFrameCount());
    }

    // 공통 프레임 경로에서 고정 step과 GPU pose 준비를 완료한다.
    GraphicsContext& gfxContext = GraphicsContext::Begin(L"Scene Update");
    Viewer::CutPerf::Block cutPerfSceneUpdate(L"CP Scene Update", gfxContext);
    m_SkeletalChecks.BeforeStep(m_Physics);
    const unsigned steps = m_Physics.UpdateFrame(gfxContext,
        demoHolding ? 0.0f : (m_SkeletalChecks.Enabled || m_SkeletalPatchBreakChecks || m_SkeletalBreakDemo || m_RecutRepro || m_RigBoneCutChecks.Enabled) ? Viewer::PhysicsStepClock::FixedSeconds : deltaT,
        demoHolding ? 0.0f : (m_SkeletalBreakDemo || m_RecutRepro || m_RigBoneCutChecks.Enabled) ? Viewer::PhysicsStepClock::FixedSeconds : (m_AnimationStepMs > 0 ? m_AnimationStepMs * 0.001f : deltaT));
    m_SkeletalChecks.AfterStep(m_Scene, m_Physics, steps);

    // 준비된 pose와 실제 프레임 조율 경로를 진단한다.
    if (m_ComponentChecksPending)
    {
        Viewer::CheckPreparedMeshComponents(m_Scene, gfxContext);
        m_ComponentChecksPending = false;
    }

    cutPerfSceneUpdate.End();
    gfxContext.Finish();
    m_Physics.SyncColliders();

    // 전 프레임 D5 게시물은 메시와 collider 준비가 완료된 뒤에만 제출한다.
    m_RigBoneCutChecks.Submit(m_Scene, m_Physics, m_Cutting, m_SkeletalPatchCopy);
    m_Cutting.SubmitPending();
    // active 완료와 마지막 pending 거절을 포함해 batch busy→idle 전환당 자동 요청 하나를 소비한다.
    if (wasCuttingBusy && !wasPatchCutting && !m_Cutting.IsBusy() && m_AutoCuts && !wasBenchmarkAtUpdateStart)
    {
        --m_AutoCuts;
        ++m_AutoCutIndex;
    }

    // 독립 재현은 첫 게시 후 45프레임에 같은 다리의 두 번째 C를 보낸다.
    const uint32_t recutIndex = m_RecutApplied[0] ? 1u : 0u;
    if (m_RecutRepro && !m_RecutResultFrame && !m_RecutRequested[recutIndex]
        && m_QueryFrame == (recutIndex ? m_RecutApplied[0] + 45 : 60))
    {
        // 요청 시점을 먼저 기록해 대상 누락도 독립 실패로 판정한다.
        m_RecutRequested[recutIndex] = m_QueryFrame;
        bool foundModel = false;
        for (const auto& object : m_Scene.GetObjects())
        {
            if (object->GetName() != (m_RecutRepro == 1 ? "Xbot" : "CesiumMan")) continue;
            foundModel = true;
            m_RecutOwner = object->GetId();
            m_RecutBeforePieces = object->GetMeshComponents().size();

            // 기본 이름과 override 모두 지정 본과 DFS 다음 본 사이의 선분을 사용한다.
            const auto names = Viewer::ReadRigDiagnosticNodeNames("Models/" + object->GetName() + ".glb");
            const std::string bone = m_RecutBones[recutIndex].empty()
                ? (m_RecutRepro == 1 ? (recutIndex ? "mixamorig:LeftUpLeg" : "mixamorig:LeftLeg")
                    : (recutIndex ? "leg_joint_L_1" : "leg_joint_L_2"))
                : std::string(m_RecutBones[recutIndex].begin(), m_RecutBones[recutIndex].end());
            const auto found = std::find(names.begin(), names.end(), bone);
            if (found == names.end() || found + 1 == names.end())
            {
                FailRecut("bone_missing", recutIndex + 1);
                break;
            }
            const uint32_t node = uint32_t(found - names.begin()), child = node + 1;
            auto plane = Viewer::BuildSkeletalBonePlane(*object, node, child);
            Vector3 center = (plane.WorldCorners[0] + plane.WorldCorners[2]) * 0.5f;
            Vector3 size(kZero);

            // CesiumMan은 convex 상자의 실제 body 원점을 지나도록 평면을 평행 이동한다.
            if (m_RecutRepro == 2)
            {
                if (!m_Physics.GetSkeletalPhysics().GetBodyBox(m_RecutOwner, node, center, size))
                {
                    FailRecut("box_missing", recutIndex + 1);
                    break;
                }
                const Matrix4 transform = Invert(plane.WorldToPlane);
                if (!MeshCutting::TryBuildCutPlaneData({ 0.3f, 0.3f },
                    AffineTransform(Vector3(transform.GetX()), Vector3(transform.GetY()), Vector3(transform.GetZ()), center), plane))
                {
                    FailRecut("invalid_plane", recutIndex + 1);
                    break;
                }
            }

            // 강제 모드를 우선하고 평면과 상자의 월드 미터 단위 값을 기록한다.
            const auto mode = m_RecutMode.empty() ? m_SkeletalJointMode
                : m_RecutMode == L"parent" ? Viewer::SkeletalJointMode::Parent : Viewer::SkeletalJointMode::Rig;

            // Utility::Printf 버퍼가 256자라 요청 정보를 두 줄로 나눠 기록한다.
            Utility::Printf("RecutRepro request=%u frame=%u model=%u bone=%s node=%u child=%s/%u mode=%s\n",
                recutIndex + 1, m_QueryFrame, m_RecutRepro, bone.c_str(), node, names[child].c_str(), child,
                mode == Viewer::SkeletalJointMode::Rig ? "rig" : mode == Viewer::SkeletalJointMode::Parent ? "parent" : "influence");
            Utility::Printf("RecutRepro plane boxCenter=(%.4f,%.4f,%.4f) boxSize=(%.4f,%.4f,%.4f) normal=(%.4f,%.4f,%.4f) d=%.4f centerDist=%.6f\n",
                float(center.GetX()), float(center.GetY()), float(center.GetZ()),
                float(size.GetX()), float(size.GetY()), float(size.GetZ()),
                float(plane.WorldPlane.GetX()), float(plane.WorldPlane.GetY()), float(plane.WorldPlane.GetZ()),
                float(plane.WorldPlane.GetW()), float(Dot(Vector3(plane.WorldPlane), center)) + float(plane.WorldPlane.GetW()));
            m_SkeletalPatchCopy.Request(m_Scene, plane, false, mode, UINT32_MAX, &m_Physics);
            break;
        }
        if (!foundModel) FailRecut("model_missing", recutIndex + 1);
    }

    // 주기 내 재생 시간을 누적해 한 주기보다 큰 절단 시각도 지원한다.
    if (m_SkeletalBreakDemo && !demoHolding && !m_SkeletalDemoRequested && m_DemoCutTime >= 0)
        for (const auto& object : m_Scene.GetObjects())
            if (object->GetName() == (m_SkeletalBreakDemo == 1 ? "Xbot" : "CesiumMan"))
            {
                const auto instance = object->GetModelInstance();
                const float time = instance->GetAnimationTime(m_DemoStartClip);
                float advance = time - m_DemoPreviousTime;
                if (advance < 0) advance += instance->GetModel()->m_Animations[m_DemoStartClip].duration;
                m_DemoPlayback += advance;
                m_DemoPreviousTime = time;
            }

    // 시간 지정이 없으면 시작 후 60프레임째에 기존 평면 절단을 요청한다.
    const bool demoCutReady = m_DemoCutTime >= 0 ? m_DemoPlayback >= m_DemoCutTime
        : m_DemoStartFrame && m_QueryFrame - m_DemoStartFrame >= 59;
    if (m_SkeletalBreakDemo && !demoHolding && !m_SkeletalDemoRequested && demoCutReady && !m_Cutting.IsBusy())
    {
        // 대상이 없거나 요청이 거절되어도 이번 시도를 완료로 기록해 실패를 감지한다.
        m_SkeletalDemoRequested = true;
        for (const auto& object : m_Scene.GetObjects())
            if (object->GetName() == (m_SkeletalBreakDemo == 1 ? "Xbot" : "CesiumMan"))
            {
                // -skeletal-break-demo-bone이 있으면 그 이름의 node와 DFS 첫 자식(다음 번호) 사이를 자른다.
                std::wstring boneValue;
                MeshCutting::CutPlaneData plane;
                if (m_MAPlane.Enabled)
                {
                    // 첫 항목의 모델 공간 평면 생성 실패도 기존 시연 종료 경로로 전달한다.
                    if (!BuildMAPlane(*object, 0, plane))
                    {
                        m_SkeletalDemoFailed = true;
                        break;
                    }

                    // 목록이면 첫 요청을 발행한 것으로 기록해 최종 결과를 기다린다.
                    if (m_MAPlane.IsList)
                    {
                        m_MASeqIssued = 1;
                        m_MASeqActive = true;
                    }
                }
                else if (CommandLineArgs::GetString(L"skeletal-break-demo-bone", boneValue) || m_DemoCut == L"auto")
                {
                    // 자동 시각 선택과 같은 기본 본을 사용한다.
                    if (boneValue.empty()) boneValue = L"mixamorig:RightUpLeg";
                    const std::string bone(boneValue.begin(), boneValue.end());
                    const auto names = Viewer::ReadRigDiagnosticNodeNames("Models/" + object->GetName() + ".glb");
                    const auto found = std::find(names.begin(), names.end(), bone);
                    if (found == names.end() || found + 1 == names.end())
                        throw std::invalid_argument("skeletal-break-demo-bone not found: " + bone);
                    const uint32_t node = uint32_t(found - names.begin());
                    plane = Viewer::BuildSkeletalBonePlane(*object, node, node + 1, m_DemoBoneFraction);
                    Utility::Printf("Skeletal demo bone=%s node=%u child=%u fraction=%.4f\n", bone.c_str(), node, node + 1, m_DemoBoneFraction);
                }
                else
                {
                    plane = Viewer::BuildSkeletalBreakPlane(*object, m_SkeletalBreakDemo);
                }

                // 모델 +X를 평면에 투영한 축으로 중심을 고정해 회전하고 기존 크기를 보존한다.
                if (m_DemoTilt != 0)
                {
                    const Matrix4 transform = Invert(plane.WorldToPlane);
                    const Vector3 normal(plane.WorldPlane);
                    const Vector3 lateral = object->GetTransform().GetRotation() * Vector3(kXUnitVector);
                    const Vector3 projected = lateral - normal * Dot(lateral, normal);
                    const Vector3 axis = float(LengthSquare(projected)) > 1e-6f
                        ? Normalize(projected) : Normalize(Vector3(transform.GetX()));
                    const Quaternion rotation(axis, std::fmod(m_DemoTilt, 360.0f) * (3.14159265f / 180.0f));
                    if (!MeshCutting::TryBuildCutPlaneData({ plane.HalfWidth * 2, plane.HalfHeight * 2 },
                        AffineTransform(rotation * Vector3(transform.GetX()), rotation * Vector3(transform.GetY()),
                            rotation * Vector3(transform.GetZ()), Vector3(transform.GetW())), plane))
                        throw std::runtime_error("Skeletal demo invalid tilted plane");

                    // 회전 전 본 방향과 새 법선을 함께 남겨 사선 절단 여부를 확인한다.
                    Utility::Printf("Skeletal demo tilt=%.1f normal=(%.4f,%.4f,%.4f) boneNormal=(%.4f,%.4f,%.4f)\n",
                        m_DemoTilt, float(plane.WorldPlane.GetX()), float(plane.WorldPlane.GetY()), float(plane.WorldPlane.GetZ()),
                        float(normal.GetX()), float(normal.GetY()), float(normal.GetZ()));
                }

                // 회전된 평면을 기존 패치 절단 경로로 제출한다.
                m_SkeletalPatchCopy.Request(m_Scene, plane, false, Viewer::SkeletalJointMode::Parent, UINT32_MAX, &m_Physics);
                Utility::Printf("Skeletal demo request frame=%u model=%u\n", m_QueryFrame, m_SkeletalBreakDemo);
                break;
            }
    }

    // 직전 게시 뒤 두 번째 본은 120프레임, 선택한 세 번째 본은 280프레임 대기 후 자른다.
    const bool thirdCut = m_CutPerfSecondDone;
    const auto& secondBone = thirdCut ? m_CutPerfThirdBone : m_CutPerfSecondBone;
    if ((!m_CutPerfSecondDone || (!m_CutPerfThirdBone.empty() && !m_CutPerfThirdDone))
        && Viewer::CutPerf::Enabled() && m_SkeletalBreakDemo && m_DemoAppliedFrame
        && m_QueryFrame >= m_DemoAppliedFrame + (thirdCut ? 280 : 120)
        && !m_SkeletalPatchCopy.IsPending() && !m_Cutting.IsBusy()
        && !secondBone.empty())
    {
        // 생략한 추가 인자는 기존 두 번째 절단의 동작에 영향을 주지 않는다.
        if (thirdCut)
            m_CutPerfThirdDone = true;
        else
            m_CutPerfSecondDone = true;

        // 시연 owner를 찾아 지정한 본의 후속 절단 요청을 제출한다.
        for (const auto& object : m_Scene.GetObjects())
            if (object->GetName() == (m_SkeletalBreakDemo == 1 ? "Xbot" : "CesiumMan"))
            {
                // 지정한 본의 node와 다음 번호 node 사이 중점 평면을 같은 경로로 제출한다.
                const std::string bone(secondBone.begin(), secondBone.end());
                const auto names = Viewer::ReadRigDiagnosticNodeNames("Models/" + object->GetName() + ".glb");
                const auto found = std::find(names.begin(), names.end(), bone);
                if (found == names.end() || found + 1 == names.end())
                    throw std::invalid_argument("cut-perf subsequent bone not found: " + bone);
                const uint32_t node = uint32_t(found - names.begin());
                const auto plane = Viewer::BuildSkeletalBonePlane(*object, node, node + 1, m_DemoBoneFraction);
                m_SkeletalPatchCopy.Request(m_Scene, plane, false, Viewer::SkeletalJointMode::Parent, UINT32_MAX, &m_Physics);
                Utility::Printf("Skeletal demo %s request frame=%u bone=%s\n", thirdCut ? "third" : "second", m_QueryFrame, bone.c_str());
                break;
            }
    }

    // Static batch 완료 집계를 마친 뒤에만 pending 패치가 단독 절단을 제출한다.
    if (m_SkeletalPatchBreakChecks && !m_SkeletalPatchBreakDone)
        m_SkeletalPatchBreakDone = m_SkeletalPatchCopy.RunBreakChecks(m_Scene, m_Physics, m_Cutting);
    Viewer::SkeletalPatchResult patchResult;
    if (!cutKey && m_SkeletalPatchCopy.Update(m_Scene, m_Cutting, patchResult) && m_SkeletalPatchChecks)
    {
        // 모델별 두 segment와 말단을 같은 C 경로로 차례로 검사한다.
        ++m_SkeletalPatchCheckIndex;
        // 새 geometry가 일반 프레임 준비 경로를 지난 뒤 캡처한다.
        m_CaptureFrame = 0;
    }

    // 부착 게시와 GPU 준비가 끝난 프레임에서 재절단 검사 상태를 진행한다.
    m_AttachedRecutChecks.Tick(m_Scene, m_Physics, m_Cutting, m_SkeletalPatchCopy.IsPending(), m_QueryFrame);
    m_RigBoneCutChecks.Tick(m_Scene, m_Physics, m_SkeletalPatchCopy, m_QueryFrame);

    // 45도 blend-zone 결과를 모델·모드마다 한 장씩 캡처한 뒤 다음 case로 진행한다.
    const uint32_t captureChecks[] = { 9, 10, 19, 20 };
    const bool patchCapturePending = m_SkeletalPatchCaptured < 4
        && m_SkeletalPatchCheckIndex == captureChecks[m_SkeletalPatchCaptured];
    const bool patchDiagnostic = m_SkeletalPatchChecks && m_SkeletalPatchCheckIndex < 20 && !m_SkeletalPatchCopy.IsPending()
        && (m_CapturePath.empty() || !patchCapturePending);
    if (patchDiagnostic) m_SkeletalPatchCopy.Reset(m_Scene, m_Physics, m_Cutting);

    // 자동 진단도 C와 같은 Static 요청·skin 선택 경로를 한 프레임에 한 번 실행한다.
    MeshCutting::CutPlaneData diagnosticPlane;
    const uint32_t patchRegion = m_SkeletalPatchCheckIndex / 2;
    if (patchDiagnostic && !Viewer::BuildSkeletalPatchDiagnosticPlane(m_Scene, patchRegion, diagnosticPlane))
        throw std::runtime_error("Skeletal patch diagnostic plane failed");

    // 첫 case에서 모델별 진단 중심을 향해 카메라와 이동 제어기를 함께 맞춘다.
    if (patchDiagnostic && (patchRegion % 5 == 0 || patchRegion % 5 == 3))
    {
        const Vector3 center = (diagnosticPlane.WorldCorners[0] + diagnosticPlane.WorldCorners[2]) * 0.5f;
        const Vector3 target = center + Vector3(1.0f, 0, 0);
        m_Camera.SetEyeAtUp(target + Vector3(0, 1, 4), target, Vector3(kYUnitVector));
        auto controller = std::make_unique<FlyingFPSCamera>(m_Camera, Vector3(kYUnitVector));
        controller->EnableMomentum(false);
        controller->SetMoveSpeed(5.0f);
        const Vector3 forward = m_Camera.GetForwardVec();
        controller->SetHeadingPitchAndPosition(std::atan2(-float(forward.GetX()), -float(forward.GetZ())),
            std::asin(float(forward.GetY())), m_Camera.GetPosition());
        m_CameraController = std::move(controller);
    }
    if (cutKey || patchDiagnostic)
    {
        MeshCutting::CutPlaneData plane;
        if (patchDiagnostic || m_CutPlanes.BuildData(m_ActiveCutPlane,plane))
        {
            // 현재 프레임 pose가 준비된 뒤 기존 Static 요청과 CPU 본 선택을 실행한다.
            if (patchDiagnostic)
                plane = diagnosticPlane;
            if (m_Cutting.RequestAll(plane,m_CapMode)) m_LastCutNormal = Vector3(plane.WorldPlane);
            const auto mode = patchDiagnostic ? (m_SkeletalPatchCheckIndex % 2
                ? Viewer::SkeletalJointMode::Influence : Viewer::SkeletalJointMode::Parent) : m_SkeletalJointMode;
            m_SkeletalPatchCopy.Request(m_Scene, plane, patchDiagnostic, mode, patchRegion, patchDiagnostic ? nullptr : &m_Physics);
        }
    }

    // 시연 탑은 시뮬레이션이 정한 시간만큼 진행되면 배치한 평면으로 한 번 자른다.
    const uint64_t demoCutStep = uint64_t(m_DemoCutSeconds * 60.0f);
    if (m_DemoTower && !m_DemoCutDone && m_DemoCutSeconds > 0.0f && m_Physics.GetSimulationStepCount() >= demoCutStep)
    {
        MeshCutting::CutPlaneData plane;
        if (m_CutPlanes.BuildData(m_ActiveCutPlane, plane) && m_Cutting.RequestAll(plane, m_CapMode))
            m_LastCutNormal = Vector3(plane.WorldPlane);
        m_DemoCutDone = true;
    }
    // 시뮬레이션 중 자동 절단은 깨어 있는 body가 모두 sleep할 때까지 기다린다.
    bool waitingForSleep = false;
    if ((m_AutoCuts || m_BenchmarkRemaining) && m_Physics.IsSimulationEnabled() && m_Physics.IsSimulationRunning() &&
        m_Physics.GetAwakeBodyCount())
    {
        // 진단 옵션이 있을 때만 시간 초과를 오류로 보고하고, 평소에는 한 번 경고한 뒤 계속 기다린다.
        if (++m_CutWaitFrames == 3000)
        {
            if (m_PhysicsCutChecks)
                throw std::runtime_error("Physics bodies did not sleep before the cut");
            Utility::Printf("Physics bodies still awake after 3000 frames; auto cut keeps waiting\n");
        }
        waitingForSleep = true;
    }
    else m_CutWaitFrames = 0;
    if (m_CutScenario.Active()) waitingForSleep = !m_CutScenario.AllowSubmit(m_Physics);
    m_CutScenario.Before(m_Scene, m_Physics, m_CutOwner, m_CutMesh);
    if (!m_Cutting.IsBusy() && !waitingForSleep && (m_AutoCuts || m_BenchmarkRemaining))
    {
        MeshCutting::CutPlaneData plane;
        bool valid = false;
        float epsilon = 1.0e-5f;
        if (m_AutoCuts || m_BenchmarkRemaining)
        {
            auto* owner = m_Scene.FindObject(m_CutOwner);
            auto* mesh = owner ? owner->FindMeshComponent(m_CutMesh) : nullptr;
            if (mesh)
            {
                const AffineTransform world = mesh->GetWorldTransform(owner->GetTransform());
                const float angle = m_CutAngle * XM_PI / 180.0f + (!m_RepeatCutPlane && m_AutoCutIndex % 2 ? XM_PIDIV2 : 0.0f);
                const Matrix3 rotation = Matrix3(Quaternion(Vector3(kZUnitVector),angle));
                valid = MeshCutting::TryBuildCutPlaneData({m_AutoCutWidth,1000.0f},
                    world * AffineTransform(rotation, Vector3(0,m_AutoCutY+m_CutStepY*m_AutoCutIndex,0)), plane);
                epsilon = float(Length(world.GetY())) * 1.0e-5f;
            }
        }
        else valid = m_CutPlanes.BuildData(m_ActiveCutPlane, plane);
        if (!valid) { m_AutoCuts=m_BenchmarkRemaining=0; Utility::Printf("Static cut plane rejected\n"); }
        const bool publish = !m_BenchmarkRemaining || m_BenchmarkRemaining == 1;
        if (valid)
        {
            m_LastCutNormal = Vector3(plane.WorldPlane);
            const bool accepted = m_CutScene ? m_Cutting.RequestAll(plane,m_CapMode) :
                m_Cutting.Request(m_CutOwner, m_CutMesh, plane, publish, epsilon, m_CapMode);
            if (!accepted)
            {
                Utility::Printf("Static cut request rejected: %s\n",m_Cutting.GetStatusText());
                m_AutoCuts = m_BenchmarkRemaining = 0;
            }
        }
    }

    // 실패 경로 시나리오는 제출 결과 확인, 정착 검사, 종료 시 완료 확인을 순서대로 한다.
    m_CutScenario.After(m_Scene, m_Physics, m_Cutting, m_CutOwner, m_CutMesh, m_AutoCuts);
    m_CutScenario.Poll(m_Scene, m_Physics);
    if (m_QueryExitFrame && m_QueryFrame >= m_QueryExitFrame) m_CutScenario.RequireDone();

    // GPU 절단 뒤 pick 규칙과 생성 조각 선택 overlay의 실제 렌더 경로를 검사한다.
    if (!m_Cutting.IsBusy() && !m_AutoCuts && !m_BenchmarkRemaining)
    {
        m_EditTargetChecks.Poll(m_Scene, &m_Target);
        m_EditApplyChecks.Poll(m_Scene, m_Physics);

        // 다른 편집 진단이 끝난 뒤 삭제하고 다음 프레임의 재생성 여부를 검사한다.
        if (m_EditTargetChecks.Finished() && m_EditApplyChecks.Finished())
            m_EditDeleteChecks.Poll(m_Scene, m_Physics, m_Cutting);
    }
    if (m_QueryExitFrame && m_QueryFrame >= m_QueryExitFrame &&
        (!m_EditTargetChecks.Finished() || !m_EditApplyChecks.Finished() || !m_EditDeleteChecks.Finished()))
        throw std::runtime_error("Edit target checks did not finish");

    // 패치 결과 격리까지 끝난 뒤 후보 없음·제출 거절도 최종 Static 게시 수를 검증한다.
    if (!m_Cutting.IsBusy() && !m_AutoCuts && !m_BenchmarkRemaining && !m_SkeletalPatchCopy.IsPending()
        && (!m_SkeletalPatchChecks || m_SkeletalPatchCheckIndex == 20) && m_ExpectedPublications != ~0u)
    {
        if (m_Publications != m_ExpectedPublications)
            throw std::runtime_error("Unexpected number of cut publications");
        Utility::Printf("Static cut publication validation passed: count=%u\n",m_Publications);
        m_ExpectedPublications = ~0u;
    }

    // 절단 뒤 모든 조각이 sleep하면 body 수·정착 위치를 한 번 검사한다.
    if (m_PhysicsCutChecks && !m_PhysicsCutChecked && m_Publications && !m_Cutting.IsBusy() && !m_AutoCuts && !m_BenchmarkRemaining)
    {
        if (m_Physics.GetAwakeBodyCount() == 0)
        {
            Viewer::RunPhysicsCutChecks(m_Scene, m_Physics, m_BodiesBeforeCuts, m_Publications);
            m_PhysicsCutChecked = true;
        }
        else if (++m_CutSettleFrames == 3000)
            throw std::runtime_error("Cut pieces did not sleep");
    }

    // We use viewport offsets to jitter sample positions from frame to frame (for TAA.)
    // D3D has a design quirk with fractional offsets such that the implicit scissor
    // region of a viewport is floor(TopLeftXY) and floor(TopLeftXY + WidthHeight), so
    // having a negative fractional top left, e.g. (-0.25, -0.25) would also shift the
    // BottomRight corner up by a whole integer.  One solution is to pad your viewport
    // dimensions with an extra pixel.  My solution is to only use positive fractional offsets,
    // but that means that the average sample position is +0.5, which I use when I disable
    // temporal AA.
    m_PickDepthReady = false;
    TemporalEffects::GetJitterOffset(m_MainViewport.TopLeftX, m_MainViewport.TopLeftY);

    m_MainViewport.Width = (float)g_SceneColorBuffer.GetWidth();
    m_MainViewport.Height = (float)g_SceneColorBuffer.GetHeight();
    m_MainViewport.MinDepth = 0.0f;
    m_MainViewport.MaxDepth = 1.0f;

    m_MainScissor.left = 0;
    m_MainScissor.top = 0;
    m_MainScissor.right = (LONG)g_SceneColorBuffer.GetWidth();
    m_MainScissor.bottom = (LONG)g_SceneColorBuffer.GetHeight();
}

// 순서 번호의 모델 공간 평면을 owner에 합성해 만들고 MAPLANE 로그를 남긴다.
bool ModelViewer::BuildMAPlane(const Viewer::GameObject& object, size_t index, MeshCutting::CutPlaneData& plane)
{
    // 해당 항목을 현재 평면으로 선택하고 월드 평면 생성 실패를 호출자에게 알린다.
    m_MAPlane.Select(index);
    if (!m_MAPlane.Build(object.GetTransform().ToAffine(), plane))
    {
        Viewer::SkeletalPatchCopy::LogDiagnostic("MA plane rejected: invalid owner transform or rectangle\n");
        return false;
    }

    // quiet에서는 평면 로그의 인자 준비도 생략한다.
    if (Viewer::CutPerf::Quiet())
        return true;

    // 목록 요청에만 순서 표기를 붙여 단일 인자의 기존 형식을 유지한다.
    char seq[32] = "";
    if (m_MAPlane.IsList)
        std::snprintf(seq, sizeof(seq), "seq=%u/%u ", unsigned(index + 1), unsigned(m_MAPlane.Entries.size()));

    // 정규화 모델 법선과 최종 월드 평면 및 실제 요청 프레임을 기록한다.
    Viewer::SkeletalPatchCopy::LogDiagnostic("MAPLANE %scenter=(%.9g,%.9g,%.9g) normal=(%.9g,%.9g,%.9g) half=(%.9g,%.9g) world=(%.9g,%.9g,%.9g,%.9g) frame=%u\n",
        seq, float(m_MAPlane.Center.GetX()), float(m_MAPlane.Center.GetY()), float(m_MAPlane.Center.GetZ()),
        float(m_MAPlane.Normal.GetX()), float(m_MAPlane.Normal.GetY()), float(m_MAPlane.Normal.GetZ()),
        m_MAPlane.HalfWidth, m_MAPlane.HalfHeight, float(plane.WorldPlane.GetX()),
        float(plane.WorldPlane.GetY()), float(plane.WorldPlane.GetZ()), float(plane.WorldPlane.GetW()), m_QueryFrame);
    return true;
}

// 목록 절단의 최종 결과를 집계하고, 대기 시간이 지나면 다음 평면을 원본 캐릭터에 요청한다.
void ModelViewer::UpdateMAPlaneSequence()
{
    // 목록이 아니거나 이미 끝났거나 첫 요청 전이면 아무것도 하지 않는다.
    if (!m_MAPlane.Enabled || !m_MAPlane.IsList || m_MASeqDone || !m_MASeqIssued)
        return;

    // 재시도 예약이나 GPU 작업이 모두 끝난 시점을 최종 결과로 집계한다.
    const size_t total = m_MAPlane.Entries.size();
    if (m_MASeqActive)
    {
        if (m_SkeletalPatchCopy.IsPending() || m_Cutting.IsBusy())
            return;
        m_MASeqActive = false;
        if (m_MASeqGotPublish)
            ++m_MASeqPublished;
        else
            ++m_MASeqRejected;
        m_MASeqGotPublish = false;
        m_MASeqFinishedTime = std::chrono::steady_clock::now();

        // 마지막 항목의 결과면 요약을 남기고 종료한다.
        if (m_MASeqIssued >= total)
        {
            m_MASeqDone = true;
            Viewer::SkeletalPatchCopy::LogDiagnostic("MASEQ done n=%u published=%u rejected=%u\n",
                unsigned(total), unsigned(m_MASeqPublished), unsigned(m_MASeqRejected));
            return;
        }
    }

    // 기존 시연 대기 시간이 지날 때까지 다음 요청을 미룬다.
    if (std::chrono::duration<float>(std::chrono::steady_clock::now() - m_MASeqFinishedTime).count() < m_DemoDelay)
        return;

    // 기존 연속 시연과 같이 원본 캐릭터를 이름으로 찾아 다음 평면을 요청한다.
    for (const auto& object : m_Scene.GetObjects())
        if (object->GetName() == (m_SkeletalBreakDemo == 1 ? "Xbot" : "CesiumMan"))
        {
            MeshCutting::CutPlaneData plane;
            if (!BuildMAPlane(*object, m_MASeqIssued, plane))
            {
                m_SkeletalDemoFailed = true;
                return;
            }
            m_MASeqActive = true;
            ++m_MASeqIssued;
            m_SkeletalPatchCopy.Request(m_Scene, plane, false, Viewer::SkeletalJointMode::Parent, UINT32_MAX, &m_Physics);
            Utility::Printf("Skeletal demo request frame=%u model=%u\n", m_QueryFrame, m_SkeletalBreakDemo);
            return;
        }

    // 원본 캐릭터가 없으면 시연 실패로 기록한다.
    Viewer::SkeletalPatchCopy::LogDiagnostic("MA plane rejected: original character not found\n");
    m_SkeletalDemoFailed = true;
}

// 자동 진단 캡처를 위해 모델 중심을 향한 카메라와 이동 제어기의 자세를 동기화한다.
void ModelViewer::FocusBreakCamera(const Vector3& center)
{
    // 기존 픽셀 진단과 같은 정면 5.5 m 거리로 모델을 담는다.
    const Vector3 offset(0, 0, 5.5f);
    m_Camera.SetEyeAtUp(center + offset, center, Vector3(kYUnitVector));
    m_Camera.Update();

    // 다음 마우스 이동도 새 카메라 자세에서 시작한다.
    const Vector3 forward = m_Camera.GetForwardVec();
    static_cast<FlyingFPSCamera*>(m_CameraController.get())->SetHeadingPitchAndPosition(
        std::atan2(-float(forward.GetX()), -float(forward.GetZ())), std::asin(float(forward.GetY())), m_Camera.GetPosition());
}

// solid 깊이 뒤 배경과 선택한 표시 모드를 그리고 평면·후처리를 수행한다.
// opt-in 진단은 장면 GPU 완료와 톤매핑 전 HDR 픽셀을 기록한다.
void ModelViewer::RenderScene( void )
{
    // MA 인자 거절 시 초기화하지 않은 렌더 자원에 접근하지 않는다.
    if (m_MAArgumentsFailed)
        return;

    Viewer::CutPerf::FrameCpu cutPerfRenderCpu(1);
    // 원래 owner에 조각이 commit된 것을 확인해 데모 캡처 신호 없이 게시를 판정한다.
    if (m_RecutRepro && !m_RecutResultFrame)
    {
        const uint32_t index = m_RecutRequested[1] ? 1u : 0u;
        const auto* owner = m_Scene.FindObject(m_RecutOwner);
        if (m_RecutRequested[index] && !m_RecutApplied[index])
        {
            // staging 조각은 세지 않고 원래 owner의 게시된 컴포넌트만 비교한다.
            if (owner && owner->GetMeshComponents().size() > m_RecutBeforePieces)
            {
                m_RecutApplied[index] = m_QueryFrame;
                Utility::Printf("RecutRepro published request=%u frame=%u\n", index + 1, m_QueryFrame);
                if (index == 1)
                {
                    m_RecutResultFrame = m_QueryFrame;
                    Utility::Printf("RecutRepro PASS request=2 frame=%u\n", m_QueryFrame);
                }
            }
            else if (!m_SkeletalPatchCopy.IsPending() && !m_Cutting.IsBusy())
                FailRecut("rejected", index + 1);
            else if (m_QueryFrame >= m_RecutRequested[index] + 600)
                FailRecut("timeout", index + 1);
        }
    }

    // 시연의 게시 프레임을 기록하고 기존 진단 캡처만 모델 중심으로 재배치한다.
    const uint32_t breakCapture = m_SkeletalPatchCopy.TakeCaptureRequest();
    if (breakCapture && m_SkeletalBreakDemo)
    {
        m_DemoAppliedFrame = m_QueryFrame;
        m_DemoAppliedTime = std::chrono::steady_clock::now();
        Utility::Printf("Skeletal demo Applied frame=%u model=%u\n", m_QueryFrame, m_SkeletalBreakDemo);
    }

    // 게시 완료부터 wall clock 대기 후 시작 클립을 멈추고 다음 클립만 반복한다.
    if (m_DemoAppliedFrame && !m_DemoNext.empty() && !m_DemoSwitched &&
        std::chrono::duration<float>(std::chrono::steady_clock::now() - m_DemoAppliedTime).count() >= m_DemoSwitchDelay)
        for (const auto& object : m_Scene.GetObjects())
            if (object->GetName() == (m_SkeletalBreakDemo == 1 ? "Xbot" : "CesiumMan"))
            {
                object->PauseAnimation(m_DemoStartClip);
                object->PlayAnimation(m_DemoNextClip);
                m_DemoSwitched = true;
                const std::string clip(m_DemoNext.begin(), m_DemoNext.end());
                Utility::Printf("Skeletal demo switch frame=%u clip=%s\n", m_QueryFrame, clip.c_str());
            }

    // 목록 절단은 게시 신호를 최종 결과 집계용으로 기록하고 다음 평면 요청을 진행한다.
    if (breakCapture && m_MASeqActive)
        m_MASeqGotPublish = true;
    UpdateMAPlaneSequence();

    // 요청 이후 모든 작업이 끝났는데 게시 신호가 없으면 자동 종료 대기를 해제한다.
    if (m_SkeletalDemoRequested && !m_DemoAppliedFrame && !m_SkeletalPatchCopy.IsPending() && !m_SkeletalDemoFailed
        && !m_MAPlane.IsList)
    {
        Utility::Printf("Skeletal demo ERROR: request rejected or Applied publication failed; exiting\n");
        m_SkeletalDemoFailed = true;
    }

    if (breakCapture && !m_SkeletalBreakDemo && !m_RecutRepro)
        for (const auto& object : m_Scene.GetObjects())
            if (object->GetName() == (breakCapture == 1 ? "Xbot" : "CesiumMan"))
            {
                const Vector3 center = object->GetTransform().ToAffine() * object->GetModelInstance()->GetModel()->m_BoundingSphere.GetCenter();
                FocusBreakCamera(center);
            }

    // 독립 픽셀 진단은 기존 프레임 명령 목록을 열기 전에 완료한다.
    if (m_SkeletalMaskChecks && !m_SkeletalMaskDone)
    {
        Viewer::RunSkeletalMaskChecks(m_Scene);
        m_SkeletalMaskDone = true;
    }

    GraphicsContext& gfxContext = GraphicsContext::Begin(L"Scene Render");
    Viewer::CutPerf::Block cutPerfRender(L"CP Render", gfxContext);
    if (breakCapture) TemporalEffects::ClearHistory(gfxContext);

    uint32_t FrameIndex = TemporalEffects::GetFrameIndexMod2();
    const D3D12_VIEWPORT& viewport = m_MainViewport;
    const D3D12_RECT& scissor = m_MainScissor;

    ParticleEffectManager::Update(gfxContext.GetComputeContext(), Graphics::GetFrameTime());

    {
        // Update global constants
        float costheta = cosf(g_SunOrientation);
        float sintheta = sinf(g_SunOrientation);
        float cosphi = cosf(g_SunInclination * 3.14159f * 0.5f);
        float sinphi = sinf(g_SunInclination * 3.14159f * 0.5f);

        Vector3 SunDirection = Normalize(Vector3( costheta * cosphi, sinphi, sintheta * cosphi ));
        m_SunShadowCamera.UpdateMatrix(-SunDirection, Vector3(kZero), Vector3(50.0f),
            (uint32_t)g_ShadowBuffer.GetWidth(), (uint32_t)g_ShadowBuffer.GetHeight(), 16);

        GlobalConstants globals;
        globals.ViewProjMatrix = m_Camera.GetViewProjMatrix();
        globals.SunShadowMatrix = m_SunShadowCamera.GetShadowMatrix();
        globals.CameraPos = m_Camera.GetPosition();
        globals.SunDirection = SunDirection;
        globals.SunIntensity = Vector3(Scalar(g_SunLightIntensity));

        // Begin rendering depth
        gfxContext.TransitionResource(g_SceneDepthBuffer, D3D12_RESOURCE_STATE_DEPTH_WRITE, true);
        gfxContext.ClearDepth(g_SceneDepthBuffer);

        MeshSorter sorter(MeshSorter::kDefault, m_RenderMode);
		sorter.SetCamera(m_Camera);
		sorter.SetViewport(viewport);
		sorter.SetScissor(scissor);
		sorter.SetDepthStencilTarget(g_SceneDepthBuffer);
		sorter.AddRenderTarget(g_SceneColorBuffer);

        // 위상 아일랜드 시각화 중에는 캐릭터 solid 메시를 그리지 않고 와이어프레임 선만 남긴다.
        const bool hideSceneMeshes = !m_SkeletalPatchCopy.GetTopologyViz().empty();
        if (!hideSceneMeshes)
        {
            m_Scene.Render(sorter);
        }

        sorter.Sort();

        {
            ScopedTimer _prof(L"Depth Pre-Pass", gfxContext);
            Viewer::CutPerf::Block cutPerfDepth(L"CP Depth", gfxContext);
            sorter.RenderMeshes(MeshSorter::kZPass, gfxContext, globals);
        }

        SSAO::Render(gfxContext, m_Camera);

        if (!SSAO::DebugDraw)
        {
            ScopedTimer _outerprof(L"Main Render", gfxContext);

            {
                ScopedTimer _prof(L"Sun Shadow Map", gfxContext);
                Viewer::CutPerf::Block cutPerfShadow(L"CP Shadow", gfxContext);

                MeshSorter shadowSorter(MeshSorter::kShadows);
				shadowSorter.SetCamera(m_SunShadowCamera);
				shadowSorter.SetDepthStencilTarget(g_ShadowBuffer);

                if (!hideSceneMeshes)
                {
                    m_Scene.Render(shadowSorter);
                }

                shadowSorter.Sort();
                shadowSorter.RenderMeshes(MeshSorter::kZPass, gfxContext, globals);
            }

            gfxContext.TransitionResource(g_SceneColorBuffer, D3D12_RESOURCE_STATE_RENDER_TARGET, true);
            gfxContext.ClearColor(g_SceneColorBuffer);

            // 깊이를 쓰지 않는 선·점의 실루엣 가장자리를 배경이 덮지 않도록 먼저 그린다.
            // 위상 아일랜드 시각화 중에는 배경을 검정으로 두기 위해 skybox를 건너뛴다.
            if (!hideSceneMeshes)
            {
                Renderer::DrawSkybox(gfxContext, m_Camera, viewport, scissor);
            }

            {
                ScopedTimer _prof(L"Render Color", gfxContext);
                Viewer::CutPerf::Block cutPerfColor(L"CP Color", gfxContext);

                gfxContext.TransitionResource(g_SSAOFullScreen, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                gfxContext.TransitionResource(g_SceneDepthBuffer, D3D12_RESOURCE_STATE_DEPTH_READ);
                gfxContext.SetRenderTarget(g_SceneColorBuffer.GetRTV(), g_SceneDepthBuffer.GetDSV_DepthReadOnly());
                gfxContext.SetViewportAndScissor(viewport, scissor);

                sorter.RenderMeshes(MeshSorter::kOpaque, gfxContext, globals);
            }

            sorter.RenderMeshes(MeshSorter::kTransparent, gfxContext, globals);

            // 다음 클릭에서 장면 깊이와 동일한 카메라·뷰포트를 사용한다.
            m_PickDepthCamera = m_Camera;
            m_PickDepthReady = true;
            const unsigned planeCount = Viewer::RenderCutPlanes(gfxContext, m_CutPlanes, m_Target.Object,
                m_Camera, viewport, scissor);
            if (m_ViewDiagnosticPending)
                Utility::Printf("ModelViewer diagnostic: plane draw queued, planes=%u, lines=%u\n", planeCount, planeCount * 22);
        }
    }

    // Some systems generate a per-pixel velocity buffer to better track dynamic and skinned meshes.  Everything
    // is static in our scene, so we generate velocity from camera motion and the depth buffer.  A velocity buffer
    // is necessary for all temporal effects (and motion blur).
    MotionBlur::GenerateCameraVelocityBuffer(gfxContext, m_Camera, true);

    TemporalEffects::ResolveImage(gfxContext);

    ParticleEffectManager::Render(gfxContext, m_Camera, g_SceneColorBuffer, g_SceneDepthBuffer,  g_LinearDepth[FrameIndex]);

    // Until I work out how to couple these two, it's "either-or".
    if (DepthOfField::Enable)
        DepthOfField::Render(gfxContext, m_Camera.GetNearClip(), m_Camera.GetFarClip());
    else
        MotionBlur::RenderObjectBlur(gfxContext, g_VelocityBuffer);

    // 시연은 게시 후 지정 간격으로 저장하고 기존 진단은 자체 캡처 조건을 유지한다.
    // 시연은 기본 8장·20프레임 간격이고, -capture-count가 있으면 그 장수와 -capture-step 간격을 쓴다.
    const uint32_t demoCount = m_CaptureCount ? m_CaptureCount : 8;
    const uint32_t demoStep = m_CaptureCount ? m_CaptureStep : 20;
    const bool demoCapture = m_SkeletalBreakDemo && !m_CapturePath.empty() && m_DemoAppliedFrame && m_DemoCaptured < demoCount
        && m_QueryFrame - m_DemoAppliedFrame == m_DemoCaptured * demoStep;

    // 두 번째 게시 캡처는 별도 순번으로 세고 120프레임 관찰 범위 안에서 저장한다.
    const bool recutCapture = m_RecutRepro && !m_CapturePath.empty() && m_RecutApplied[1]
        && m_RecutCaptured < demoCount && m_QueryFrame - m_RecutApplied[1] == m_RecutCaptured * demoStep;
    // 부착 재절단 검사는 첫 재절단 게시 프레임부터 같은 간격으로 저장한다.
    if (m_AttachedRecutChecks.Enabled && !m_AttachedRecutFrame && m_AttachedRecutChecks.Stage >= 2)
        m_AttachedRecutFrame = m_QueryFrame;
    const bool attachedCapture = m_AttachedRecutFrame && !m_CapturePath.empty()
        && m_RecutCaptured < demoCount && m_QueryFrame - m_AttachedRecutFrame == m_RecutCaptured * demoStep;
    const bool capture = attachedCapture || recutCapture || demoCapture || (!m_RecutRepro && !m_SkeletalBreakDemo && (breakCapture || (!m_CapturePath.empty() && !m_CaptureComplete && ++m_CaptureFrame >= (m_SkeletalPatchChecks ? std::max(3u, m_CaptureTargetFrame) : m_CaptureTargetFrame)
        && !m_AutoCuts && !m_BenchmarkRemaining && !m_Cutting.IsBusy()
        && (!m_CaptureCount || (m_CaptureFrame - m_CaptureTargetFrame) % m_CaptureStep == 0)
        && (!m_SkeletalPatchChecks || (m_SkeletalPatchCaptured < 4 && m_SkeletalPatchCheckIndex == (m_SkeletalPatchCaptured / 2) * 10 + (m_SkeletalPatchCaptured % 2) + 9 && !m_SkeletalPatchCopy.IsPending())))));
    cutPerfRender.End();
    gfxContext.Finish(m_ViewDiagnosticPending || capture);
    if (capture)
    {
        // 패치 진단은 45도 blend-zone의 A/B 간격을 모델별 파일에 저장한다.
        m_ActiveCapturePath = m_CapturePath;
        if (breakCapture && !m_SkeletalBreakDemo && !m_RecutRepro)
        {
            wchar_t directory[MAX_PATH];
            GetTempPathW(MAX_PATH, directory);
            m_ActiveCapturePath = std::wstring(directory) + L"SP7b/SP7e2-" + (breakCapture == 1 ? L"Xbot" : L"CesiumMan");
        }

        // 재현 전용 파일명과 순번은 기존 데모 카운터와 독립적으로 유지한다.
        if (recutCapture)
        {
            m_ActiveCapturePath += L"-recut-second-" + std::to_wstring(m_RecutCaptured++);
            Utility::Printf("RecutRepro capture request=2 frame=%u index=%u age=%u\n",
                m_QueryFrame, m_RecutCaptured - 1, m_QueryFrame - m_RecutApplied[1]);
        }

        // 부착 재절단 캡처는 별도 파일 이름과 순번을 쓴다.
        if (attachedCapture)
            m_ActiveCapturePath += L"-attached-recut-" + std::to_wstring(m_RecutCaptured++);

        // 게시 프레임부터 20프레임 간격의 순번을 세 자리 파일 이름에 붙인다.
        if (demoCapture)
        {
            const auto number = std::to_wstring(m_DemoCaptured++);
            m_ActiveCapturePath += L"-demo-" + std::wstring(3 - number.size(), L'0') + number;

            // 현재 카메라와 전방 2.5 m 시선 대상 및 물리 누적 step을 짧게 기록한다.
            const Vector3 eye = m_Camera.GetPosition();
            const Vector3 target = eye + m_Camera.GetForwardVec() * 2.5f;
            Utility::Printf("Demo cap f=%u i=%u +%u eye=(%.3g,%.3g,%.3g) target=(%.3g,%.3g,%.3g) sim=%u run=%u steps=%llu\n",
                m_QueryFrame, m_DemoCaptured - 1, m_QueryFrame - m_DemoAppliedFrame,
                float(eye.GetX()), float(eye.GetY()), float(eye.GetZ()),
                float(target.GetX()), float(target.GetY()), float(target.GetZ()),
                m_Physics.IsSimulationEnabled() ? 1u : 0u, m_Physics.IsSimulationRunning() ? 1u : 0u,
                static_cast<unsigned long long>(m_Physics.GetSimulationStepCount()));
        }
        if (m_SkeletalPatchChecks)
        {
            m_ActiveCapturePath += L"-model" + std::to_wstring(m_SkeletalPatchCaptured / 2 + 1)
                + (m_SkeletalPatchCaptured % 2 ? L"-influence" : L"-parent");
            ++m_SkeletalPatchCaptured;
        }

        // 일반 연속 캡처는 순번을 붙이고 지정 장수를 채운 뒤에만 완료로 둔다.
        const bool sequence = m_CaptureCount && !m_RecutRepro && !m_SkeletalBreakDemo && !m_SkeletalPatchChecks && !breakCapture;
        if (sequence)
        {
            const auto number = std::to_wstring(m_SequenceCaptured++);
            m_ActiveCapturePath += L"-seq-" + std::wstring(number.size() < 4 ? 4 - number.size() : 0, L'0') + number;
        }
        m_CaptureComplete = (!m_SkeletalPatchChecks || m_SkeletalPatchCaptured == 4) && (!sequence || m_SequenceCaptured >= m_CaptureCount);

        // 연속 캡처는 용량을 줄이려고 HDR 파일을 생략하고 post만 저장한다.
        if (!m_CaptureCount)
            g_SceneColorBuffer.ExportToFile(m_ActiveCapturePath + L"-hdr.raw");

        // 위상 아일랜드 선은 overlay에만 그려지므로 직전 프레임의 overlay를 따로 저장한다.
        if (!m_SkeletalPatchCopy.GetTopologyViz().empty())
        {
            g_OverlayBuffer.ExportToFile(m_ActiveCapturePath + L"-overlay.raw");
        }
        auto& restore = GraphicsContext::Begin(L"Restore capture state");
        restore.TransitionResource(g_SceneColorBuffer, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        restore.Finish(true);
        m_CapturePostPending = true;
    }
    if (m_ViewDiagnosticPending)
    {
        Utility::Printf("ModelViewer diagnostic: scene GPU work completed, view=%u\n", static_cast<unsigned>(m_RenderMode));
        m_ViewDiagnosticPending = false;
    }
}

// 편집 안내와 절단 처리·거절 사유를 화면에 표시한다.
void ModelViewer::RenderUI(GraphicsContext& context)
{
    // MA 인자 거절 시 초기화하지 않은 UI 자원에 접근하지 않는다.
    if (m_MAArgumentsFailed)
        return;

    if (m_CapturePostPending)
    {
        g_SceneColorBuffer.ExportToFile(m_ActiveCapturePath + L"-post.raw");
        auto& restore = GraphicsContext::Begin(L"Restore capture state");
        restore.TransitionResource(g_SceneColorBuffer, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        restore.Finish(true);
        m_CapturePostPending = false;
        Utility::Printf("ModelViewer diagnostic: HDR/post pixels captured, view=%u, typedUAV=%u\n", static_cast<unsigned>(m_RenderMode), g_bTypedUAVLoadSupport_R11G11B10_FLOAT);
    }

    // 실제 골격 상태를 기존 편집 overlay와 같은 화면에 표시한다.
    m_SkeletalChecks.Draw(context, m_Scene, m_Camera,
        float(g_OverlayBuffer.GetWidth()), float(g_OverlayBuffer.GetHeight()));

    // 위상 아일랜드 snapshot은 충돌 표시 여부와 무관하게 얇은 선 overlay로 그린다.
    m_CollisionDraw.DrawWorldLines(context, m_Camera,
        float(g_OverlayBuffer.GetWidth()), float(g_OverlayBuffer.GetHeight()), m_SkeletalPatchCopy.GetTopologyViz());
    if (g_ShowCollision)
        m_CollisionDraw.Draw(context, m_Scene, m_Physics, m_Camera,
            float(g_OverlayBuffer.GetWidth()), float(g_OverlayBuffer.GetHeight()));

    // 위상 시각화의 조기 반환에서도 최종 거절 사유만 한 줄 남긴다.
    if (!m_SkeletalPatchCopy.GetTopologyViz().empty())
    {
        // 일반 도움말은 생략하되 비어 있지 않은 거절은 같은 HUD 좌표에 표시한다.
        const auto& rejection = m_SkeletalPatchCopy.GetLastRejectionReason();
        if (!rejection.empty())
        {
            TextContext text(context);
            text.Begin();
            text.SetTextSize(22.0f);
            text.ResetCursor(20.0f, 80.0f);
            text.DrawFormattedString("Last skeletal cut rejection: %s\n", rejection.c_str());
            text.End();
        }
        return;
    }

    // 일반 편집 경로는 기즈모와 절단 상태 및 마지막 거절을 함께 표시한다.
    m_Gizmo.Render(context, m_Scene, m_Target, m_Camera,
        float(g_OverlayBuffer.GetWidth()), float(g_OverlayBuffer.GetHeight()));
    TextContext text(context);
    text.Begin();
    text.SetTextSize(22.0f);
    text.ResetCursor(20.0f, 80.0f);
    text.DrawString("Left click: select object | Hold right mouse + WASD/QE: camera\n");
    text.DrawString("Q: View/select (hide gizmo) | W: Move | E: Rotate | R: Local axis/center scale\n");
    text.DrawString("Cut Plane: cyan grid, click inside to select | Scale X/Z or center XZ (Y fixed)\n");
    text.DrawFormattedString("C: cut static meshes in plane area | %s\n",m_Cutting.GetStatusText());
    if (!m_SkeletalPatchCopy.GetLastRejectionReason().empty())
        text.DrawFormattedString("Last skeletal cut rejection: %s\n", m_SkeletalPatchCopy.GetLastRejectionReason().c_str());
    text.DrawFormattedString("H: collision hulls %s\n", bool(g_ShowCollision) ? "on" : "off");
    text.DrawFormattedString("P: physics %s | bodies: %zu\n",
        !m_Physics.IsSimulationEnabled() ? "disabled" : (bool(g_PhysicsRunning) ? "running" : "paused"),
        m_Physics.GetSimulationBodyCount());
    if (m_CutGap > 0) text.DrawFormattedString("Diagnostic piece separation: %.3f\n",m_CutGap);

    // -cut-benchmark 실행 중에는 남은 횟수를, 끝나면 측정 결과를 표시한다.
    if (m_BenchmarkRemaining) text.DrawFormattedString("Cut benchmark: running, %u cuts left\n", m_BenchmarkRemaining);
    else if (m_BenchmarkText[0])
    {
        text.DrawFormattedString("%s\n", m_BenchmarkText);
        text.DrawFormattedString("%s\n", m_BenchmarkStageText);
        text.DrawFormattedString("%s\n", m_BenchmarkCapText);
        text.DrawFormattedString("GPU: %s\n", m_GpuName.c_str());
    }

    text.DrawFormattedString("L: %s axes | Esc during drag: cancel | Mode: %s\n",
        m_Gizmo.IsLocal() ? "Local" : "World", m_Gizmo.GetMode() == Viewer::TransformGizmo::View ? "View" :
        (m_Gizmo.GetMode() == Viewer::TransformGizmo::Translate ? "Move" :
        (m_Gizmo.GetMode() == Viewer::TransformGizmo::Rotate ? "Rotate" : "Scale")));
    text.DrawFormattedString("V: display = %s (Solid -> Wireframe -> Vertices)\n",
        m_RenderMode == Renderer::RenderMode::Solid ? "Solid" :
        (m_RenderMode == Renderer::RenderMode::Wireframe ? "Wireframe" : "Vertices"));
    text.DrawString("Ctrl+Z: undo last completed drag (128 commands)\n");
    const Viewer::GameObject* selected = m_Scene.FindObject(m_Target.Object);
    if (selected && m_Target.IsMesh())
        text.DrawFormattedString("Selected: %s (ID %llu) piece %llu\n", selected->GetName().c_str(),
            static_cast<unsigned long long>(selected->GetId()), static_cast<unsigned long long>(m_Target.Mesh));
    else if (selected)
        text.DrawFormattedString("Selected: %s (ID %llu)\n", selected->GetName().c_str(),
            static_cast<unsigned long long>(selected->GetId()));
    else
        text.DrawString("Selected: none\n");
    text.End();
}

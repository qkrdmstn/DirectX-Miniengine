#pragma once
#include "../../MeshCutting/Geometry/CutPlane.h"
#include <cstdint>
#include <string>
#include <vector>

class GeometryRevision;
struct Joint;

namespace Viewer
{
class MeshComponent;

// CA-3a2b: 절단 제출 시점의 pose snapshot으로 교차 성분을 CPU에서 계산해 비용과 분포를 진단한다.
namespace CrossingSnapshot
{
    // Submit이 고정한 입력과 같은 값을 가리키는 읽기 전용 뷰이며 소유하지 않는다.
    struct Input
    {
        const GeometryRevision* Geometry = nullptr;
        const Joint* Joints = nullptr;                          // 준비된 전체 팔레트
        const std::vector<Math::Matrix4>* Frames = nullptr;     // component section별 제출 프레임
        const std::vector<uint32_t>* SkinSections = nullptr;    // component section -> skin 번호(정적은 UINT32_MAX)
        MeshCutting::CutPlaneData Plane;                        // component-local 평면
        const std::vector<uint32_t>* State = nullptr;           // 제거 상태, 없으면 null
        const std::vector<std::vector<uint32_t>>* Masks = nullptr; // section별 팔레트 마스크, influence면 null
    };

    // 한 요청의 집계와 단계별 시간이며 valid=0이면 나머지는 0이다.
    struct Result
    {
        bool Valid = false, OverlapKnown = false;
        uint32_t Tris = 0, Available = 0, Crossing = 0, Strict = 0, OnEdge = 0, Touch = 0, Coplanar = 0, Invalid = 0;
        uint32_t Comps = 0, InRect = 0, OverlapPatch = 0, SelectedComps = 0, AddTris = 0, Emitted = 0;
        uint32_t WeightSelected = 0; // 기존 weight 패치가 고르는 사용 가능한 삼각형 수(성분 비트에도 포함된다)
        double MsSkin = 0, MsSign = 0, MsWeight = 0, MsBfs = 0, MsTotal = 0;
        size_t Bytes = 0;
    };

    // Submit 이전 요청이 쓰도록 컴포넌트의 현재 준비 pose에서 Input의 소유 저장소를 채운다.
    struct OwnedInput
    {
        OwnedInput() = default;
        // View가 자기 멤버를 가리키므로 복사·이동으로 포인터가 어긋나지 않게 막는다.
        OwnedInput(const OwnedInput&) = delete;
        OwnedInput& operator=(const OwnedInput&) = delete;

        Input View;
        std::vector<Math::Matrix4> Frames;
        std::vector<uint32_t> SkinSections;
        std::vector<std::vector<uint32_t>> Masks; // 비어 있는 선택(P=0)은 모두 0이다.
        std::vector<uint32_t> State;
    };

    // 상태를 바꾸지 않고 준비 pose·제거 상태를 복사한다. 준비되지 않았으면 false이다.
    bool CaptureFromComponent(const MeshComponent& source, const MeshCutting::CutPlaneData& localPlane,
        OwnedInput& output);

    // 전체 skin 정점의 부호와 교차 성분을 계산한다. 위상이 무효면 Valid=false로 돌려준다.
    // stateBits가 있으면 선택된 성분의 사용 가능한 삼각형을 State 번호 비트(32개씩 한 word)로 내보낸다.
    Result Analyze(const Input& input, std::vector<uint32_t>* stateBits = nullptr);

    // request·attempt와 결과를 MACOMP 한 줄로 만든다.
    std::string FormatLine(uint64_t request, uint32_t attempt, const Result& result);
}
}

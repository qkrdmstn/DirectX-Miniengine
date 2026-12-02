#pragma once

#include <cstddef>
#include <string>

namespace Viewer
{
    // 현재 기본값에서 게시가 확인된 절단 사례 하나이며 -ma-plane-list 형식의 평면 목록을 담는다.
    struct GoodCutCase
    {
        const wchar_t* Name;
        unsigned DemoModel;     // -skeletal-break-demo 값(1=Xbot, 2=CesiumMan)
        const wchar_t* PlaneList;
    };

    // Tools/CutPerf/Run-CutAnywhere.ps1의 $Cells 값에 모델 단위 배율(Xbot 0.01, CesiumMan 1.0)을 곱한 사례 표.
    static const GoodCutCase kGoodCutCases[] =
    {
        { L"xbot-thighs", 1,
          L"0,0.0064,0.0005/0,1,0/0.004/0.003" },
        { L"xbot-waist", 1,
          L"0.0001,0.011850000000000001,0/0,1,0/0.004/0.004" },
        { L"xbot-spine-arms", 1,
          L"0,0.0128,-0.0002/0,1,0/0.004/0.004" },
        { L"xbot-shoulder", 1,
          L"0.00105,0.0143,-0.00027/0.7071067811865475,0.7071067811865475,0/0.0012/0.0012" },
        { L"xbot-knee", 1,
          L"0.00123,0.0058,0.001/0,1,0/0.0012/0.0012" },
        { L"xbot-hand", 1,
          L"-0.0021,0.008,0.0001/0,1,0/0.0012/0.0012" },
        { L"xbot-seq-legs-arm", 1,
          L"-0.0008500000000000001,0.0064,0.0001/0,1,0/0.0012/0.0012;0.00115,0.0064,0.0008500000000000001/0,1,0/0.0012/0.0012;0.0017000000000000001,0.0128,-0.00014000000000000001/0,1,0/0.0012/0.0012" },
        { L"xbot-seq-arm-legs", 1,
          L"0.0017000000000000001,0.0128,-0.00014000000000000001/0,1,0/0.0012/0.0012;0.00115,0.0064,0.0008500000000000001/0,1,0/0.0012/0.0012;-0.0008500000000000001,0.0064,0.0001/0,1,0/0.0012/0.0012" },
        { L"cesium-thighs", 2,
          L"-0.02,0.47,0.03/0,1,0/0.4/0.3" },
        { L"cesium-waist", 2,
          L"-0.02,0.8,0.03/0,1,0/0.4/0.4" },
        { L"cesium-spine-arms", 2,
          L"-0.02,0.95,0.07/0,1,0/0.4/0.4" },
        { L"cesium-knee", 2,
          L"0.054,0.34,-0.103/0,1,0/0.12/0.12" },
    };

    // 사례 이름으로 표의 항목을 찾아 돌려주며 없으면 nullptr이다.
    inline const GoodCutCase* FindGoodCutCase(const std::wstring& name)
    {
        // 표를 처음부터 훑어 이름이 같은 항목을 찾는다.
        for (const GoodCutCase& entry : kGoodCutCases)
            if (name == entry.Name)
                return &entry;

        // 일치하는 항목이 없으면 nullptr을 돌려준다.
        return nullptr;
    }
}

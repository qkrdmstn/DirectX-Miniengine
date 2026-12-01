// 측정 로그 BUILD 줄에 쓰는 커밋 해시와 변경 여부다. 빌드 전 단계가 만든 BuildInfo.h를 이 파일에서만 읽는다.
// 이렇게 하면 커밋이 바뀌어도 이 파일 하나만 다시 컴파일된다. 생성 파일이 없으면 unknown으로 둔다.
#if __has_include("BuildInfo.h")
#include "BuildInfo.h"
#endif

namespace Viewer
{
    namespace CutPerf
    {
        // 빌드한 커밋의 짧은 해시를 돌려준다. git 정보가 없으면 unknown이다.
        const char* BuildCommit()
        {
#ifdef CUTPERF_BUILD_COMMIT
            return CUTPERF_BUILD_COMMIT;
#else
            return "unknown";
#endif
        }

        // 빌드 때 추적 파일에 커밋되지 않은 변경이 있었는지 돌려준다.
        bool BuildDirty()
        {
#ifdef CUTPERF_BUILD_DIRTY
            return CUTPERF_BUILD_DIRTY != 0;
#else
            return false;
#endif
        }
    }
}
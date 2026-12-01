#pragma once
// 단일 절단 성능 로그다. -cut-perf-log <파일 경로>가 있을 때만 켜지며 기본은 꺼짐이다.
// 켜지면 요청부터 게시까지의 CPU·GPU 구간과 프레임별 CPU·GPU 시간을 그 파일에 한 줄씩 남긴다.
// 보조 옵션: -cut-perf-quiet 1(PatchLog 파일 기록 끔), -cut-perf-gpu 0(GPU timestamp·프로파일 블록 끔),
// -cut-perf-only-target 1(대상 외 오브젝트 그리기 생략), -cut-perf-focus 1(카메라를 대상에 맞춤),
// -cut-perf-second-bone <본 이름>(첫 게시 뒤 같은 프로세스에서 두 번째 절단).
#include "CommandContext.h"
#include "CommandListManager.h"
#include "GraphicsCore.h"
#include "Display.h"
#include "ReadbackBuffer.h"
#include "EngineProfiling.h"
#include "Util/CommandLineArg.h"
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <intrin.h>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <dxgi1_4.h>
#include <wrl/client.h>

namespace GameCore { extern HWND g_hWnd; }
namespace Graphics { extern uint32_t g_NativeWidth; extern uint32_t g_NativeHeight; }

namespace Viewer
{
    namespace CutPerf
    {
        // 로그는 메모리에 모아 두었다가 크기가 차거나 종료할 때 파일에 쓴다. 측정 구간 안의 파일 I/O를 피하기 위해서다.
        inline FILE*& LogFile() { static FILE* file = nullptr; return file; }
        inline std::string& LogBuffer() { static std::string buffer; return buffer; }

        // 버퍼를 파일에 쓴 횟수다. 요청 중 측정 구간에 파일 I/O가 섞였는지 확인하는 데 쓴다.
        inline uint64_t& FlushCount() { static uint64_t value = 0; return value; }

        // 모인 로그를 파일에 쓰고 실제로 쓴 횟수를 센다.
        inline void Flush()
        {
            auto& buffer = LogBuffer();
            if (LogFile() && !buffer.empty())
            {
                fwrite(buffer.data(), 1, buffer.size(), LogFile());
                fflush(LogFile());
                ++FlushCount();
            }
            buffer.clear();
        }

        inline bool Enabled()
        {
            // 옵션은 실행 중 변하지 않으므로 처음 한 번만 읽고, 종료 시 남은 로그를 쓰도록 등록한다.
            static const bool enabled = []
            {
                std::wstring path;
                if (!CommandLineArgs::GetString(L"cut-perf-log", path) || path.empty())
                    return false;
                if (_wfopen_s(&LogFile(), path.c_str(), L"w") != 0 || !LogFile())
                    return false;
                // 버퍼를 먼저 만들어야 종료 시 등록한 Flush보다 늦게 소멸한다.
                LogBuffer().reserve(1u << 20);
                std::atexit([] { Flush(); });
                return true;
            }();
            return enabled;
        }

        // 정수 옵션 값을 읽는다. 옵션이 없으면 fallback을 반환한다.
        inline uint32_t Value(const wchar_t* key, uint32_t fallback)
        {
            uint32_t value = fallback;
            CommandLineArgs::GetInteger(key, value);
            return value;
        }

        // PatchLog 파일 기록을 끄는 옵션이다. 측정 옵션이 켜진 경우에만 유효하다.
        inline bool Quiet()
        {
            static const bool quiet = Enabled() && Value(L"cut-perf-quiet", 0) != 0;
            return quiet;
        }

        // GPU timestamp 쿼리와 프로파일 블록을 만들지 않는 CPU 전용 모드를 고르는 옵션이다.
        inline bool GpuEnabled()
        {
            static const bool gpu = Enabled() && Value(L"cut-perf-gpu", 1) != 0;
            return gpu;
        }

        inline double NowMs()
        {
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        // 한 줄을 메모리 버퍼에 쌓는다.
        inline void Log(const char* format, ...)
        {
            if (!Enabled()) return;
            char line[1024];
            va_list args;
            va_start(args, format);
            vsnprintf(line, sizeof(line), format, args);
            va_end(args);
            auto& buffer = LogBuffer();
            buffer += line;
            if (buffer.size() > (256u << 10)) Flush();
        }

        // 렌더에 쓰는 어댑터 이름과 전용 비디오 메모리, 켜진 옵션을 한 번 남긴다.
        inline void LogEnvironment()
        {
            if (!Enabled()) return;
            Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
            Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
            if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))
                || FAILED(factory->EnumAdapterByLuid(Graphics::g_Device->GetAdapterLuid(), IID_PPV_ARGS(&adapter))))
                return;
            DXGI_ADAPTER_DESC1 desc = {};
            adapter->GetDesc1(&desc);
            Log("ENV adapter=%ls dedicatedVideoMiB=%llu sharedSystemMiB=%llu vendor=%04x device=%04x revision=%u\n", desc.Description,
                uint64_t(desc.DedicatedVideoMemory >> 20), uint64_t(desc.SharedSystemMemory >> 20),
                desc.VendorId, desc.DeviceId, desc.Revision);
            Log("OPTIONS quiet=%d gpu=%d onlyTarget=%u focus=%u\n", Quiet() ? 1 : 0, GpuEnabled() ? 1 : 0,
                Value(L"cut-perf-only-target", 0), Value(L"cut-perf-focus", 0));
        }

        // 빌드 때 생성된 BuildInfo.h의 커밋 해시와 변경 여부다. CutPerfBuildInfo.cpp 한 곳에서만 정의한다.
        const char* BuildCommit();
        bool BuildDirty();

        // 로그 줄의 따옴표 구분이 깨지지 않게 큰따옴표를 작은따옴표로 바꾸고 앞뒤 공백을 지운다.
        inline std::string Sanitize(std::string text)
        {
            // 큰따옴표를 작은따옴표로 바꾼다.
            for (char& c : text)
                if (c == '"') c = '\'';

            // 앞뒤 공백과 개행을 지운다.
            const size_t first = text.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) return std::string();
            const size_t last = text.find_last_not_of(" \t\r\n");
            return text.substr(first, last - first + 1);
        }

        // 와이드 문자열을 로그용 UTF-8 문자열로 바꾼다.
        inline std::string ToUtf8(const wchar_t* text)
        {
            const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
            if (size <= 1) return std::string();
            std::string result(size_t(size) - 1, '\0');
            WideCharToMultiByte(CP_UTF8, 0, text, -1, &result[0], size, nullptr, nullptr);
            return result;
        }

        // CPUID 브랜드 문자열(0x80000002~4)을 읽는다. 지원하지 않으면 unknown이다.
        inline std::string CpuBrand()
        {
#if defined(_M_X64) || defined(_M_IX86)
            // 확장 리프가 브랜드 문자열까지 지원하는지 확인한다.
            int info[4] = {};
            __cpuid(info, int(0x80000000));
            if (unsigned(info[0]) < 0x80000004u) return "unknown";

            // 세 리프의 레지스터 값을 이어 붙인다.
            char brand[49] = {};
            for (int i = 0; i < 3; ++i)
            {
                __cpuid(info, int(0x80000002) + i);
                memcpy(brand + i * 16, info, 16);
            }
            return Sanitize(brand);
#else
            return "unknown";
#endif
        }

        // ntdll의 RtlGetVersion으로 실제 OS 버전(major.minor.build)을 읽는다.
        inline std::string OsVersion()
        {
            // 호환성 설정에 가려지지 않는 RtlGetVersion을 찾는다.
            using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
            const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
            const auto getVersion = ntdll ? reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion")) : nullptr;
            OSVERSIONINFOW version = {};
            version.dwOSVersionInfoSize = sizeof(version);
            if (!getVersion || getVersion(&version) != 0) return "unknown";

            // 버전 세 값을 한 문자열로 만든다.
            char text[64];
            snprintf(text, sizeof(text), "%lu.%lu.%lu", version.dwMajorVersion, version.dwMinorVersion, version.dwBuildNumber);
            return text;
        }

        // 창이 있는 모니터의 현재 주사율(Hz)이다. 알 수 없으면 0이다. GDI가 필요해 CutPerfMachine.cpp에서 정의한다.
        unsigned RefreshHz();

        // 로그 머리에 기기(MACHINE)·화면(DISPLAY)·빌드(BUILD) 줄을 한 번 남긴다. 장치와 창이 만들어진 뒤 첫 프레임에서 부른다.
        inline void LogMachine()
        {
            if (!Enabled()) return;

            // 렌더에 쓰는 어댑터의 설명, 드라이버 버전, 전용 메모리를 읽는다.
            std::string gpu = "unknown";
            unsigned driver[4] = {};
            bool driverKnown = false;
            unsigned long long vramMb = 0;
            Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
            Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
            if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))
                && SUCCEEDED(factory->EnumAdapterByLuid(Graphics::g_Device->GetAdapterLuid(), IID_PPV_ARGS(&adapter))))
            {
                DXGI_ADAPTER_DESC1 desc = {};
                adapter->GetDesc1(&desc);
                gpu = Sanitize(ToUtf8(desc.Description));
                vramMb = desc.DedicatedVideoMemory >> 20;
                LARGE_INTEGER umd = {};
                if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umd)))
                {
                    driver[0] = HIWORD(umd.HighPart);
                    driver[1] = LOWORD(umd.HighPart);
                    driver[2] = HIWORD(umd.LowPart);
                    driver[3] = LOWORD(umd.LowPart);
                    driverKnown = true;
                }
            }
            char umdText[64] = "unknown";
            if (driverKnown) snprintf(umdText, sizeof(umdText), "%u.%u.%u.%u", driver[0], driver[1], driver[2], driver[3]);
            Log("MACHINE gpu=\"%s\" umd=%s vram_mb=%llu\n", gpu.c_str(), umdText, vramMb);

            // CPU 브랜드와 논리 코어 수, OS 버전을 남긴다.
            Log("MACHINE cpu=\"%s\" logical=%u\n", CpuBrand().c_str(), std::thread::hardware_concurrency());
            Log("MACHINE os=%s\n", OsVersion().c_str());

            // 창 클라이언트 크기, 렌더 해상도, 수직 동기화, 주사율을 남긴다. VSync는 시작 옵션(-vsync, 기본 켜짐)과 같은 규칙으로 읽는다.
            RECT client = {};
            GetClientRect(GameCore::g_hWnd, &client);
            const unsigned vsync = Value(L"vsync", 1) != 0 ? 1u : 0u;
            const unsigned hz = RefreshHz();
            char refresh[16] = "unknown";
            if (hz) snprintf(refresh, sizeof(refresh), "%u", hz);
            Log("DISPLAY client=%ldx%ld render=%ux%u vsync=%u refresh_hz=%s\n", client.right - client.left, client.bottom - client.top,
                Graphics::g_NativeWidth, Graphics::g_NativeHeight, vsync, refresh);

            // 빌드 구성과 커밋을 남긴다.
#if defined(_DEBUG)
            const char* config = "Debug";
#elif defined(PROFILE)
            const char* config = "Profile";
#elif defined(RELEASE)
            const char* config = "Release";
#else
            const char* config = "Unknown";
#endif
            Log("BUILD config=%s commit=%s dirty=%d\n", config, BuildCommit(), BuildDirty() ? 1 : 0);
        }

        // 요청 시작 시각·프레임 번호와 요청 번호다. 모든 구간 시각은 이 시작점에서 잰다.
        inline double& RequestMs() { static double value = 0; return value; }
        inline uint64_t& RequestFrame() { static uint64_t value = 0; return value; }
        inline unsigned& RequestId() { static unsigned value = 0; return value; }

        inline void BeginRequest()
        {
            if (!Enabled()) return;
            RequestMs() = NowMs();
            RequestFrame() = Graphics::GetFrameCount();
            ++RequestId();
            Log("REQUEST id=%u frame=%llu\n", RequestId(), RequestFrame());
        }

        // 카메라 위치(xyz)와 회전(xyzw)이다. 요청 시작과 종료 값을 비교해 카메라가 움직였는지 판정한다.
        inline float* CameraPose() { static float value[7] = {}; return value; }

        // 카메라 표본이 한 번이라도 찍혔는지 나타낸다.
        inline bool& CameraSampled() { static bool value = false; return value; }

        // 카메라 변환을 읽기 전용으로 복사한다. 측정 옵션이 꺼져 있으면 아무것도 하지 않는다.
        template <class CameraT>
        inline void SampleCamera(const CameraT& camera)
        {
            if (!Enabled()) return;

            // 위치와 회전을 일반 float로 옮겨 보관한다.
            DirectX::XMFLOAT3 position;
            DirectX::XMFLOAT4 rotation;
            DirectX::XMStoreFloat3(&position, camera.GetPosition());
            DirectX::XMStoreFloat4(&rotation, camera.GetRotation());
            float* pose = CameraPose();
            pose[0] = position.x;
            pose[1] = position.y;
            pose[2] = position.z;
            pose[3] = rotation.x;
            pose[4] = rotation.y;
            pose[5] = rotation.z;
            pose[6] = rotation.w;
            CameraSampled() = true;
        }

        // 요청 시작 때 복사해 둔 카메라 값과 지금 값이 다른지 돌려준다.
        inline bool CameraMoved(const float* start)
        {
            // 일곱 값 중 하나라도 다르면 움직인 것으로 본다.
            const float* now = CameraPose();
            for (int i = 0; i < 7; ++i)
                if (now[i] != start[i]) return true;
            return false;
        }

        // 요청 이후 경과 ms와 프레임 수로 단계 도달 시각을 남긴다.
        inline void Mark(const char* stage)
        {
            if (!Enabled()) return;
            Log("MARK id=%u stage=%s t_ms=%.3f dframe=%llu\n", RequestId(), stage,
                NowMs() - RequestMs(), Graphics::GetFrameCount() - RequestFrame());
        }

        // 범위의 CPU 벽시계 시간(ms)을 범위 종료 시 남긴다.
        struct Cpu
        {
            const char* Name;
            double Start = Enabled() ? NowMs() : 0.0;
            explicit Cpu(const char* name) : Name(name) {}
            bool Active = Enabled();

            // 지역 변수의 수명은 유지하면서 세부 측정 구간만 한 번 종료한다.
            void End()
            {
                // 비활성 구간은 시계를 읽거나 로그를 남기지 않는다.
                if (!Active) return;
                Active = false;
                const double end = NowMs();
                Log("CPU id=%u name=%s ms=%.3f t_end_ms=%.3f\n", RequestId(), Name, end - Start, end - RequestMs());
            }

            // 조기 반환이나 예외에서도 아직 열린 측정 구간을 기록한다.
            ~Cpu()
            {
                // 명시적으로 종료한 구간은 다시 기록하지 않는다.
                End();
            }
        };

        // 프레임 함수의 CPU 시간 칸이다. Update와 RenderScene이 각자 한 칸씩 쓴다.
        inline double& FrameCpuMs(int slot) { static double value[2] = {}; return value[slot]; }
        struct FrameCpu
        {
            int Slot;
            double Start = Enabled() ? NowMs() : 0.0;
            explicit FrameCpu(int slot) : Slot(slot) {}
            ~FrameCpu() { if (Enabled()) FrameCpuMs(Slot) = NowMs() - Start; }
        };

        // GPU timestamp 한 쌍이다. 완료 fence가 끝난 뒤 Poll에서 읽어 로그에 남긴다.
        struct Query
        {
            Microsoft::WRL::ComPtr<ID3D12QueryHeap> Heap;
            ReadbackBuffer Readback;
            std::string Name;
            uint64_t Frequency = 0, Fence = 0;
            unsigned Request = 0;
        };
        inline std::vector<std::shared_ptr<Query>>& PendingQueries()
        {
            static std::vector<std::shared_ptr<Query>> value;
            return value;
        }

        inline void Poll()
        {
            if (!GpuEnabled()) return;
            auto& pending = PendingQueries();
            for (auto it = pending.begin(); it != pending.end();)
            {
                auto& q = **it;
                if (!Graphics::g_CommandManager.IsFenceComplete(q.Fence)) { ++it; continue; }
                const auto* ticks = static_cast<const uint64_t*>(q.Readback.Map());
                const double us = double(ticks[1] - ticks[0]) * 1e6 / double(q.Frequency);
                q.Readback.Unmap();
                Log("GPU id=%u name=%s us=%.3f\n", q.Request, q.Name.c_str(), us);
                it = pending.erase(it);
            }
        }

        // 명령 기록 구간을 timestamp로 감싼다. 시작 직전 barrier를 flush하므로 barrier는 구간 밖이다.
        struct Gpu
        {
            CommandContext& Context;
            std::shared_ptr<Query> Q;
            Gpu(CommandContext& context, const char* name) : Context(context)
            {
                if (!GpuEnabled()) return;
                Q = std::make_shared<Query>();
                Q->Name = name;
                Q->Request = RequestId();
                D3D12_QUERY_HEAP_DESC desc = {};
                desc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
                desc.Count = 2;
                ASSERT_SUCCEEDED(Graphics::g_Device->CreateQueryHeap(&desc, IID_PPV_ARGS(&Q->Heap)));
                ASSERT_SUCCEEDED(Graphics::g_CommandManager.GetCommandQueue()->GetTimestampFrequency(&Q->Frequency));
                Q->Readback.Create(L"CutPerf timestamp", 2, 8);
                Context.FlushResourceBarriers();
                Context.InsertTimeStamp(Q->Heap.Get(), 0);
            }
            void End()
            {
                if (!Q) return;
                Context.InsertTimeStamp(Q->Heap.Get(), 1);
                Context.ResolveTimeStamps(Q->Readback.GetResource(), Q->Heap.Get(), 2);
                Q->Fence = Graphics::g_CommandManager.GetGraphicsQueue().GetNextFenceValue();
                PendingQueries().push_back(std::move(Q));
            }
            ~Gpu() { End(); }
        };

        // EngineProfiling 블록(GPU 타이머 포함)을 Release에서도 켠다. 프레임별 CPU·GPU 시간 수집용이다.
        struct Block
        {
            CommandContext* Context = nullptr;
            bool Active = false;
            Block(const wchar_t* name, CommandContext& context)
            {
                if (!GpuEnabled()) return;
                Context = &context;
                Active = true;
                EngineProfiling::BeginBlock(name, Context);
            }
            void End()
            {
                if (!Active) return;
                Active = false;
                EngineProfiling::EndBlock(Context);
            }
            ~Block() { End(); }
        };

        // 버퍼의 논리 크기와 실제 할당 크기를 남긴다.
        inline void Memory(const char* scope, const char* name, const GpuBuffer& buffer)
        {
            if (!Enabled()) return;
            auto* resource = const_cast<ID3D12Resource*>(buffer.GetResource());
            if (!resource) return;
            const auto desc = resource->GetDesc();
            const auto info = Graphics::g_Device->GetResourceAllocationInfo(0, 1, &desc);
            Log("MEM id=%u scope=%s name=%s logical=%llu allocated=%llu\n", RequestId(), scope, name,
                uint64_t(buffer.GetBufferSize()), uint64_t(info.SizeInBytes));
        }

        // 직전 프레임의 한 줄을 남긴다. 블록 값은 EngineProfiling이 이번 프레임 시작에 확정한 직전 프레임 값이다.
        inline void LogPreviousFrame(double wallMs, double patchSkinCpuMs, double patchSkinGpuMs, unsigned patchSkinPieces)
        {
            const wchar_t* names[] = { L"CP Scene Update", L"CP Render", L"CP Depth", L"CP Shadow", L"CP Color" };
            float cpu[5] = {}, gpu[5] = {};
            bool ok[5] = {};
            if (GpuEnabled())
                for (int i = 0; i < 5; ++i)
                    ok[i] = EngineProfiling::GetLastBlockTimes(names[i], cpu[i], gpu[i]);
            Log("FRAME f=%llu wall_ms=%.3f cpuUpdate_ms=%.3f cpuRender_ms=%.3f "
                "upd_gpu=%.3f ren_gpu=%.3f depth_gpu=%.3f shadow_gpu=%.3f color_gpu=%.3f "
                "ok=%d%d%d%d%d skin_cpu=%.3f skin_gpu=%.3f skin_pieces=%u\n",
                Graphics::GetFrameCount() - 1, wallMs, FrameCpuMs(0), FrameCpuMs(1),
                gpu[0], gpu[1], gpu[2], gpu[3], gpu[4],
                ok[0], ok[1], ok[2], ok[3], ok[4], patchSkinCpuMs, patchSkinGpuMs, patchSkinPieces);
        }

        // Update 시작에서 직전 프레임 행을 쓰고 완료된 GPU 쿼리를 회수한다. 이 함수는 Update CPU 측정 밖에서 호출한다.
        // 대상 외 오브젝트 숨김(-cut-perf-only-target 1)도 여기서 3프레임째에 한 번 적용한다.
        template <class SceneT>
        inline void FrameBegin(SceneT& scene, uint32_t queryFrame, const char* targetName)
        {
            if (!Enabled()) return;

            // 직전 프레임 간격과 조각 스키닝 블록 시간을 모아 한 줄로 남긴다.
            static double previousUpdateMs = 0.0;
            const double nowMs = NowMs();
            double skinCpu = 0.0, skinGpu = 0.0;
            unsigned skinPieces = 0;
            if (GpuEnabled())
                for (const auto& object : scene.GetObjects())
                    for (const auto& component : object->GetMeshComponents())
                    {
                        float cpuMs = 0.0f, gpuMs = 0.0f;
                        if (component->HasSkinnedPatch() && !component->PatchSkinTimingName.empty()
                            && EngineProfiling::GetLastBlockTimes(component->PatchSkinTimingName, cpuMs, gpuMs))
                        {
                            skinCpu += cpuMs;
                            skinGpu += gpuMs;
                            ++skinPieces;
                        }
                    }
            if (previousUpdateMs == 0.0)
            {
                LogMachine();
                LogEnvironment();
            }
            else LogPreviousFrame(nowMs - previousUpdateMs, skinCpu, skinGpu, skinPieces);
            previousUpdateMs = nowMs;
            Poll();

            // 대상 외 오브젝트는 갱신은 그대로 두고 그리기만 건너뛴다.
            if (queryFrame == 3 && targetName && Value(L"cut-perf-only-target", 0) == 1)
                for (const auto& object : scene.GetObjects())
                    if (object->GetName() != targetName)
                        for (const auto& component : object->GetMeshComponents())
                            component->PublishVisible = false;
        }
    }
}

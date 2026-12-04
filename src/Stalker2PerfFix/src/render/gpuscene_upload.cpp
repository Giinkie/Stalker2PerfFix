// GpuSceneParallelUpload ([gpuscene-par], Render.GpuSceneParallelUpload):
// Sets r.GPUScene.ParallelUpdate = 1 so FGPUScene::UploadGeneral batches run across worker threads
// instead of forcing single-threaded execution (stock default is 0 in S.T.A.L.K.E.R. 2 v2.1.0).
//
// Verified disassembly in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
//   .rdata L"r.GPUScene.ParallelUpdate" (UTF-16LE NUL): exe+0x97E1E9C
//   exe+0x3AE972E: 44 89 37                 mov dword ptr [rdi], r14d      ; r14d = 0 (stock default)
//   exe+0x3AE9731: 89 6C 24 20              mov dword ptr [rsp+20h], ebp
//   exe+0x3AE9735: 48 8D 0D 64 A1 64 06     lea rcx, [exe+0xA1338A0]       ; &TAutoConsoleVariable<int32>
//   exe+0x3AE973C: 48 8D 15 59 87 CF 05     lea rdx, [exe+0x97E1E9C]       ; L"r.GPUScene.ParallelUpdate"
//   exe+0x3AE9743: 48 8D 7C 24 30           lea rdi, [rsp+30h]
//   exe+0x3AE9748: 49 89 F8                 mov r8, rdi
//   exe+0x3AE974B: 49 89 F1                 mov r9, rsi
//   exe+0x3AE974E: E8 43 92 06 FD           call exe+0x0B52996             ; TAutoConsoleVariable<int32>::ctor
//
// Inside TAutoConsoleVariable<int32>::ctor (exe+0x0B52996):
//   exe+0x0B529EE: FF 50 68                 call qword ptr [rax+68h]       ; AsVariableInt()
//   exe+0x0B529F1: 48 89 46 10              mov qword ptr [rsi+10h], rax   ; stores TConsoleVariableData<int32>* at autoVar+0x10
//
// Verified render-thread readers of [exe+0xA1338B0] (autoVar+0x10):
//   exe+0x02619CA: 48 8B 05 DF 1E ED 09     mov rax, qword ptr [exe+0xA1338B0]
//   exe+0x02619D1: 83 78 04 00              cmp dword ptr [rax+4], 0
//   exe+0x2304773: 48 8B 05 36 F1 E2 07     mov rax, qword ptr [exe+0xA1338B0]
//   exe+0x230477A: 83 78 04 00              cmp dword ptr [rax+4], 0
#include "common.h"

#include <algorithm>
#include <cstring>

namespace s2pf {
namespace {

constexpr wchar_t kVarName[] = L"r.GPUScene.ParallelUpdate";

constexpr char kRegister[] =
    "48 8D 0D ?? ?? ?? ?? "
    "48 8D 15 ?? ?? ?? ?? "
    "48 8D 7C 24 ?? "
    "49 89 F8 "
    "49 89 F1 "
    "E8 ?? ?? ?? ??";

constexpr char kCtorAsIntStore[] = "FF 50 68 48 89 46 10";
constexpr char kReaderPattern[] = "48 8B 05 ?? ?? ?? ?? 83 78 04 00";

int32_t* volatile* g_slot = nullptr;
bool g_searched = false;
bool g_ours = false;
bool g_reportedOther = false;
bool g_yielded = false;

const uint8_t* FindUniqueUtf16(const Section& sec, const wchar_t* str, size_t byteLen)
{
    if (!sec.begin || !sec.end || sec.Size() < byteLen) return nullptr;
    const uint8_t* hit = nullptr;
    for (const uint8_t* p = sec.begin; p + byteLen <= sec.end; p += 2) {
        if (std::memcmp(p, str, byteLen) != 0) continue;
        if (hit) return nullptr;
        hit = p;
    }
    return hit;
}

void WriteValues(int32_t* values, int32_t v)
{
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&values[0]), v);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&values[1]), v);
}

}  // namespace

bool FindGpuSceneParallelUpload()
{
    if (g_slot) return true;
    if (g_searched) return false;
    g_searched = true;

    const GameModule& game = Game();
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, kVarName, sizeof(kVarName));
    if (!namePtr) {
        Log("[gpuscene-par] string r.GPUScene.ParallelUpdate not found uniquely: GpuSceneParallelUpload unavailable");
        return false;
    }

    const auto regHits = FindRipRefs(game.text, kRegister, 10, 14, namePtr, 8);
    if (regHits.size() != 1) {
        Log("[gpuscene-par] registration pattern matched %zu times (expected 1): GpuSceneParallelUpload unavailable",
            regHits.size());
        return false;
    }
    uint8_t* const site = regHits[0];

    uint8_t* const autoVar = RipTarget(site, 3, 7);
    uint8_t* const ctor = RipTarget(site + 25, 1, 5);
    uint8_t* const slotAddr = autoVar + 0x10;
    if ((reinterpret_cast<uintptr_t>(autoVar) & 7u) != 0 ||
        !game.data.Contains(slotAddr, sizeof(void*)) ||
        !game.text.Contains(ctor, 0x80)) {
        Log("[gpuscene-par] decoded registration pointers out of range: GpuSceneParallelUpload unavailable");
        return false;
    }

    const Section ctorWindow{ctor, (std::min)(ctor + 0x80, game.text.end)};
    if (FindPatternAll(ctorWindow, kCtorAsIntStore, 4).size() != 1) {
        Log("[gpuscene-par] TAutoConsoleVariable::ctor store mismatch: GpuSceneParallelUpload unavailable");
        return false;
    }

    const auto readerHits = FindRipRefs(game.text, kReaderPattern, 3, 7, slotAddr, 64);
    const int readerCount = static_cast<int>(readerHits.size());
    if (readerCount < 1) {
        Log("[gpuscene-par] no render-thread readers found for slot: GpuSceneParallelUpload unavailable");
        return false;
    }

    g_slot = reinterpret_cast<int32_t* volatile*>(slotAddr);
    Log("[gpuscene-par] r.GPUScene.ParallelUpdate registered at exe+0x%zX, slot at exe+0x%zX (%d readers)",
        static_cast<size_t>(site - game.base),
        static_cast<size_t>(slotAddr - game.base),
        readerCount);
    return true;
}

void SetGpuSceneParallelUpload(bool enabled)
{
    if (!g_slot) {
        if (!enabled || !FindGpuSceneParallelUpload()) return;
    }

    int32_t* const value = *g_slot;
    if (!value) return;  // Static initializer has not run yet; monitor thread retries in 1s.

    if (!enabled) g_yielded = false;

    if (enabled && !g_ours && !g_yielded) {
        if (value[0] == 0 && value[1] == 0) {
            WriteValues(value, 1);
            g_ours = true;
            Log("[gpuscene-par] r.GPUScene.ParallelUpdate set to 1 (parallel GPU scene instance upload active)");
        } else if (!g_reportedOther) {
            g_reportedOther = true;
            Log("[gpuscene-par] r.GPUScene.ParallelUpdate is already %d/%d (external config): left untouched",
                value[0], value[1]);
        }
    } else if (!enabled && g_ours) {
        g_ours = false;
        if (value[0] == 1 && value[1] == 1) {
            WriteValues(value, 0);
            Log("[gpuscene-par] r.GPUScene.ParallelUpdate restored to 0");
        }
    } else if (enabled && g_ours && (value[0] != 1 || value[1] != 1)) {
        g_ours = false;
        g_yielded = true;
        Log("[gpuscene-par] r.GPUScene.ParallelUpdate changed externally to %d/%d: yielding", value[0], value[1]);
    }
}

#ifdef S2PF_SELFTEST
void GpuSceneParallelUploadResetForTest(int32_t* volatile* slot)
{
    g_slot = slot;
    g_searched = (slot != nullptr);
    g_ours = false;
    g_reportedOther = false;
    g_yielded = false;
}

int32_t* volatile* GpuSceneParallelUploadSlotForTest()
{
    return g_slot;
}
#endif

}  // namespace s2pf

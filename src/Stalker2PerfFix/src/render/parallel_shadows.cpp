// ParallelShadows ([par-shadows], Render.ParallelNonWholeSceneShadows):
// Enables r.ParallelShadowsNonWholeScene = 1 so non-whole-scene shadow draw setup runs in parallel
// across worker threads instead of single-threaded (stock default is 0 in S.T.A.L.K.E.R. 2 v2.1.0).
//
// Verified disassembly in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
//   L"r.ParallelShadowsNonWholeScene" reg exe+0x03B3D06C -> autoVar 0x0A1A1898 -> slot(+0x10) data+0x0A1A18A8
//   ctor exe+0x00B52996; RT reader exe+0x002D367D (48 8B 05 24 E2 EC 09  83 78 04 00)
#include "common.h"

#include <algorithm>
#include <cstring>

namespace s2pf {
namespace {

constexpr wchar_t kVarName[] = L"r.ParallelShadowsNonWholeScene";

constexpr char kRegTcv[] =
    "48 8D 0D ?? ?? ?? ?? "
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "48 8D ?? 24 ?? "
    "49 89 ?? "
    "E8 ?? ?? ?? ??";
constexpr char kCtorAsIntStore[] = "FF 50 68 48 89 46 10";
constexpr char kRtReader[] = "48 8B 05 ?? ?? ?? ?? 83 78 04 00";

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

bool FindParallelShadows()
{
    if (g_slot) return true;
    if (g_searched) return false;
    g_searched = true;

    const GameModule& game = Game();
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, kVarName, sizeof(kVarName));
    if (!namePtr) {
        Log("[par-shadows] r.ParallelShadowsNonWholeScene name not found uniquely: disabled");
        return false;
    }

    const auto regHits = FindRipRefs(game.text, kRegTcv, 10, 14, namePtr, 8);
    if (regHits.size() != 1) {
        Log("[par-shadows] registration matched %zu times (expected 1): disabled", regHits.size());
        return false;
    }
    uint8_t* const site = regHits[0];

    uint8_t* const autoVar = RipTarget(site, 3, 7);
    uint8_t* const ctor = RipTarget(site + 29, 1, 5);
    uint8_t* const slotAddr = autoVar + 0x10;
    if ((reinterpret_cast<uintptr_t>(autoVar) & 7u) != 0 ||
        !game.data.Contains(slotAddr, sizeof(void*)) ||
        !game.text.Contains(ctor, 0x80)) {
        Log("[par-shadows] decoded registration pointers out of range: disabled");
        return false;
    }

    const Section ctorWindow{ctor, (std::min)(ctor + 0x80, game.text.end)};
    if (FindPatternAll(ctorWindow, kCtorAsIntStore, 4).size() != 1) {
        Log("[par-shadows] TAutoConsoleVariable::ctor store mismatch: disabled");
        return false;
    }

    const auto readers = FindRipRefs(game.text, kRtReader, 3, 7, slotAddr, 16);
    if (readers.empty()) {
        Log("[par-shadows] no render-thread readers found for slot: disabled");
        return false;
    }

    g_slot = reinterpret_cast<int32_t* volatile*>(slotAddr);
    Log("[par-shadows] r.ParallelShadowsNonWholeScene registered at exe+0x%zX, slot at data+0x%zX (%zu reader(s))",
        static_cast<size_t>(site - game.base),
        static_cast<size_t>(slotAddr - game.base),
        readers.size());
    return true;
}

void SetParallelShadows(bool enabled)
{
    if (!g_slot) {
        if (!enabled || !FindParallelShadows()) return;
    }

    int32_t* const value = *g_slot;
    if (!value) return;

    if (!enabled) g_yielded = false;

    if (enabled && !g_ours && !g_yielded) {
        if (value[0] == 0 && value[1] == 0) {
            WriteValues(value, 1);
            g_ours = true;
            Log("[par-shadows] r.ParallelShadowsNonWholeScene set to 1 (was 0)");
        } else if (!g_reportedOther) {
            g_reportedOther = true;
            Log("[par-shadows] r.ParallelShadowsNonWholeScene is already %d/%d (external config): left untouched",
                value[0], value[1]);
        }
    } else if (!enabled && g_ours) {
        g_ours = false;
        if (value[0] == 1 && value[1] == 1) {
            WriteValues(value, 0);
            Log("[par-shadows] r.ParallelShadowsNonWholeScene restored to 0");
        }
    } else if (enabled && g_ours && (value[0] != 1 || value[1] != 1)) {
        g_ours = false;
        g_yielded = true;
        Log("[par-shadows] r.ParallelShadowsNonWholeScene changed externally to %d/%d: yielding", value[0], value[1]);
    }
}

#ifdef S2PF_SELFTEST
void ParallelShadowsResetForTest(int32_t* volatile* slot)
{
    g_slot = slot;
    g_searched = (slot != nullptr);
    g_ours = false;
    g_reportedOther = false;
    g_yielded = false;
}

int32_t* volatile* ParallelShadowsSlotForTest()
{
    return g_slot;
}
#endif

}  // namespace s2pf

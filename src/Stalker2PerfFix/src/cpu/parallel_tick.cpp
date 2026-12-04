// ParallelTick ([async-tick], CPU.AsyncTickDispatch, CPU.AsyncTickCleanup, CPU.ConcurrentTickQueue):
// Enables UE5's tick-graph async task dispatch/cleanup (and optional concurrent tick queuing)
// so FTickTaskSequencer::ReleaseTickGroup (~47% inclusive GameThread in ETW traces) offloads
// tick dispatch & cleanup work onto worker threads instead of running synchronously on GameThread.
//
// Verified disassembly in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
//   tick.AllowConcurrentTickQueue (stock 0 @ r15d):
//     reg exe+0x0331C948 -> autoVar 0x0A25CE88 -> slot(+0x10) data+0x0A25CE98 -> GT reader exe+0x020303DB
//   tick.AllowAsyncTickDispatch (stock 0 @ r15d):
//     reg exe+0x0331C97E -> autoVar 0x0A25CEA0 -> slot(+0x10) data+0x0A25CEB0 -> GT reader exe+0x00049484
//   tick.AllowAsyncTickCleanup (stock 0 @ r15d):
//     reg exe+0x0331C9B4 -> autoVar 0x0A25CEB8 -> slot(+0x10) data+0x0A25CEC8 -> GT reader exe+0x0004952C
#include "common.h"

#include <algorithm>
#include <cstring>

namespace s2pf {
namespace {

constexpr wchar_t kDispatchName[] = L"tick.AllowAsyncTickDispatch";
constexpr wchar_t kCleanupName[] = L"tick.AllowAsyncTickCleanup";
constexpr wchar_t kConcurrentName[] = L"tick.AllowConcurrentTickQueue";

constexpr char kRegTcv[] =
    "48 8D 0D ?? ?? ?? ?? "
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "48 8D ?? 24 ?? "
    "49 89 ?? "
    "E8 ?? ?? ?? ??";
constexpr char kCtorAsIntStore[] = "FF 50 68 48 89 46 10";
constexpr char kGtReader[] = "48 8B 05 ?? ?? ?? ?? 83 38 00";

struct TickAutoVar {
    const char* label;
    const wchar_t* cvarName;
    size_t nameBytes;
    int32_t* volatile* slot = nullptr;
    bool ours = false;
    bool reportedOther = false;
    bool yielded = false;
};

TickAutoVar g_vars[3]{
    {"AsyncTickDispatch", kDispatchName, sizeof(kDispatchName)},
    {"AsyncTickCleanup", kCleanupName, sizeof(kCleanupName)},
    {"ConcurrentTickQueue", kConcurrentName, sizeof(kConcurrentName)},
};
bool g_searched = false;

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

bool FindOneVar(const GameModule& game, TickAutoVar& v)
{
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, v.cvarName, v.nameBytes);
    if (!namePtr) {
        Log("[async-tick] %s name not found uniquely: disabled", v.label);
        return false;
    }

    const auto regHits = FindRipRefs(game.text, kRegTcv, 10, 14, namePtr, 8);
    if (regHits.size() != 1) {
        Log("[async-tick] %s registration matched %zu times (expected 1): disabled", v.label, regHits.size());
        return false;
    }
    uint8_t* const site = regHits[0];

    uint8_t* const autoVar = RipTarget(site, 3, 7);
    uint8_t* const ctor = RipTarget(site + 29, 1, 5);
    uint8_t* const slotAddr = autoVar + 0x10;
    if ((reinterpret_cast<uintptr_t>(autoVar) & 7u) != 0 ||
        !game.data.Contains(slotAddr, sizeof(void*)) ||
        !game.text.Contains(ctor, 0x80)) {
        Log("[async-tick] %s registration pointers out of range: disabled", v.label);
        return false;
    }

    const Section ctorWindow{ctor, (std::min)(ctor + 0x80, game.text.end)};
    if (FindPatternAll(ctorWindow, kCtorAsIntStore, 4).size() != 1) {
        Log("[async-tick] %s TAutoConsoleVariable::ctor store mismatch: disabled", v.label);
        return false;
    }

    const auto readers = FindRipRefs(game.text, kGtReader, 3, 7, slotAddr, 16);
    if (readers.empty()) {
        Log("[async-tick] %s has 0 .text readers at data+0x%zX: disabled",
            v.label, static_cast<size_t>(slotAddr - game.base));
        return false;
    }

    v.slot = reinterpret_cast<int32_t* volatile*>(slotAddr);
    Log("[async-tick] %s located at data+0x%zX (%zu reader(s))",
        v.label, static_cast<size_t>(slotAddr - game.base), readers.size());
    return true;
}

void ApplyOneVar(TickAutoVar& v, bool enabled)
{
    if (!v.slot) return;
    int32_t* const value = *v.slot;
    if (!value) return;

    if (!enabled) v.yielded = false;

    if (enabled && !v.ours && !v.yielded) {
        if (value[0] == 0 && value[1] == 0) {
            WriteValues(value, 1);
            v.ours = true;
            Log("[async-tick] %s set to 1 (was 0)", v.label);
        } else if (!v.reportedOther) {
            v.reportedOther = true;
            Log("[async-tick] %s is already %d/%d (external config): left untouched",
                v.label, value[0], value[1]);
        }
    } else if (!enabled && v.ours) {
        v.ours = false;
        if (value[0] == 1 && value[1] == 1) {
            WriteValues(value, 0);
            Log("[async-tick] %s restored to 0", v.label);
        }
    } else if (enabled && v.ours && (value[0] != 1 || value[1] != 1)) {
        v.ours = false;
        v.yielded = true;
        Log("[async-tick] %s changed externally to %d/%d: yielding", v.label, value[0], value[1]);
    }
}

}  // namespace

bool FindParallelTick()
{
    if (g_searched) return g_vars[0].slot != nullptr || g_vars[1].slot != nullptr || g_vars[2].slot != nullptr;
    g_searched = true;

    const GameModule& game = Game();
    const bool a = FindOneVar(game, g_vars[0]);
    const bool b = FindOneVar(game, g_vars[1]);
    const bool c = FindOneVar(game, g_vars[2]);
    return a || b || c;
}

void ApplyParallelTick(bool asyncDispatch, bool asyncCleanup, bool concurrentQueue)
{
    if (!g_searched && (asyncDispatch || asyncCleanup || concurrentQueue)) {
        FindParallelTick();
    }
    ApplyOneVar(g_vars[0], asyncDispatch);
    ApplyOneVar(g_vars[1], asyncCleanup);
    ApplyOneVar(g_vars[2], concurrentQueue);
}

#ifdef S2PF_SELFTEST
void ParallelTickResetForTest(
    int32_t* volatile* dispatchSlot, int32_t* volatile* cleanupSlot, int32_t* volatile* concurrentSlot)
{
    g_vars[0].slot = dispatchSlot;
    g_vars[1].slot = cleanupSlot;
    g_vars[2].slot = concurrentSlot;
    for (auto& v : g_vars) {
        v.ours = false;
        v.reportedOther = false;
        v.yielded = false;
    }
    g_searched = (dispatchSlot != nullptr || cleanupSlot != nullptr || concurrentSlot != nullptr);
}

void ParallelTickSlotsForTest(
    int32_t* volatile*& dispatchSlot, int32_t* volatile*& cleanupSlot, int32_t* volatile*& concurrentSlot)
{
    dispatchSlot = g_vars[0].slot;
    cleanupSlot = g_vars[1].slot;
    concurrentSlot = g_vars[2].slot;
}
#endif

}  // namespace s2pf

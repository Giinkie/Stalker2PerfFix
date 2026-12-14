// TaskStealFast ([task-steal], CPU.TaskStealFastEmpty):
// Eliminates wasted QueryPerformanceCounter + double conversion + TLS/vtable MaxStealTime
// lookups on empty worker-queue checks in LowLevelTasks::FQueueRegistry::DequeueSteal.
//
// In ETW traces, DequeueSteal consumes ~6.0-6.5% process-wide CPU (including ~2.0-2.15% in
// ntdll!RtlQueryPerformanceCounter alone) because it reads QPC and TaskGraph.MaxStealTime
// for every queue and priority even when all queues are completely empty (~99%+ of checks).
//
// Verified addresses in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
//   Call site inside LowLevelTasks::FScheduler::WorkerLoop (exe+0x031A912A):
//     exe+0x031A9196: E8 FD 2E 0F FF                  call DequeueLocal
//     ...
//     exe+0x031A91B2: E8 8B D0 39 FF                  call exe+0x02546242  ; DequeueSteal
//   Inside DequeueSteal (exe+0x02546242):
//     +0x0AF: 4D 8B 86 50 05 0A 00  41 8B 88 00 7A 00 00   Registry (+0xA0550), NumQueues (+0x7A00)
//     +0x129: 4B 8B AC F8 00 5A 00 00 48 85 ED 0F 84       Queues array (+0x5A00)
//     +0x1E6: 4C 69 E7 00 01 02 00 ...                     Ring stride 0x20100, Head +0x80, Slots +0x100
//     +0x27E: B8 FF FF FF FF 49 89 86 58 05 0A 00          StealState reset (+0xA0558 = -1ULL)
#include "common.h"

#include <atomic>
#include <cstring>

namespace s2pf {
namespace {

constexpr char kWorkerLoopStealCall[] =
    "E8 ?? ?? ?? ?? "
    "31 C9 "
    "BA 00 00 00 00 "
    "84 C0 "
    "75 DF "
    "4C 89 F1 "
    "48 89 FA "
    "4D 89 F8 "
    "41 89 E9 "
    "E8 ?? ?? ?? ?? "
    "31 C9 "
    "BA 00 00 00 00 "
    "84 C0 "
    "75 C3";
constexpr size_t kCallSiteOffset = 28;

constexpr char kStealRegOffsets[] = "4D 8B 86 ?? ?? ?? 00 41 8B 88 ?? ?? 00 00";
constexpr char kStealQueueArr[] = "4B 8B AC F8 ?? ?? 00 00 48 85 ED 0F 84";
constexpr char kStealRingPeek[] =
    "4C 69 E7 ?? ?? ?? 00 "
    "49 01 EC "
    "41 8B 8C 24 ?? ?? 00 00 "
    "89 CA "
    "81 E2 FF 03 00 00 "
    "C1 E2 07 "
    "49 8B 84 14 ?? ?? 00 00 "
    "48 85 C0 0F 85";
constexpr char kStealResetState[] = "B8 FF FF FF FF 49 89 86 ?? ?? ?? 00 31 ED";

constexpr uint32_t kMaxQueues = 1024;
constexpr uint32_t kSlotMask = 0x3FFu;
constexpr size_t kSlotShift = 7;  // 128 bytes per padded ring slot

using TryStealFn = uint8_t(__fastcall*)(void* scheduler, uint8_t* localQueue, uint8_t* bOutOfWork, uint8_t bIsBg);

std::atomic<bool> g_enabled{false};
std::atomic<int32_t> g_inFlight{0};

uint8_t* g_callSite = nullptr;
int32_t g_origRel32 = 0;
uint8_t* g_stub = nullptr;
TryStealFn g_origTrySteal = nullptr;
bool g_searched = false;
bool g_hooked = false;

uint32_t g_offRegistry = 0;
uint32_t g_offStealState = 0;
uint32_t g_offQueuesArr = 0;
uint32_t g_offNumQueues = 0;
uint32_t g_ringStride = 0;
uint32_t g_offHead = 0;
uint32_t g_offSlots = 0;

std::atomic<uint64_t> g_fastEmptySkips{0};
std::atomic<uint64_t> g_delegates{0};

struct InFlightGuard {
    std::atomic<int32_t>& counter;
    explicit InFlightGuard(std::atomic<int32_t>& c) : counter(c)
    {
        counter.fetch_add(1, std::memory_order_acquire);
    }
    ~InFlightGuard()
    {
        counter.fetch_sub(1, std::memory_order_release);
    }
};

uint32_t ReadU32(const uint8_t* p)
{
    uint32_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

void ResetCounters()
{
    g_fastEmptySkips.store(0, std::memory_order_relaxed);
    g_delegates.store(0, std::memory_order_relaxed);
}

// Peeks all candidate task rings locklessly; delegates to stock DequeueSteal only if any task exists.
uint8_t EvalTryStealFast(
    void* scheduler,
    uint8_t* localQueue,
    uint8_t* bOutOfWork,
    uint8_t bIsBg,
    TryStealFn origFn)
{
    if (!g_enabled.load(std::memory_order_relaxed) || !localQueue) {
        return origFn(scheduler, localQueue, bOutOfWork, bIsBg);
    }

    const uint8_t* const reg = *reinterpret_cast<uint8_t* const*>(localQueue + g_offRegistry);
    if (!reg) {
        g_delegates.fetch_add(1, std::memory_order_relaxed);
        return origFn(scheduler, localQueue, bOutOfWork, bIsBg);
    }

    uint32_t numQueues = *reinterpret_cast<const volatile uint32_t*>(reg + g_offNumQueues);
    if (numQueues > kMaxQueues) {
        g_delegates.fetch_add(1, std::memory_order_relaxed);
        return origFn(scheduler, localQueue, bOutOfWork, bIsBg);
    }

    const uint32_t numPrios = (bIsBg != 0) ? 5u : 2u;
    for (uint32_t q = 0; q < numQueues; ++q) {
        const uint8_t* const queue =
            *reinterpret_cast<uint8_t* const volatile*>(reg + g_offQueuesArr + static_cast<size_t>(q) * sizeof(void*));
        if (queue) {
            for (uint32_t p = 0; p < numPrios; ++p) {
                const uint8_t* const ring = queue + static_cast<size_t>(p) * g_ringStride;
                bool confirmedEmpty = false;
                for (int retry = 0; retry < 4; ++retry) {
                    const uint32_t head = *reinterpret_cast<const volatile uint32_t*>(ring + g_offHead);
                    const size_t slotOff = g_offSlots + (static_cast<size_t>(head & kSlotMask) << kSlotShift);
                    const uintptr_t task = *reinterpret_cast<const volatile uintptr_t*>(ring + slotOff);
                    if (task != 0) {
                        g_delegates.fetch_add(1, std::memory_order_relaxed);
                        return origFn(scheduler, localQueue, bOutOfWork, bIsBg);
                    }
                    if (head == *reinterpret_cast<const volatile uint32_t*>(ring + g_offHead)) {
                        confirmedEmpty = true;
                        break;
                    }
                }
                if (!confirmedEmpty) {
                    g_delegates.fetch_add(1, std::memory_order_relaxed);
                    return origFn(scheduler, localQueue, bOutOfWork, bIsBg);
                }
            }
        }
        numQueues = *reinterpret_cast<const volatile uint32_t*>(reg + g_offNumQueues);
        if (numQueues > kMaxQueues) {
            g_delegates.fetch_add(1, std::memory_order_relaxed);
            return origFn(scheduler, localQueue, bOutOfWork, bIsBg);
        }
    }

    constexpr uint64_t kStealStateReset = 0x00000000FFFFFFFFull;
    std::memcpy(localQueue + g_offStealState, &kStealStateReset, sizeof(kStealStateReset));
    g_fastEmptySkips.fetch_add(1, std::memory_order_relaxed);
    return 0;
}

uint8_t __fastcall TryStealHook(void* scheduler, uint8_t* localQueue, uint8_t* bOutOfWork, uint8_t bIsBg)
{
    InFlightGuard guard(g_inFlight);
    return EvalTryStealFast(scheduler, localQueue, bOutOfWork, bIsBg, g_origTrySteal);
}

}  // namespace

bool InstallTaskStealFast()
{
    if (g_hooked) return true;
    if (g_searched) return false;
    g_searched = true;

    const GameModule& game = Game();
    uint8_t* const match = FindPattern(game.text, kWorkerLoopStealCall);
    if (!match) {
        Log("[task-steal] WorkerLoop DequeueSteal call site not found uniquely: disabled");
        return false;
    }

    uint8_t* const callSite = match + kCallSiteOffset;
    uint8_t* const origTarget = RipTarget(callSite, 1, 5);
    if (!game.text.Contains(origTarget, 0x500)) {
        Log("[task-steal] decoded DequeueSteal target out of .text range: disabled");
        return false;
    }

    const Section fnWin{origTarget, origTarget + 0x500};
    uint8_t* const regHit = FindPattern(fnWin, kStealRegOffsets);
    uint8_t* const arrHit = FindPattern(fnWin, kStealQueueArr);
    uint8_t* const ringHit = FindPattern(fnWin, kStealRingPeek);
    uint8_t* const rstHit = FindPattern(fnWin, kStealResetState);
    if (!regHit || !arrHit || !ringHit || !rstHit) {
        Log("[task-steal] DequeueSteal offset pattern mismatch: disabled");
        return false;
    }

    const uint32_t offReg = ReadU32(regHit + 3);
    const uint32_t offNumQ = ReadU32(regHit + 10);
    const uint32_t offArr = ReadU32(arrHit + 4);
    const uint32_t stride = ReadU32(ringHit + 3);
    const uint32_t offHead = ReadU32(ringHit + 14);
    const uint32_t offSlots = ReadU32(ringHit + 33);
    const uint32_t offState = ReadU32(rstHit + 8);

    if (offState != offReg + 8u ||
        offNumQ <= offArr ||
        ((offNumQ - offArr) / sizeof(void*)) != kMaxQueues ||
        stride < 0x20100u ||
        offSlots <= offHead ||
        offSlots >= 0x1000u ||
        (offSlots & 0xFFu) != 0) {
        Log("[task-steal] DequeueSteal layout invariant mismatch: disabled");
        return false;
    }

    uint8_t* const stub = static_cast<uint8_t*>(AllocNearCode(game, 64));
    if (!stub) {
        Log("[task-steal] failed to allocate near trampoline: disabled");
        return false;
    }

    const intptr_t rel64 = reinterpret_cast<intptr_t>(stub) - reinterpret_cast<intptr_t>(callSite + 5);
    if (rel64 < INT32_MIN || rel64 > INT32_MAX) {
        VirtualFree(stub, 0, MEM_RELEASE);
        Log("[task-steal] trampoline out of rel32 range: disabled");
        return false;
    }

    uint8_t stubCode[14] = {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};
    const uintptr_t hookAddr = reinterpret_cast<uintptr_t>(&TryStealHook);
    std::memcpy(stubCode + 6, &hookAddr, sizeof(hookAddr));
    std::memcpy(stub, stubCode, sizeof(stubCode));
    FlushInstructionCache(GetCurrentProcess(), stub, sizeof(stubCode));

    int32_t origRel = 0;
    std::memcpy(&origRel, callSite + 1, sizeof(origRel));
    const int32_t newRel = static_cast<int32_t>(rel64);

    g_origTrySteal = reinterpret_cast<TryStealFn>(origTarget);
    g_origRel32 = origRel;
    g_offRegistry = offReg;
    g_offStealState = offState;
    g_offQueuesArr = offArr;
    g_offNumQueues = offNumQ;
    g_ringStride = stride;
    g_offHead = offHead;
    g_offSlots = offSlots;
    g_callSite = callSite;
    g_stub = stub;
    ResetCounters();

    // Workers may already be executing WorkerLoop; update only the 4-byte rel32 atomically.
    if (!PatchBytesAtomicInAlignedQword(callSite + 1, &newRel, sizeof(newRel))) {
        VirtualFree(stub, 0, MEM_RELEASE);
        g_callSite = nullptr;
        g_stub = nullptr;
        g_origTrySteal = nullptr;
        g_origRel32 = 0;
        Log("[task-steal] failed to atomically patch WorkerLoop call site: disabled");
        return false;
    }

    g_hooked = true;
    g_enabled.store(true, std::memory_order_release);
    Log("[task-steal] hooked WorkerLoop DequeueSteal at exe+0x%zX -> exe+0x%zX "
        "(reg+0x%X queues+0x%X count+0x%X stride=0x%X)",
        static_cast<size_t>(callSite - game.base),
        static_cast<size_t>(origTarget - game.base),
        g_offRegistry, g_offQueuesArr, g_offNumQueues, g_ringStride);
    return true;
}

void TickTaskStealFast(const Config& cfg)
{
    g_enabled.store(cfg.enabled && cfg.taskStealFastEmpty, std::memory_order_relaxed);
}

void ShutdownTaskStealFast()
{
    g_enabled.store(false, std::memory_order_release);

    if (g_hooked && g_callSite) {
        PatchBytesAtomicInAlignedQword(g_callSite + 1, &g_origRel32, sizeof(g_origRel32));
        g_hooked = false;
    }
    for (int i = 0; i < 50 && g_inFlight.load(std::memory_order_acquire) > 0; ++i) {
        Sleep(1);
    }
    if (g_stub && g_inFlight.load(std::memory_order_acquire) == 0) {
        VirtualFree(g_stub, 0, MEM_RELEASE);
        g_stub = nullptr;
    }
    g_callSite = nullptr;
    g_origTrySteal = nullptr;
    g_origRel32 = 0;
    g_searched = false;

    const uint64_t skips = g_fastEmptySkips.load(std::memory_order_relaxed);
    const uint64_t delgs = g_delegates.load(std::memory_order_relaxed);
    if (skips > 0 || delgs > 0) {
        const uint64_t total = skips + delgs;
        const double pct = total ? (static_cast<double>(skips) * 100.0 / static_cast<double>(total)) : 0.0;
        Log("[task-steal] summary: fast_empty=%llu delegates=%llu (%.1f%% fast-empty)",
            static_cast<unsigned long long>(skips),
            static_cast<unsigned long long>(delgs),
            pct);
    }

    g_offRegistry = 0;
    g_offStealState = 0;
    g_offQueuesArr = 0;
    g_offNumQueues = 0;
    g_ringStride = 0;
    g_offHead = 0;
    g_offSlots = 0;
    ResetCounters();
}

#ifdef S2PF_SELFTEST
uint8_t* TaskStealFastCallSiteForTest()
{
    return g_callSite;
}

bool TaskStealFastVerifyDynamicForTest(const GameModule& game)
{
    return game.base &&
           game.text.Contains(g_callSite, 5) &&
           game.text.Contains(reinterpret_cast<const void*>(g_origTrySteal), 16) &&
           g_offRegistry == 0x0A0550u &&
           g_offStealState == 0x0A0558u &&
           g_offQueuesArr == 0x5A00u &&
           g_offNumQueues == 0x7A00u &&
           g_ringStride == 0x20100u &&
           g_offHead == 0x80u &&
           g_offSlots == 0x100u;
}

namespace {
uint64_t g_fakeStealCalls = 0;
uint8_t g_fakeStealReturn = 1;

uint8_t __fastcall FakeTrySteal(void*, uint8_t*, uint8_t*, uint8_t)
{
    ++g_fakeStealCalls;
    return g_fakeStealReturn;
}
}  // namespace

bool TaskStealFastUnitTest()
{
    auto* localQueue = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0xA1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    auto* reg = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x8000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    auto* queue0 = static_cast<uint8_t*>(VirtualAlloc(nullptr, 5u * 0x20100u, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!localQueue || !reg || !queue0) {
        if (localQueue) VirtualFree(localQueue, 0, MEM_RELEASE);
        if (reg) VirtualFree(reg, 0, MEM_RELEASE);
        if (queue0) VirtualFree(queue0, 0, MEM_RELEASE);
        return false;
    }

    const auto savedEnabled = g_enabled.load(std::memory_order_relaxed);
    const uint32_t sReg = g_offRegistry, sState = g_offStealState, sArr = g_offQueuesArr;
    const uint32_t sNumQ = g_offNumQueues, sStride = g_ringStride, sHead = g_offHead, sSlots = g_offSlots;

    auto cleanup = [&]() {
        g_enabled.store(savedEnabled, std::memory_order_relaxed);
        g_offRegistry = sReg;
        g_offStealState = sState;
        g_offQueuesArr = sArr;
        g_offNumQueues = sNumQ;
        g_ringStride = sStride;
        g_offHead = sHead;
        g_offSlots = sSlots;
        ResetCounters();
        VirtualFree(localQueue, 0, MEM_RELEASE);
        VirtualFree(reg, 0, MEM_RELEASE);
        VirtualFree(queue0, 0, MEM_RELEASE);
    };

    g_offRegistry = 0x0A0550u;
    g_offStealState = 0x0A0558u;
    g_offQueuesArr = 0x5A00u;
    g_offNumQueues = 0x7A00u;
    g_ringStride = 0x20100u;
    g_offHead = 0x80u;
    g_offSlots = 0x100u;
    g_enabled.store(true, std::memory_order_relaxed);

    std::memcpy(localQueue + g_offRegistry, &reg, sizeof(reg));
    std::memcpy(reg + g_offQueuesArr, &queue0, sizeof(queue0));
    const uint32_t oneQueue = 1;
    std::memcpy(reg + g_offNumQueues, &oneQueue, sizeof(oneQueue));
    const uint64_t seededState = 0x0000000100000002ull;
    std::memcpy(localQueue + g_offStealState, &seededState, sizeof(seededState));

    uint8_t outOfWork = 0;
    g_fakeStealCalls = 0;
    g_fakeStealReturn = 1;

    // 1. All queues empty -> fast path returns 0 without calling origFn and resets steal indices to -1.
    uint64_t afterState = 0;
    if (EvalTryStealFast(nullptr, localQueue, &outOfWork, 1, &FakeTrySteal) != 0 || g_fakeStealCalls != 0) {
        cleanup();
        return false;
    }
    std::memcpy(&afterState, localQueue + g_offStealState, sizeof(afterState));
    if (afterState != 0x00000000FFFFFFFFull) {
        cleanup();
        return false;
    }

    // 2. Non-null task in priority 3 (bg only): bIsBg=0 skips prio>=2, bIsBg=1 detects & delegates!
    const uintptr_t fakeTask = 0x12345678ull;
    std::memcpy(queue0 + 3u * g_ringStride + g_offSlots, &fakeTask, sizeof(fakeTask));
    if (EvalTryStealFast(nullptr, localQueue, &outOfWork, 0, &FakeTrySteal) != 0 || g_fakeStealCalls != 0) {
        cleanup();
        return false;
    }
    if (EvalTryStealFast(nullptr, localQueue, &outOfWork, 1, &FakeTrySteal) != 1 || g_fakeStealCalls != 1) {
        cleanup();
        return false;
    }

    // 3. Disabled -> delegates unconditionally even when empty.
    std::memset(queue0 + 3u * g_ringStride + g_offSlots, 0, sizeof(fakeTask));
    g_enabled.store(false, std::memory_order_relaxed);
    if (EvalTryStealFast(nullptr, localQueue, &outOfWork, 1, &FakeTrySteal) != 1 || g_fakeStealCalls != 2) {
        cleanup();
        return false;
    }

    cleanup();
    return true;
}
#endif

}  // namespace s2pf

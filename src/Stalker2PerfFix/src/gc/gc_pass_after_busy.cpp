// GcPassAfterBusy ([gc-defer], GC.GcDeferMaxSeconds):
// Defers non-forced periodic garbage collection off busy/stutter frames by setting UE5's built-in
// UEngine::bShouldDelayGarbageCollect flag (+0x0ED5, which auto-resets after skipping the frame's GC)
// until a calmer frame arrives, bounded by a configurable max deferral window and low-memory guard.
//
// Verified disassembly in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
//   Call site inside UWorld::Tick:
//     exe+0x02581C09: 48 8B 0D D0 C9 CD 07     mov rcx, qword ptr [data+0xA25E5E0] ; GEngine
//     exe+0x02581C10: E8 57 BD 10 FE           call exe+0x0068D96C                 ; UEngine::ConditionalCollectGarbage
//     exe+0x02581C15: 41 8A 84 24 3D 01 00 00  mov al, byte ptr [r12+13Dh]
//     exe+0x02581C1D: A8 08 0F 85              test al, 8; jnz ...
//   Inside UEngine::ConditionalCollectGarbage (exe+0x0068D96C):
//     exe+0x0068D9B8: 8A 86 D4 0E 00 00 84 C0 0F 85               bFullPurgeTriggered (+0x0ED4)
//     exe+0x0068DA3F: 48 8B 06 48 89 F1 31 D2 FF 90 A0 03 00 00
//                     80 BE D5 0E 00 00 00 0F 85                  bShouldDelayGarbageCollect (+0x0ED5)
//     exe+0x0068DA81: F3 0F 10 8E D0 0E 00 00 0F 2E C8 77         TimeSinceLastPendingKillPurge (+0x0ED0)
//   L"gc.TimeBetweenPurgingPendingKillObjects" @ exe+0x095B5A28 -> reg exe+0x03B8212F -> data+0x09ED3F18 (60.0f)
#include "common.h"

#include <atomic>
#include <cstring>

namespace s2pf {
namespace {

constexpr wchar_t kGcIntervalName[] = L"gc.TimeBetweenPurgingPendingKillObjects";

constexpr char kCondGcCall[] =
    "48 8B 0D ?? ?? ?? ?? "
    "E8 ?? ?? ?? ?? "
    "41 8A 84 24 3D 01 00 00 "
    "A8 08 0F 85";
constexpr size_t kCallOffset = 7;

constexpr char kFullPurgeCheck[] = "8A 86 ?? ?? 00 00 84 C0 0F 85";
constexpr char kDelayFlagCheck[] =
    "48 8B 06 48 89 F1 31 D2 FF 90 ?? ?? 00 00 "
    "80 BE ?? ?? 00 00 00 0F 85";
constexpr char kTimeSinceLoad[] = "F3 0F 10 8E ?? ?? 00 00 0F 2E C8 77";

constexpr char kRegCvarRef[] =
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 05 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "E8 ?? ?? ?? ??";

using CondGcFn = void(__fastcall*)(void* engine);

std::atomic<bool> g_enabled{false};
std::atomic<bool> g_lowMemory{false};
std::atomic<uint64_t> g_maxDeferMs{15000};

uint8_t* g_callSite = nullptr;
uint8_t g_origBytes[5]{};
uint8_t* g_stub = nullptr;
CondGcFn g_origCondGc = nullptr;
bool g_searched = false;
bool g_hooked = false;

uint32_t g_offTimeSince = 0;
uint32_t g_offFullPurge = 0;
uint32_t g_offShouldDelay = 0;
const volatile float* g_gcIntervalPtr = nullptr;

uint64_t g_qpcFreq = 0;
uint64_t g_prevQpc = 0;
uint64_t g_emaUs = 0;
uint32_t g_calmStreak = 0;
uint64_t g_deferStartMs = 0;

uint64_t g_deferredPasses = 0;
uint64_t g_deferredFrames = 0;
uint64_t g_capReleases = 0;

uint64_t QpcToUs(uint64_t ticks)
{
    if (!g_qpcFreq) return 0;
    return ticks / g_qpcFreq * 1000000ull + (ticks % g_qpcFreq) * 1000000ull / g_qpcFreq;
}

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

uint32_t ReadU32(const uint8_t* p)
{
    uint32_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

// Evaluates whether GC should be deferred this frame; separated so selftest can verify all branches cleanly.
bool EvaluateDeferGc(
    uint8_t* engine,
    uint64_t nowMs,
    uint64_t dtUs,
    bool enabled,
    bool lowMemory,
    uint64_t maxDeferMs)
{
    if (dtUs > 0) {
        uint64_t clamped = dtUs;
        if (clamped < 5000ull) clamped = 5000ull;
        if (clamped > 120000ull) clamped = 120000ull;

        if (g_emaUs == 0) {
            g_emaUs = clamped;
        } else {
            g_emaUs = (g_emaUs * 15ull + clamped) / 16ull;
        }

        const bool isSpike = (g_emaUs > 0 && dtUs > (g_emaUs * 118ull) / 100ull) || (dtUs >= 100000ull);
        if (isSpike) {
            g_calmStreak = 0;
        } else if (g_calmStreak < 100) {
            ++g_calmStreak;
        }
    }

    if (!enabled || maxDeferMs == 0 || lowMemory || !engine || !g_gcIntervalPtr ||
        g_offTimeSince == 0 || g_offFullPurge == 0 || g_offShouldDelay == 0) {
        return false;
    }

    const uint8_t fullPurge = *(engine + g_offFullPurge);
    const uint8_t alreadyDelayed = *(engine + g_offShouldDelay);
    if (fullPurge != 0 || alreadyDelayed != 0) {
        return false;
    }

    float timeSince = 0.0f;
    std::memcpy(&timeSince, engine + g_offTimeSince, sizeof(timeSince));
    const float interval = *g_gcIntervalPtr;
    if (interval <= 0.0f || timeSince + 0.25f < interval) {
        g_deferStartMs = 0;
        return false;
    }

    const bool isSpikeNow = (g_emaUs > 0 && dtUs > (g_emaUs * 118ull) / 100ull) || (dtUs >= 100000ull);
    const bool frameBusy = isSpikeNow || g_calmStreak < 3;
    if (!frameBusy) {
        g_deferStartMs = 0;
        return false;
    }

    if (g_deferStartMs == 0) {
        g_deferStartMs = nowMs;
        ++g_deferredPasses;
    }
    if ((nowMs - g_deferStartMs) < maxDeferMs) {
        *(engine + g_offShouldDelay) = 1;
        ++g_deferredFrames;
        return true;
    }

    g_deferStartMs = 0;
    ++g_capReleases;
    return false;
}

void __fastcall CondGcHook(void* engine)
{
    LARGE_INTEGER nowQpc{};
    QueryPerformanceCounter(&nowQpc);
    const uint64_t nowTicks = static_cast<uint64_t>(nowQpc.QuadPart);
    const uint64_t dtUs = (g_prevQpc && nowTicks >= g_prevQpc) ? QpcToUs(nowTicks - g_prevQpc) : 0;
    g_prevQpc = nowTicks;
    const uint64_t nowMs = QpcToUs(nowTicks) / 1000ull;

    EvaluateDeferGc(
        static_cast<uint8_t*>(engine),
        nowMs,
        dtUs,
        g_enabled.load(std::memory_order_relaxed),
        g_lowMemory.load(std::memory_order_relaxed),
        g_maxDeferMs.load(std::memory_order_relaxed));

    g_origCondGc(engine);

    if (engine && g_offTimeSince != 0) {
        float timeSinceAfter = 0.0f;
        std::memcpy(&timeSinceAfter, static_cast<const uint8_t*>(engine) + g_offTimeSince, sizeof(timeSinceAfter));
        if (timeSinceAfter < 1.0f) {
            g_deferStartMs = 0;
        }
    }
}

void ResetTimingState()
{
    g_prevQpc = 0;
    g_emaUs = 0;
    g_calmStreak = 0;
    g_deferStartMs = 0;
    g_deferredPasses = 0;
    g_deferredFrames = 0;
    g_capReleases = 0;
}

}  // namespace

bool InstallGcPassAfterBusy()
{
    if (g_hooked) return true;
    if (g_searched) return false;
    g_searched = true;

    LARGE_INTEGER f{};
    QueryPerformanceFrequency(&f);
    g_qpcFreq = static_cast<uint64_t>(f.QuadPart);

    const GameModule& game = Game();
    uint8_t* const match = FindPattern(game.text, kCondGcCall);
    if (!match) {
        Log("[gc-defer] UEngine::ConditionalCollectGarbage call site not found uniquely: disabled");
        return false;
    }

    uint8_t* const gEngineSlot = RipTarget(match, 3, 7);
    uint8_t* const callSite = match + kCallOffset;
    uint8_t* const origCondGc = RipTarget(callSite, 1, 5);
    if (!game.data.Contains(gEngineSlot, sizeof(void*)) || !game.text.Contains(origCondGc, 0x200)) {
        Log("[gc-defer] decoded GEngine slot or target out of range: disabled");
        return false;
    }

    const Section condGcWindow{origCondGc, origCondGc + 0x200};
    uint8_t* const fullHit = FindPattern(condGcWindow, kFullPurgeCheck);
    uint8_t* const delayHit = FindPattern(condGcWindow, kDelayFlagCheck);
    uint8_t* const timeHit = FindPattern(condGcWindow, kTimeSinceLoad);
    if (!fullHit || !delayHit || !timeHit) {
        Log("[gc-defer] UEngine GC field pattern not found uniquely inside ConditionalCollectGarbage: disabled");
        return false;
    }

    const uint32_t offFull = ReadU32(fullHit + 2);
    const uint32_t offDelay = ReadU32(delayHit + 16);
    const uint32_t offTime = ReadU32(timeHit + 4);
    if (offTime < 0x100u || offTime >= 0x4000u || offFull != offTime + 4u || offDelay != offTime + 5u) {
        Log("[gc-defer] UEngine GC offset invariant mismatch (0x%X/0x%X/0x%X): disabled",
            offTime, offFull, offDelay);
        return false;
    }

    const uint8_t* const cvarNamePtr = FindUniqueUtf16(game.rdata, kGcIntervalName, sizeof(kGcIntervalName));
    if (!cvarNamePtr) {
        Log("[gc-defer] gc.TimeBetweenPurgingPendingKillObjects name not found uniquely: disabled");
        return false;
    }
    const auto regHits = FindRipRefs(game.text, kRegCvarRef, 3, 7, cvarNamePtr, 8);
    if (regHits.size() != 1) {
        Log("[gc-defer] gc.TimeBetweenPurgingPendingKillObjects reg matched %zu times: disabled", regHits.size());
        return false;
    }
    uint8_t* const intervalAddr = RipTarget(regHits[0] + 7, 3, 7);
    if ((reinterpret_cast<uintptr_t>(intervalAddr) & 3u) != 0 || !game.data.Contains(intervalAddr, sizeof(float))) {
        Log("[gc-defer] GC interval variable out of .data range: disabled");
        return false;
    }

    uint8_t* const stub = static_cast<uint8_t*>(AllocNearCode(game, 64));
    if (!stub) {
        Log("[gc-defer] failed to allocate near trampoline: disabled");
        return false;
    }

    const intptr_t rel64 = reinterpret_cast<intptr_t>(stub) - reinterpret_cast<intptr_t>(callSite + 5);
    if (rel64 < INT32_MIN || rel64 > INT32_MAX) {
        VirtualFree(stub, 0, MEM_RELEASE);
        Log("[gc-defer] trampoline out of rel32 range: disabled");
        return false;
    }

    uint8_t stubCode[14] = {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};
    const uintptr_t hookAddr = reinterpret_cast<uintptr_t>(&CondGcHook);
    std::memcpy(stubCode + 6, &hookAddr, sizeof(hookAddr));
    std::memcpy(stub, stubCode, sizeof(stubCode));
    FlushInstructionCache(GetCurrentProcess(), stub, sizeof(stubCode));

    std::memcpy(g_origBytes, callSite, 5);
    uint8_t patch[5] = {0xE8};
    const int32_t rel32 = static_cast<int32_t>(rel64);
    std::memcpy(patch + 1, &rel32, sizeof(rel32));

    g_origCondGc = reinterpret_cast<CondGcFn>(origCondGc);
    g_offTimeSince = offTime;
    g_offFullPurge = offFull;
    g_offShouldDelay = offDelay;
    g_gcIntervalPtr = reinterpret_cast<const volatile float*>(intervalAddr);
    g_callSite = callSite;
    g_stub = stub;
    ResetTimingState();

    if (!PatchBytes(callSite, patch, sizeof(patch))) {
        VirtualFree(stub, 0, MEM_RELEASE);
        g_callSite = nullptr;
        g_stub = nullptr;
        g_origCondGc = nullptr;
        g_offTimeSince = 0;
        g_offFullPurge = 0;
        g_offShouldDelay = 0;
        g_gcIntervalPtr = nullptr;
        Log("[gc-defer] failed to patch ConditionalCollectGarbage call site: disabled");
        return false;
    }

    g_hooked = true;
    g_enabled.store(true, std::memory_order_release);
    Log("[gc-defer] hooked UEngine::ConditionalCollectGarbage at exe+0x%zX -> exe+0x%zX "
        "(offsets +0x%X/+0x%X/+0x%X, interval data+0x%zX)",
        static_cast<size_t>(callSite - game.base),
        static_cast<size_t>(origCondGc - game.base),
        g_offTimeSince, g_offFullPurge, g_offShouldDelay,
        static_cast<size_t>(intervalAddr - game.base));
    return true;
}

void TickGcPassAfterBusy(const Config& cfg)
{
    g_enabled.store(cfg.enabled && cfg.gcDeferMaxSeconds > 0, std::memory_order_relaxed);
    g_maxDeferMs.store(static_cast<uint64_t>(cfg.gcDeferMaxSeconds) * 1000ull, std::memory_order_relaxed);

    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        const bool low = (ms.dwMemoryLoad >= 88u) || (ms.ullAvailPhys < 1536ull * 1024ull * 1024ull);
        g_lowMemory.store(low, std::memory_order_relaxed);
    }
}

void ShutdownGcPassAfterBusy()
{
    g_enabled.store(false, std::memory_order_release);

    if (g_hooked && g_callSite) {
        PatchBytes(g_callSite, g_origBytes, sizeof(g_origBytes));
        g_hooked = false;
    }
    if (g_stub) {
        VirtualFree(g_stub, 0, MEM_RELEASE);
        g_stub = nullptr;
    }
    g_callSite = nullptr;
    g_origCondGc = nullptr;
    g_searched = false;

    if (g_deferredPasses > 0 || g_deferredFrames > 0) {
        Log("[gc-defer] summary: %llu GC passes deferred (%llu frame skips, %llu cap releases)",
            static_cast<unsigned long long>(g_deferredPasses),
            static_cast<unsigned long long>(g_deferredFrames),
            static_cast<unsigned long long>(g_capReleases));
    }

    g_offTimeSince = 0;
    g_offFullPurge = 0;
    g_offShouldDelay = 0;
    g_gcIntervalPtr = nullptr;
    ResetTimingState();
}

#ifdef S2PF_SELFTEST
uint8_t* GcPassAfterBusyCallSiteForTest()
{
    return g_callSite;
}

void GcPassAfterBusyOffsetsForTest(
    uint32_t& offTime, uint32_t& offFull, uint32_t& offDelay, const volatile float*& intervalPtr)
{
    offTime = g_offTimeSince;
    offFull = g_offFullPurge;
    offDelay = g_offShouldDelay;
    intervalPtr = g_gcIntervalPtr;
}

bool GcPassAfterBusyUnitTest()
{
    uint8_t fakeEngine[0x1000]{};
    volatile float fakeInterval = 60.0f;

    const uint32_t savedTime = g_offTimeSince;
    const uint32_t savedFull = g_offFullPurge;
    const uint32_t savedDelay = g_offShouldDelay;
    const volatile float* savedInterval = g_gcIntervalPtr;

    auto cleanup = [&]() {
        g_offTimeSince = savedTime;
        g_offFullPurge = savedFull;
        g_offShouldDelay = savedDelay;
        g_gcIntervalPtr = savedInterval;
        ResetTimingState();
    };

    g_offTimeSince = 0x0ED0u;
    g_offFullPurge = 0x0ED4u;
    g_offShouldDelay = 0x0ED5u;
    g_gcIntervalPtr = &fakeInterval;
    ResetTimingState();

    auto setTimeSince = [&](float v) { std::memcpy(fakeEngine + g_offTimeSince, &v, sizeof(v)); };

    // Seed baseline EMA at 20 ms over 4 calm frames before GC is due.
    setTimeSince(50.0f);
    for (uint64_t t = 100; t <= 160; t += 20) {
        if (EvaluateDeferGc(fakeEngine, t, 20000, true, false, 15000)) {
            cleanup();
            return false;
        }
    }

    // GC becomes due during a 45 ms busy frame -> must defer (sets bShouldDelay=1).
    setTimeSince(60.0f);
    if (!EvaluateDeferGc(fakeEngine, 1000, 45000, true, false, 15000) || fakeEngine[0x0ED5u] != 1) {
        cleanup();
        return false;
    }
    fakeEngine[0x0ED5u] = 0;

    // 3 consecutive calm 20 ms frames -> must release GC without deferring.
    if (!EvaluateDeferGc(fakeEngine, 1020, 20000, true, false, 15000)) { cleanup(); return false; }
    fakeEngine[0x0ED5u] = 0;
    if (!EvaluateDeferGc(fakeEngine, 1040, 20000, true, false, 15000)) { cleanup(); return false; }
    fakeEngine[0x0ED5u] = 0;
    if (EvaluateDeferGc(fakeEngine, 1060, 20000, true, false, 15000) || fakeEngine[0x0ED5u] != 0) {
        cleanup();
        return false;
    }

    // Full purge triggered -> never defer even on 60 ms spike.
    fakeEngine[0x0ED4u] = 1;
    if (EvaluateDeferGc(fakeEngine, 2000, 60000, true, false, 15000) || fakeEngine[0x0ED5u] != 0) {
        cleanup();
        return false;
    }
    fakeEngine[0x0ED4u] = 0;

    // Low memory -> never defer.
    if (EvaluateDeferGc(fakeEngine, 2060, 60000, true, true, 15000) || fakeEngine[0x0ED5u] != 0) {
        cleanup();
        return false;
    }

    // Max defer cap exceeded -> release GC on busy frame after deadline.
    if (!EvaluateDeferGc(fakeEngine, 3000, 60000, true, false, 5000) || fakeEngine[0x0ED5u] != 1) {
        cleanup();
        return false;
    }
    fakeEngine[0x0ED5u] = 0;
    if (EvaluateDeferGc(fakeEngine, 8500, 60000, true, false, 5000) || fakeEngine[0x0ED5u] != 0) {
        cleanup();
        return false;
    }

    cleanup();
    return true;
}
#endif

}  // namespace s2pf

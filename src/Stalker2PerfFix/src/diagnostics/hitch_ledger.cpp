// HitchLedger ([hitch], Diagnostics.HitchLedger & Diagnostics.HitchLedgerMs):
// Records slow GameThread frames (>= HitchLedgerMs) into Stalker2PerfFix-hitches.csv
// split into world_tick_ms (inside UWorld::Tick) vs outside_ms (rest of UGameEngine::Tick / Slate / render sync / sleep).
// Zero locks and zero file I/O on the GameThread: records go into a lock-free SPSC ring drained on the monitor thread.
//
// Verified disassembly in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
//   Inside UGameEngine::Tick (exe+0x068611A):
//     exe+0x06863B2: 84 DB                    test bl, bl
//     exe+0x06863B4: 75 14                    jne exe+0x06863CA
//     exe+0x06863B6: 49 8B 8D C0 02 00 00     mov rcx, qword ptr [r13+2C0h]
//     exe+0x06863BD: BA 02 00 00 00           mov edx, 2
//     exe+0x06863C2: 0F 28 D6                 movaps xmm2, xmm6
//     exe+0x06863C5: E8 C4 AC EF 01           call exe+0x258108E      ; UWorld::Tick(this, LEVELTICK_All, DeltaSeconds)
//     exe+0x06863CA: 80 3D BF B3 94 09 00     cmp byte ptr [exe+0x9FD1790], 0
#include "common.h"

#include <atomic>
#include <cstdio>
#include <cstring>

namespace s2pf {
namespace {

constexpr char kWorldTickCall[] =
    "84 DB "
    "75 14 "
    "49 8B 8D ?? ?? 00 00 "
    "BA 02 00 00 00 "
    "0F 28 D6 "
    "E8 ?? ?? ?? ?? "
    "80 3D ?? ?? ?? ?? 00";
constexpr size_t kCallOffset = 19;
constexpr size_t kLoadingCmpOffset = 24;

using WorldTickFn = void(__fastcall*)(void* world, int tickType, float deltaSeconds);

struct HitchRecord {
    uint64_t timeMs = 0;
    uint64_t frame = 0;
    uint64_t totalUs = 0;
    uint64_t worldUs = 0;
    uint64_t outsideUs = 0;
    uint8_t loading = 0;
};

constexpr size_t kRingSize = 256;
HitchRecord g_ring[kRingSize]{};
std::atomic<uint32_t> g_head{0};
std::atomic<uint32_t> g_tail{0};

std::atomic<bool> g_enabled{false};
std::atomic<uint64_t> g_thresholdUs{100000};

uint8_t* g_callSite = nullptr;
uint8_t g_origBytes[5]{};
uint8_t* g_stub = nullptr;
WorldTickFn g_origWorldTick = nullptr;
volatile uint8_t* g_loadingFlag = nullptr;
bool g_searched = false;
bool g_hooked = false;

uint64_t g_qpcFreq = 0;
uint64_t g_startQpc = 0;
uint64_t g_prevExitQpc = 0;
uint64_t g_frameCounter = 0;

HANDLE g_csvFile = INVALID_HANDLE_VALUE;
uint64_t g_totalHitches = 0;
uint64_t g_worldHeavy = 0;
uint64_t g_outsideHeavy = 0;
uint64_t g_maxTotalUs = 0;

uint64_t QpcToUs(uint64_t ticks)
{
    if (!g_qpcFreq) return 0;
    return ticks / g_qpcFreq * 1000000ull + (ticks % g_qpcFreq) * 1000000ull / g_qpcFreq;
}

void PushRecord(uint64_t timeMs, uint64_t frame, uint64_t totalUs, uint64_t worldUs, uint64_t outsideUs, uint8_t loading)
{
    const uint32_t h = g_head.load(std::memory_order_relaxed);
    const uint32_t next = (h + 1) & (kRingSize - 1);
    if (next == g_tail.load(std::memory_order_acquire)) return;  // drop on overflow instead of blocking GameThread

    g_ring[h] = HitchRecord{timeMs, frame, totalUs, worldUs, outsideUs, loading};
    g_head.store(next, std::memory_order_release);
}

void __fastcall WorldTickHook(void* world, int tickType, float deltaSeconds)
{
    LARGE_INTEGER tEnter{};
    QueryPerformanceCounter(&tEnter);

    g_origWorldTick(world, tickType, deltaSeconds);

    LARGE_INTEGER tExit{};
    QueryPerformanceCounter(&tExit);

    const uint64_t enter = static_cast<uint64_t>(tEnter.QuadPart);
    const uint64_t exit = static_cast<uint64_t>(tExit.QuadPart);
    const uint64_t frame = ++g_frameCounter;

    const uint64_t worldUs = exit >= enter ? QpcToUs(exit - enter) : 0;
    const uint64_t outsideUs = (g_prevExitQpc && enter >= g_prevExitQpc) ? QpcToUs(enter - g_prevExitQpc) : 0;
    g_prevExitQpc = exit;

    const uint64_t totalUs = worldUs + outsideUs;
    if (g_enabled.load(std::memory_order_relaxed) && totalUs >= g_thresholdUs.load(std::memory_order_relaxed)) {
        const uint64_t timeMs = g_startQpc && exit >= g_startQpc ? QpcToUs(exit - g_startQpc) / 1000ull : 0;
        const uint8_t loading = g_loadingFlag ? *g_loadingFlag : 0;
        PushRecord(timeMs, frame, totalUs, worldUs, outsideUs, loading);
    }
}

void EnsureCsvOpen()
{
    if (g_csvFile != INVALID_HANDLE_VALUE) return;
    const std::wstring& dir = LogDirectory();
    if (dir.empty()) return;

    const std::wstring path = dir + L"\\Stalker2PerfFix-hitches.csv";
    g_csvFile = CreateFileW(
        path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (g_csvFile != INVALID_HANDLE_VALUE) {
        constexpr char hdr[] = "time_ms,frame,total_ms,world_tick_ms,outside_ms,loading\r\n";
        DWORD written = 0;
        WriteFile(g_csvFile, hdr, static_cast<DWORD>(sizeof(hdr) - 1), &written, nullptr);
    }
}

void DrainRing()
{
    uint32_t t = g_tail.load(std::memory_order_relaxed);
    const uint32_t h = g_head.load(std::memory_order_acquire);
    if (t == h) return;

    EnsureCsvOpen();

    char buf[256];
    while (t != h) {
        const HitchRecord& r = g_ring[t];
        ++g_totalHitches;
        if (r.worldUs >= r.outsideUs) ++g_worldHeavy;
        else ++g_outsideHeavy;
        if (r.totalUs > g_maxTotalUs) g_maxTotalUs = r.totalUs;

        if (g_csvFile != INVALID_HANDLE_VALUE) {
            const int len = std::snprintf(
                buf, sizeof(buf), "%llu,%llu,%.2f,%.2f,%.2f,%u\r\n",
                static_cast<unsigned long long>(r.timeMs),
                static_cast<unsigned long long>(r.frame),
                static_cast<double>(r.totalUs) / 1000.0,
                static_cast<double>(r.worldUs) / 1000.0,
                static_cast<double>(r.outsideUs) / 1000.0,
                static_cast<unsigned>(r.loading));
            if (len > 0) {
                DWORD written = 0;
                WriteFile(g_csvFile, buf, static_cast<DWORD>(len), &written, nullptr);
            }
        }
        t = (t + 1) & (kRingSize - 1);
    }
    g_tail.store(t, std::memory_order_release);
    if (g_csvFile != INVALID_HANDLE_VALUE) FlushFileBuffers(g_csvFile);
}

}  // namespace

bool InstallHitchLedger()
{
    if (g_hooked) return true;
    if (g_searched) return false;
    g_searched = true;

    LARGE_INTEGER f{}, now{};
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&now);
    g_qpcFreq = static_cast<uint64_t>(f.QuadPart);
    g_startQpc = static_cast<uint64_t>(now.QuadPart);

    const GameModule& game = Game();
    uint8_t* const match = FindPattern(game.text, kWorldTickCall);
    if (!match) {
        Log("[hitch] UWorld::Tick call site pattern not found uniquely: HitchLedger disabled");
        return false;
    }

    uint8_t* const callSite = match + kCallOffset;
    uint8_t* const origTarget = RipTarget(callSite, 1, 5);
    uint8_t* const loadingFlag = RipTarget(match + kLoadingCmpOffset, 2, 7);
    if (!game.text.Contains(origTarget, 16) || !game.data.Contains(loadingFlag, 1)) {
        Log("[hitch] decoded UWorld::Tick or loading flag out of range: HitchLedger disabled");
        return false;
    }

    uint8_t* const stub = static_cast<uint8_t*>(AllocNearCode(game, 64));
    if (!stub) {
        Log("[hitch] failed to allocate near trampoline: HitchLedger disabled");
        return false;
    }

    const intptr_t rel64 = reinterpret_cast<intptr_t>(stub) - reinterpret_cast<intptr_t>(callSite + 5);
    if (rel64 < INT32_MIN || rel64 > INT32_MAX) {
        VirtualFree(stub, 0, MEM_RELEASE);
        Log("[hitch] trampoline out of rel32 range: HitchLedger disabled");
        return false;
    }

    // Trampoline: ff 25 00 00 00 00 <abs64 &WorldTickHook>
    uint8_t stubCode[14] = {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};
    const uintptr_t hookAddr = reinterpret_cast<uintptr_t>(&WorldTickHook);
    std::memcpy(stubCode + 6, &hookAddr, sizeof(hookAddr));
    std::memcpy(stub, stubCode, sizeof(stubCode));
    FlushInstructionCache(GetCurrentProcess(), stub, sizeof(stubCode));

    std::memcpy(g_origBytes, callSite, 5);
    uint8_t patch[5] = {0xE8};
    const int32_t rel32 = static_cast<int32_t>(rel64);
    std::memcpy(patch + 1, &rel32, sizeof(rel32));

    g_origWorldTick = reinterpret_cast<WorldTickFn>(origTarget);
    g_loadingFlag = loadingFlag;
    g_callSite = callSite;
    g_stub = stub;

    if (!PatchBytes(callSite, patch, sizeof(patch))) {
        VirtualFree(stub, 0, MEM_RELEASE);
        g_callSite = nullptr;
        g_stub = nullptr;
        Log("[hitch] failed to patch UWorld::Tick call site: HitchLedger disabled");
        return false;
    }

    g_hooked = true;
    g_enabled.store(true, std::memory_order_release);
    Log("[hitch] hooked UWorld::Tick at exe+0x%zX -> near stub exe+0x%zX (loading flag data+0x%zX)",
        static_cast<size_t>(callSite - game.base),
        static_cast<size_t>(origTarget - game.base),
        static_cast<size_t>(loadingFlag - game.base));
    return true;
}

void TickHitchLedger(const Config& cfg)
{
    g_enabled.store(cfg.enabled && cfg.hitchLedger, std::memory_order_relaxed);
    g_thresholdUs.store(static_cast<uint64_t>(cfg.hitchLedgerMs) * 1000ull, std::memory_order_relaxed);
    DrainRing();
}

void ShutdownHitchLedger()
{
    g_enabled.store(false, std::memory_order_release);
    DrainRing();

    if (g_hooked && g_callSite) {
        PatchBytes(g_callSite, g_origBytes, sizeof(g_origBytes));
        g_hooked = false;
    }
    if (g_stub) {
        VirtualFree(g_stub, 0, MEM_RELEASE);
        g_stub = nullptr;
    }
    g_callSite = nullptr;
    g_searched = false;

    if (g_csvFile != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(g_csvFile);
        CloseHandle(g_csvFile);
        g_csvFile = INVALID_HANDLE_VALUE;
    }

    if (g_totalHitches > 0) {
        Log("[hitch] summary: %llu hitches (world-heavy=%llu, outside-heavy=%llu, max=%.1f ms)",
            static_cast<unsigned long long>(g_totalHitches),
            static_cast<unsigned long long>(g_worldHeavy),
            static_cast<unsigned long long>(g_outsideHeavy),
            static_cast<double>(g_maxTotalUs) / 1000.0);
    }

    g_totalHitches = 0;
    g_worldHeavy = 0;
    g_outsideHeavy = 0;
    g_maxTotalUs = 0;
    g_prevExitQpc = 0;
    g_frameCounter = 0;
}

#ifdef S2PF_SELFTEST
uint8_t* HitchLedgerCallSiteForTest()
{
    return g_callSite;
}

bool HitchLedgerRecordForTest(uint64_t totalUs, uint64_t worldUs, uint64_t outsideUs, bool loading)
{
    const uint32_t before = g_head.load(std::memory_order_relaxed);
    PushRecord(100, 1, totalUs, worldUs, outsideUs, loading ? 1 : 0);
    const uint32_t after = g_head.load(std::memory_order_relaxed);
    if (before == after) return false;
    DrainRing();
    return g_totalHitches >= 1;
}
#endif

}  // namespace s2pf

// TransientHeapKeepMB ([transient-keep], VRAM.TransientHeapKeepMB):
// Keeps recently unused RHI transient heaps (typically 128 MB+) alive past UE5's 16-frame
// GarbageCollect latency ONLY while DXGI reports sufficient local VRAM headroom.
// Zero static dxgi.lib dependency: resolves already-loaded System32\dxgi.dll dynamically so the
// ASI edition stays KERNEL32.dll-only and never interferes with OptiScaler's dxgi.dll proxy.
//
// Verified in Stalker2-Win64-Shipping.exe (Steam 2.1.5, 0x8BC4E2C8 / 0x0B93C000):
//   FRHITransientHeapCache::GarbageCollect @ exe+0x007F2EB8
//   vtable slots in .rdata: 0x082FB858, 0x0832D5A8, 0x0833A7F8
//   offsets decoded dynamically: CS=+0x70, Latency=+0x1C, FreeList=+0xA8, FreeNum=+0xB0,
//                                Cycle=+0xB8, Heap::Size=+0x28, Heap::LastUsedCycle=+0x70.
#include "common.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <vector>

namespace s2pf {
namespace {

constexpr uint64_t kMiB = 1024ull * 1024ull;
constexpr uint64_t kGiB = 1024ull * kMiB;
constexpr uint64_t kVramYieldMarginBytes = 512ull * kMiB;
constexpr uint64_t kVramActivateMarginBytes = 768ull * kMiB;  // 256 MiB hysteresis band
constexpr uint64_t kMaxSaneHeapBytes = 2ull * kGiB;
constexpr int32_t kMaxSaneFreeHeaps = 4096;
constexpr ULONGLONG kDxgiPollIntervalMs = 2000;

constexpr char kGarbageCollectEntry[] =
    "41 57 41 56 56 57 55 53 48 83 EC ?? 48 89 CE "
    "48 8B 05 ?? ?? ?? ?? 48 31 E0 48 89 44 24 ?? "
    "48 8D 79 ?? 48 89 F9 FF 15 ?? ?? ?? ?? "
    "8B 86 ?? ?? 00 00 85 C0 7E ?? "
    "48 8D 9E ?? ?? 00 00 31 ED "
    "48 8B 8E ?? ?? 00 00 48 63 D5 4C 8B 04 D1 4C 89 44 24 ?? "
    "44 8B 4E ?? 4D 03 48 ?? 4C 3B 8E ?? ?? 00 00 0F 86";

constexpr char kHeapSizeAdd[] =
    "4D 8D 51 ?? 49 03 12 49 C7 81 ?? 00 00 00 00 00 00 00";

constexpr char kCycleIncLeave[] =
    "48 FF 86 ?? ?? 00 00 48 89 F9 FF 15 ?? ?? ?? ??";

using GarbageCollectFn = void(__fastcall*)(void* self);

uint8_t* g_gcEntry = nullptr;
GarbageCollectFn g_origGc = nullptr;
std::vector<void**> g_vtableSlots;

uint32_t g_offCs = 0;
uint32_t g_offLatency = 0;
uint32_t g_offFreeData = 0;
uint32_t g_offFreeNum = 0;
uint32_t g_offCycle = 0;
uint32_t g_offHeapSize = 0;
uint32_t g_offLastUsed = 0;

bool g_searched = false;
bool g_installed = false;

std::atomic<uint64_t> g_effectiveKeepBytes{0};
std::atomic<uint64_t> g_keptHeapFrames{0};
std::atomic<uint64_t> g_vramYields{0};

bool g_currentlyActive = false;
bool g_loggedYieldState = false;
bool g_lastYielded = false;
int g_lastConfiguredMB = 0;
ULONGLONG g_lastDxgiPollMs = 0;

uint32_t ReadU32(const uint8_t* p)
{
    uint32_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

uint64_t ReadU64(const uint8_t* p)
{
    uint64_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

void WriteU64(uint8_t* p, uint64_t v)
{
    std::memcpy(p, &v, sizeof(v));
}

bool CheckOffsetsSane()
{
    return g_offCs > g_offLatency &&
           g_offHeapSize > 0 && g_offHeapSize < g_offLastUsed &&
           g_offFreeData > 0 &&
           g_offFreeNum == g_offFreeData + 8 &&
           g_offCycle == g_offFreeNum + 8;
}

void KeepExpiringHeaps(uint8_t* self, uint64_t keepBytes)
{
    auto* const cs = reinterpret_cast<CRITICAL_SECTION*>(self + g_offCs);
    EnterCriticalSection(cs);

    const uint32_t latency = ReadU32(self + g_offLatency);
    const uint64_t cycle = ReadU64(self + g_offCycle);
    uint8_t* const* const freeData = *reinterpret_cast<uint8_t* const* const*>(self + g_offFreeData);
    const int32_t freeNum = static_cast<int32_t>(ReadU32(self + g_offFreeNum));

    if (latency > 0 && cycle >= latency && freeData && freeNum > 0 && freeNum <= kMaxSaneFreeHeaps) {
        uint64_t keptBytes = 0;
        const uint64_t keepTargetLastUsed = cycle - latency + 1;
        // Walk from the end of the free list so the most recently used expiring heaps are kept first.
        for (int32_t i = freeNum - 1; i >= 0; --i) {
            uint8_t* const heap = freeData[i];
            if (!heap) continue;

            const uint64_t heapSize = ReadU64(heap + g_offHeapSize);
            if (heapSize == 0 || heapSize > kMaxSaneHeapBytes) continue;

            const uint64_t lastUsed = ReadU64(heap + g_offLastUsed);
            if (lastUsed > cycle) continue;

            const uint64_t age = cycle - lastUsed;
            if (age < latency) continue;  // Still retained naturally by the engine this frame.

            if (keptBytes + heapSize > keepBytes) continue;

            WriteU64(heap + g_offLastUsed, keepTargetLastUsed);
            keptBytes += heapSize;
            g_keptHeapFrames.fetch_add(1, std::memory_order_relaxed);
        }
    }

    LeaveCriticalSection(cs);
}

void __fastcall HookedGarbageCollect(void* self)
{
    const uint64_t keepBytes = g_effectiveKeepBytes.load(std::memory_order_acquire);
    if (keepBytes > 0 && self) {
        KeepExpiringHeaps(static_cast<uint8_t*>(self), keepBytes);
    }
    if (g_origGc) {
        g_origGc(self);
    }
}

void FindVtableSlots(const GameModule& game, const uint8_t* entry, std::vector<void**>& outSlots)
{
    outSlots.clear();
    if (!game.rdata.begin || !game.rdata.end || !entry) return;

    const uintptr_t targetLive = reinterpret_cast<uintptr_t>(entry);
    const size_t scanLen = game.rdata.Size();
    const uintptr_t startAligned = (reinterpret_cast<uintptr_t>(game.rdata.begin) + 7u) & ~uintptr_t{7};
    const uintptr_t endAddr = reinterpret_cast<uintptr_t>(game.rdata.end);
    if (startAligned >= endAddr || scanLen < sizeof(uintptr_t)) return;

    auto scanFor = [&](uintptr_t needle) {
        for (uintptr_t p = startAligned; p + sizeof(uintptr_t) <= endAddr; p += sizeof(uintptr_t)) {
            if (*reinterpret_cast<const uintptr_t*>(p) == needle) {
                outSlots.push_back(reinterpret_cast<void**>(p));
            }
        }
    };

    scanFor(targetLive);

#ifdef S2PF_SELFTEST
    if (outSlots.empty() && game.base) {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(game.base);
        if (dos->e_magic == IMAGE_DOS_SIGNATURE) {
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(game.base + dos->e_lfanew);
            if (nt->Signature == IMAGE_NT_SIGNATURE && nt->FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64) {
                const uint64_t imageBase = nt->OptionalHeader.ImageBase;
                const uint64_t rva = static_cast<uint64_t>(entry - game.base);
                scanFor(static_cast<uintptr_t>(imageBase + rva));
            }
        }
    }
#endif
}

uint64_t ComputeDesiredKeepBytes(int configuredMB, uint64_t dedicatedVramBytes)
{
    if (configuredMB == 0) return 0;
    if (configuredMB > 0) return static_cast<uint64_t>(configuredMB) * kMiB;

    // Auto (-1): 10+ GB GPUs only (>= 9500 MiB dedicated VRAM, accounting for firmware reserve)
    // so 6-8 GB cards never oscillate near the DXGI VRAM budget.
    if (dedicatedVramBytes >= 9500ull * kMiB) return 256ull * kMiB;
    return 0;
}

bool EvaluateVramHysteresis(
    bool currentlyActive, uint64_t desiredKeepBytes,
    uint64_t usageBytes, uint64_t budgetBytes)
{
    if (desiredKeepBytes == 0 || budgetBytes == 0 || usageBytes > budgetBytes) {
        return false;
    }
    const uint64_t freeBytes = budgetBytes - usageBytes;
    const uint64_t requiredMargin = currentlyActive ? kVramYieldMarginBytes : kVramActivateMarginBytes;
    return freeBytes >= (desiredKeepBytes + requiredMargin);
}

}  // namespace

bool InstallTransientHeapKeep()
{
    if (g_installed) return true;
    if (g_searched) return false;
    g_searched = true;

    const GameModule& game = Game();
    uint8_t* const entry = FindPattern(game.text, kGarbageCollectEntry);
    if (!entry) {
        Log("[transient-keep] FRHITransientHeapCache::GarbageCollect not found uniquely: disabled");
        return false;
    }

    g_offCs = entry[0x21];
    const uint8_t* const enterCsIat = RipTarget(entry + 0x25, 2, 6);
    g_offFreeNum = ReadU32(entry + 0x2D);
    const uint32_t offFreeListLea = ReadU32(entry + 0x38);
    g_offFreeData = ReadU32(entry + 0x41);
    g_offLatency = entry[0x54];
    g_offLastUsed = entry[0x58];
    g_offCycle = ReadU32(entry + 0x5C);

    if (!game.rdata.Contains(enterCsIat, sizeof(void*)) || g_offFreeData != offFreeListLea) {
        Log("[transient-keep] GarbageCollect IAT/FreeList mismatch: disabled");
        return false;
    }

    const Section body{entry, (std::min)(entry + 0x100, game.text.end)};
    const auto hsHits = FindPatternAll(body, kHeapSizeAdd, 4);
    const auto incHits = FindPatternAll(body, kCycleIncLeave, 4);
    if (hsHits.size() != 1 || incHits.size() != 1) {
        Log("[transient-keep] GarbageCollect body check failed (heapSize=%zu, cycleInc=%zu): disabled",
            hsHits.size(), incHits.size());
        return false;
    }

    g_offHeapSize = hsHits[0][3];
    const uint32_t incCycleOff = ReadU32(incHits[0] + 3);
    const uint8_t* const leaveCsIat = RipTarget(incHits[0] + 10, 2, 6);
    if (incCycleOff != g_offCycle || !game.rdata.Contains(leaveCsIat, sizeof(void*)) || !CheckOffsetsSane()) {
        Log("[transient-keep] GarbageCollect decoded offsets invalid: disabled");
        return false;
    }

    std::vector<void**> slots;
    FindVtableSlots(game, entry, slots);
    if (slots.empty() || slots.size() > 8) {
        Log("[transient-keep] GarbageCollect vtable slot count unexpected (%zu): disabled", slots.size());
        return false;
    }

    // Save raw pointer values before patching (in offline selftest these hold un-relocated ImageBase+RVA).
    g_gcEntry = entry;
    g_origGc = reinterpret_cast<GarbageCollectFn>(entry);
    std::vector<std::pair<void**, void*>> patched;
    patched.reserve(slots.size());
    for (void** slot : slots) {
        void* const origVal = *slot;
        if (!PatchPointer(slot, reinterpret_cast<void*>(&HookedGarbageCollect))) {
            for (auto& prev : patched) {
                PatchPointer(prev.first, prev.second);
            }
            Log("[transient-keep] failed to patch vtable slot at rdata+0x%zX: disabled",
                static_cast<size_t>(reinterpret_cast<const uint8_t*>(slot) - game.base));
            return false;
        }
        patched.push_back({slot, origVal});
    }

    g_vtableSlots = std::move(slots);
#ifdef S2PF_SELFTEST
    // Preserve exact original slot values during offline selftest (un-relocated ImageBase+RVA).
    g_origGc = reinterpret_cast<GarbageCollectFn>(patched[0].second);
#endif
    g_installed = true;
    Log("[transient-keep] hooked FRHITransientHeapCache::GarbageCollect at exe+0x%zX (%zu vtable slot(s), offsets cs=+0x%X lat=+0x%X free=+0x%X/+0x%X cyc=+0x%X sz=+0x%X last=+0x%X)",
        static_cast<size_t>(entry - game.base), g_vtableSlots.size(),
        g_offCs, g_offLatency, g_offFreeData, g_offFreeNum, g_offCycle, g_offHeapSize, g_offLastUsed);
    return true;
}

void TickTransientHeapKeep(const Config& cfg)
{
    if (!g_installed || !cfg.enabled || cfg.transientHeapKeepMB == 0) {
        g_effectiveKeepBytes.store(0, std::memory_order_release);
        g_currentlyActive = false;
        g_lastConfiguredMB = cfg.transientHeapKeepMB;
        return;
    }

    const ULONGLONG now = GetTickCount64();
    const bool cfgChanged = (cfg.transientHeapKeepMB != g_lastConfiguredMB);
    if (!cfgChanged && g_lastDxgiPollMs != 0 && (now - g_lastDxgiPollMs) < kDxgiPollIntervalMs) {
        return;
    }
    g_lastDxgiPollMs = now;
    g_lastConfiguredMB = cfg.transientHeapKeepMB;

    if (!PollGpuAdapterInfo()) {
        g_effectiveKeepBytes.store(0, std::memory_order_release);
        g_currentlyActive = false;
        return;
    }

    const uint64_t desiredKeep = ComputeDesiredKeepBytes(
        cfg.transientHeapKeepMB, ActiveGpuInfo().dedicatedVramBytes);
    if (desiredKeep == 0) {
        g_effectiveKeepBytes.store(0, std::memory_order_release);
        g_currentlyActive = false;
        return;
    }

    uint64_t usageBytes = 0;
    uint64_t budgetBytes = 0;
    if (!QueryLocalVramBudget(usageBytes, budgetBytes)) {
        g_effectiveKeepBytes.store(0, std::memory_order_release);
        g_currentlyActive = false;
        return;
    }

    const bool fitsBudget = EvaluateVramHysteresis(g_currentlyActive, desiredKeep, usageBytes, budgetBytes);

    if (fitsBudget) {
        g_currentlyActive = true;
        g_effectiveKeepBytes.store(desiredKeep, std::memory_order_release);
        if (!g_loggedYieldState || g_lastYielded) {
            g_loggedYieldState = true;
            g_lastYielded = false;
            Log("[transient-keep] active: keep=%llu MiB (VRAM usage=%llu / budget=%llu MiB)",
                static_cast<unsigned long long>(desiredKeep / kMiB),
                static_cast<unsigned long long>(usageBytes / kMiB),
                static_cast<unsigned long long>(budgetBytes / kMiB));
        }
    } else {
        g_currentlyActive = false;
        g_effectiveKeepBytes.store(0, std::memory_order_release);
        g_vramYields.fetch_add(1, std::memory_order_relaxed);
        if (!g_loggedYieldState || !g_lastYielded) {
            g_loggedYieldState = true;
            g_lastYielded = true;
            Log("[transient-keep] yielding to VRAM budget: usage=%llu / budget=%llu MiB (need +%llu MiB headroom)",
                static_cast<unsigned long long>(usageBytes / kMiB),
                static_cast<unsigned long long>(budgetBytes / kMiB),
                static_cast<unsigned long long>((desiredKeep + kVramActivateMarginBytes) / kMiB));
        }
    }
}

void ShutdownTransientHeapKeep(bool processTerminating)
{
    static_cast<void>(processTerminating);
    g_effectiveKeepBytes.store(0, std::memory_order_release);
    g_currentlyActive = false;

    if (g_installed) {
        for (void** slot : g_vtableSlots) {
            PatchPointer(slot, reinterpret_cast<void*>(g_origGc));
        }
        Log("[transient-keep] summary: kept %llu heap-frame(s), %llu VRAM-budget yield(s); restored %zu vtable slot(s)",
            static_cast<unsigned long long>(g_keptHeapFrames.load(std::memory_order_relaxed)),
            static_cast<unsigned long long>(g_vramYields.load(std::memory_order_relaxed)),
            g_vtableSlots.size());
        g_vtableSlots.clear();
        g_installed = false;
    }

    g_loggedYieldState = false;
    g_lastYielded = false;
    g_lastDxgiPollMs = 0;
}

#ifdef S2PF_SELFTEST
bool TransientHeapKeepVerifyDynamicForTest(const GameModule& game)
{
    if (!g_installed || !g_gcEntry || !game.text.Contains(g_gcEntry, 0x100)) return false;
    if (g_vtableSlots.empty() || !CheckOffsetsSane()) return false;
    for (void** slot : g_vtableSlots) {
        if (!game.rdata.Contains(slot, sizeof(void*))) return false;
        if (*slot != reinterpret_cast<void*>(&HookedGarbageCollect)) return false;
    }
    return true;
}

bool TransientHeapKeepVerifyRestoredForTest()
{
    return !g_installed && g_vtableSlots.empty() && g_effectiveKeepBytes.load(std::memory_order_relaxed) == 0;
}

bool TransientHeapKeepUnitTest()
{
    struct FakeHeap {
        uint8_t pad0[0x28];
        uint64_t size;
        uint8_t pad1[0x40];
        uint64_t lastUsed;
    };
    struct FakeCache {
        uint8_t pad0[0x1C];
        uint32_t latency;
        uint8_t pad1[0x50];
        CRITICAL_SECTION cs;
        uint8_t pad2[0xA8 - (0x70 + sizeof(CRITICAL_SECTION))];
        FakeHeap** freeData;
        int32_t freeNum;
        uint32_t pad3;
        uint64_t cycle;
    };
    static_assert(offsetof(FakeHeap, size) == 0x28);
    static_assert(offsetof(FakeHeap, lastUsed) == 0x70);
    static_assert(offsetof(FakeCache, latency) == 0x1C);
    static_assert(offsetof(FakeCache, cs) == 0x70);
    static_assert(offsetof(FakeCache, freeData) == 0xA8);
    static_assert(offsetof(FakeCache, freeNum) == 0xB0);
    static_assert(offsetof(FakeCache, cycle) == 0xB8);

    const uint32_t savedOffCs = g_offCs;
    const uint32_t savedOffLat = g_offLatency;
    const uint32_t savedOffFreeData = g_offFreeData;
    const uint32_t savedOffFreeNum = g_offFreeNum;
    const uint32_t savedOffCycle = g_offCycle;
    const uint32_t savedOffHeapSize = g_offHeapSize;
    const uint32_t savedOffLastUsed = g_offLastUsed;
    const uint64_t savedKeep = g_effectiveKeepBytes.load(std::memory_order_relaxed);
    auto restore = [&]() {
        g_offCs = savedOffCs;
        g_offLatency = savedOffLat;
        g_offFreeData = savedOffFreeData;
        g_offFreeNum = savedOffFreeNum;
        g_offCycle = savedOffCycle;
        g_offHeapSize = savedOffHeapSize;
        g_offLastUsed = savedOffLastUsed;
        g_effectiveKeepBytes.store(savedKeep, std::memory_order_relaxed);
    };

    g_offCs = 0x70;
    g_offLatency = 0x1C;
    g_offFreeData = 0xA8;
    g_offFreeNum = 0xB0;
    g_offCycle = 0xB8;
    g_offHeapSize = 0x28;
    g_offLastUsed = 0x70;

    FakeHeap hOld{};
    hOld.size = 128ull * kMiB;
    hOld.lastUsed = 10;  // expiring (age 40 >= 16)
    FakeHeap hNew{};
    hNew.size = 128ull * kMiB;
    hNew.lastUsed = 34;  // expiring (age 16 >= 16), nearer to end so kept first
    FakeHeap hFresh{};
    hFresh.size = 128ull * kMiB;
    hFresh.lastUsed = 45;  // fresh (age 5 < 16)
    FakeHeap* list[3] = {&hOld, &hNew, &hFresh};

    FakeCache cache{};
    cache.latency = 16;
    InitializeCriticalSection(&cache.cs);
    cache.freeData = list;
    cache.freeNum = 3;
    cache.cycle = 50;

    // 128 MiB cap must keep ONLY hNew (lastUsed bumped to 50 - 16 + 1 = 35); hOld expires; hFresh untouched.
    KeepExpiringHeaps(reinterpret_cast<uint8_t*>(&cache), 128ull * kMiB);
    const bool ok1 = (hOld.lastUsed == 10 && hNew.lastUsed == 35 && hFresh.lastUsed == 45);

    // keepBytes=0 via HookedGarbageCollect must leave all entries untouched.
    hNew.lastUsed = 34;
    g_effectiveKeepBytes.store(0, std::memory_order_relaxed);
    GarbageCollectFn savedOrig = g_origGc;
    g_origGc = nullptr;
    HookedGarbageCollect(&cache);
    g_origGc = savedOrig;
    const bool ok2 = (hOld.lastUsed == 10 && hNew.lastUsed == 34 && hFresh.lastUsed == 45);

    // Auto (-1) tier floor: >= 9500 MiB (10+ GB GPUs) -> 256 MiB; 6-8 GB -> 0.
    const bool tier4g = (ComputeDesiredKeepBytes(-1, 3950ull * kMiB) == 0);
    const bool tier6g = (ComputeDesiredKeepBytes(-1, 5990ull * kMiB) == 0);
    const bool tier8g = (ComputeDesiredKeepBytes(-1, 7960ull * kMiB) == 0);
    const bool tierBelowFloor = (ComputeDesiredKeepBytes(-1, 9499ull * kMiB) == 0);
    const bool tierAtFloor = (ComputeDesiredKeepBytes(-1, 9500ull * kMiB) == 256ull * kMiB);
    const bool tier12g = (ComputeDesiredKeepBytes(-1, 11800ull * kMiB) == 256ull * kMiB);
    const bool ok3 = tier4g && tier6g && tier8g && tierBelowFloor && tierAtFloor && tier12g;

    // Hysteresis: activate requires free >= keep + 768 MiB; stay active until free < keep + 512 MiB.
    const uint64_t keep = 128ull * kMiB;
    const uint64_t budget = 6000ull * kMiB;
    const bool hystNoStart = !EvaluateVramHysteresis(false, keep, budget - (keep + 767ull * kMiB), budget);
    const bool hystStart = EvaluateVramHysteresis(false, keep, budget - (keep + 768ull * kMiB), budget);
    const bool hystHold = EvaluateVramHysteresis(true, keep, budget - (keep + 512ull * kMiB), budget);
    const bool hystYield = !EvaluateVramHysteresis(true, keep, budget - (keep + 511ull * kMiB), budget);
    const bool hystNoOscillate = !EvaluateVramHysteresis(false, keep, budget - (keep + 640ull * kMiB), budget);
    const bool ok4 = hystNoStart && hystStart && hystHold && hystYield && hystNoOscillate;

    DeleteCriticalSection(&cache.cs);
    restore();
    return ok1 && ok2 && ok3 && ok4;
}
#endif

}  // namespace s2pf

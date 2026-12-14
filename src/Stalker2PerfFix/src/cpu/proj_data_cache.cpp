// ProjDataCache ([proj-cache], CPU.ProjDataCache):
// Caches ULocalPlayer::GetProjectionData(Viewport, ProjectionData, StereoViewIndex)
// specifically at UPrimitiveComponent::WasRecentlyRendered's GameThread call site.
//
// In ETW traces, 94% of all ULocalPlayer::GetProjectionData calls (~6.2-6.6% inclusive
// of GameThread; #1 GT self hotspot) come from WasRecentlyRendered checking component
// screen-size visibility per skeletal/moving primitive on the same frame and camera POV.
//
// Verified addresses in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
//   Call site in UPrimitiveComponent::WasRecentlyRendered (exe+0x0215C8C4):
//     exe+0x0215D3A5: F3 44 0F 11 84 24 9C 00 00 00   movss [rsp+9Ch], xmm8
//     exe+0x0215D3AF: 48 8B 01                        mov rax, [rcx]
//     exe+0x0215D3B2: 4C 89 FA                        mov rdx, r15
//     exe+0x0215D3B5: 41 B9 FF FF FF FF               mov r9d, -1
//     exe+0x0215D3BB: FF 90 78 03 00 00               call qword ptr [rax+0x378]
//     exe+0x0215D3C1: 66 44 0F 28 8C 24 80 03 00 00   movapd xmm9, [rsp+380h]
//   Camera cache read in ULocalPlayer::GetProjectionData (exe+0x022B9D72):
//     exe+0x022BAA0F: 4C 39 25 92 FA F7 07            cmp [data+0x0A23A4A8], r12
//     exe+0x022BAA16: 0F 85 B2 32 00 00               jne ...
//     exe+0x022BAA1C: 40 8A 35 C5 FA F7 07            mov sil, [data+0x0A23A4E8]
//     exe+0x022BAA7C: 40 84 F6                        test sil, sil
//     exe+0x022BAA85: 49 8B 4C 24 30                  mov rcx, [r12+0x30]   ; PlayerController
//     exe+0x022BAA93: 48 8B A9 68 03 00 00            mov rbp, [rcx+0x368]  ; PlayerCameraManager
//     exe+0x022BAAA3: 48 8B 45 00 48 8B 80 A0 07 00 00 ...
//     exe+0x022BAAAE: 48 8D 0D A3 63 D4 FF            lea rcx, [exe+0x02000E58] ; default GetCameraCacheView
//     exe+0x022BAABE: 48 81 C5 C0 17 00 00            add rbp, 0x17C0       ; CameraCachePrivate.POV
//   GFrameCounter in FEngineLoop::Tick (exe+0x00516A06):
//     exe+0x00517A1C: 48 8B 1D BD 9C AB 09            mov rbx, [data+0x09FD16E0]
//     exe+0x00517A23: 48 FF C3                        inc rbx
//     exe+0x00517A26: 48 89 1D B3 9C AB 09            mov [data+0x09FD16E0], rbx
#include "common.h"

#include <atomic>
#include <cstring>

namespace s2pf {
namespace {

constexpr char kWasRecentlyRenderedCall[] =
    "F3 44 0F 11 84 24 ?? ?? 00 00 "
    "48 8B 01 "
    "4C 89 FA "
    "41 B9 FF FF FF FF "
    "FF 90 ?? ?? 00 00 "
    "66 44 0F 28 8C 24 ?? ?? 00 00";
constexpr size_t kCallSiteOffset = 22;

constexpr char kGetProjDataCamCache[] =
    "40 84 F6 "
    "0F 85 ?? ?? 00 00 "
    "49 8B 4C 24 ?? "
    "48 85 C9 "
    "0F 84 ?? ?? 00 00 "
    "48 8B A9 ?? ?? 00 00 "
    "48 85 ED "
    "0F 84 ?? ?? 00 00 "
    "48 8B 45 00 "
    "48 8B 80 ?? ?? 00 00 "
    "48 8D 0D ?? ?? ?? ?? "
    "48 39 C8 "
    "0F 85 ?? ?? 00 00 "
    "48 81 C5 ?? ?? 00 00";

constexpr char kCachedViewOverride[] =
    "4C 39 25 ?? ?? ?? ?? "
    "0F 85 ?? ?? 00 00 "
    "40 8A 35 ?? ?? ?? ??";

constexpr char kFrameCounterInc[] =
    "EB 06 "
    "89 05 ?? ?? ?? ?? "
    "48 8B 1D ?? ?? ?? ?? "
    "48 FF C3 "
    "48 89 1D ?? ?? ?? ?? "
    "83 3D ?? ?? ?? ?? 00";

constexpr size_t kProjDataSize = 0x158;     // Exact FSceneViewProjectionData POD size [rsp+0x360..0x4B7]
constexpr size_t kViewportRectOff = 0x98;   // FViewport Origin/SizeXY int32x4 (16 bytes)
constexpr size_t kLocalPlayerRectOff = 0x80;// ULocalPlayer Origin/Size FVector2D (32 bytes)
constexpr size_t kPovCompareSize = 0x78;    // FMinimalViewInfo fields read before PostProcessSettings

using GetProjDataFn = uint8_t(__fastcall*)(void* localPlayer, void* viewport, void* outProjData, int32_t stereoViewIndex);

struct ProjCacheEntry {
    bool valid = false;
    uint64_t frame = 0;
    const void* localPlayer = nullptr;
    const void* viewport = nullptr;
    int32_t stereoViewIndex = 0;
    const void* playerController = nullptr;
    const void* cameraManager = nullptr;
    uint8_t viewportRect[16]{};
    uint8_t localPlayerRect[32]{};
    uint8_t povBytes[kPovCompareSize]{};
    uint8_t projData[kProjDataSize]{};
};

std::atomic<bool> g_enabled{false};
std::atomic<int32_t> g_inFlight{0};

uint8_t* g_callSite = nullptr;
uint8_t g_origBytes[6]{};
uint8_t* g_stub = nullptr;
bool g_searched = false;
bool g_hooked = false;

uint32_t g_offVtblGetProjData = 0;
uint32_t g_offPlayerController = 0;
uint32_t g_offCameraManager = 0;
uint32_t g_offVtblGetCamCache = 0;
uint32_t g_offCameraCachePov = 0;
const void* g_defaultGetCamCacheFn = nullptr;
void* const volatile* g_cachedViewLocalPlayer = nullptr;
const volatile uint8_t* g_cachedViewFlag = nullptr;
const volatile uint64_t* g_frameCounter = nullptr;

std::atomic<uint64_t> g_cacheHits{0};
std::atomic<uint64_t> g_cacheMisses{0};

thread_local ProjCacheEntry tl_cache{};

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
    g_cacheHits.store(0, std::memory_order_relaxed);
    g_cacheMisses.store(0, std::memory_order_relaxed);
    tl_cache.valid = false;
}

// Separated from vtable resolution so selftest can exercise every cache/bypass branch cleanly.
uint8_t EvalProjDataCache(
    void* localPlayer,
    void* viewport,
    void* outProjData,
    int32_t stereoViewIndex,
    GetProjDataFn origFn,
    ProjCacheEntry& cache)
{
    if (!g_enabled.load(std::memory_order_relaxed) || !localPlayer || !viewport || !outProjData ||
        !g_frameCounter || !g_cachedViewLocalPlayer || !g_cachedViewFlag) {
        return origFn(localPlayer, viewport, outProjData, stereoViewIndex);
    }

    if (*g_cachedViewLocalPlayer == localPlayer && *g_cachedViewFlag != 0) {
        g_cacheMisses.fetch_add(1, std::memory_order_relaxed);
        return origFn(localPlayer, viewport, outProjData, stereoViewIndex);
    }

    const auto* lpBytes = static_cast<const uint8_t*>(localPlayer);
    const auto* vpBytes = static_cast<const uint8_t*>(viewport);
    const auto* pc = *reinterpret_cast<const uint8_t* const*>(lpBytes + g_offPlayerController);
    if (!pc) {
        g_cacheMisses.fetch_add(1, std::memory_order_relaxed);
        return origFn(localPlayer, viewport, outProjData, stereoViewIndex);
    }
    const auto* camMgr = *reinterpret_cast<const uint8_t* const*>(pc + g_offCameraManager);
    if (!camMgr) {
        g_cacheMisses.fetch_add(1, std::memory_order_relaxed);
        return origFn(localPlayer, viewport, outProjData, stereoViewIndex);
    }

    const auto* camVtbl = *reinterpret_cast<const uint8_t* const* const*>(camMgr);
    if (!camVtbl || camVtbl[g_offVtblGetCamCache / sizeof(void*)] != g_defaultGetCamCacheFn) {
        g_cacheMisses.fetch_add(1, std::memory_order_relaxed);
        return origFn(localPlayer, viewport, outProjData, stereoViewIndex);
    }

    const uint64_t frame = *g_frameCounter;
    const uint8_t* povPtr = camMgr + g_offCameraCachePov;
    const uint8_t* vpRectPtr = vpBytes + kViewportRectOff;
    const uint8_t* lpRectPtr = lpBytes + kLocalPlayerRectOff;

    if (cache.valid &&
        cache.frame == frame &&
        cache.localPlayer == localPlayer &&
        cache.viewport == viewport &&
        cache.stereoViewIndex == stereoViewIndex &&
        cache.playerController == pc &&
        cache.cameraManager == camMgr &&
        std::memcmp(cache.viewportRect, vpRectPtr, sizeof(cache.viewportRect)) == 0 &&
        std::memcmp(cache.localPlayerRect, lpRectPtr, sizeof(cache.localPlayerRect)) == 0 &&
        std::memcmp(cache.povBytes, povPtr, sizeof(cache.povBytes)) == 0) {
        std::memcpy(outProjData, cache.projData, kProjDataSize);
        g_cacheHits.fetch_add(1, std::memory_order_relaxed);
        return 1;
    }

    g_cacheMisses.fetch_add(1, std::memory_order_relaxed);
    const uint8_t ok = origFn(localPlayer, viewport, outProjData, stereoViewIndex);
    if (ok != 0) {
        cache.valid = true;
        cache.frame = frame;
        cache.localPlayer = localPlayer;
        cache.viewport = viewport;
        cache.stereoViewIndex = stereoViewIndex;
        cache.playerController = pc;
        cache.cameraManager = camMgr;
        std::memcpy(cache.viewportRect, vpRectPtr, sizeof(cache.viewportRect));
        std::memcpy(cache.localPlayerRect, lpRectPtr, sizeof(cache.localPlayerRect));
        std::memcpy(cache.povBytes, povPtr, sizeof(cache.povBytes));
        std::memcpy(cache.projData, outProjData, kProjDataSize);
    } else {
        cache.valid = false;
    }
    return ok;
}

uint8_t __fastcall GetProjDataHook(void* localPlayer, void* viewport, void* outProjData, int32_t stereoViewIndex)
{
    InFlightGuard guard(g_inFlight);
    const auto* vtbl = *reinterpret_cast<const uint8_t* const* const*>(localPlayer);
    const auto origFn = reinterpret_cast<GetProjDataFn>(
        const_cast<uint8_t*>(vtbl[g_offVtblGetProjData / sizeof(void*)]));
    return EvalProjDataCache(localPlayer, viewport, outProjData, stereoViewIndex, origFn, tl_cache);
}

}  // namespace

bool InstallProjDataCache()
{
    if (g_hooked) return true;
    if (g_searched) return false;
    g_searched = true;

    const GameModule& game = Game();
    uint8_t* const siteMatch = FindPattern(game.text, kWasRecentlyRenderedCall);
    if (!siteMatch) {
        Log("[proj-cache] WasRecentlyRendered GetProjectionData call site not found uniquely: disabled");
        return false;
    }

    uint8_t* const callSite = siteMatch + kCallSiteOffset;
    const uint32_t offVtblProj = ReadU32(callSite + 2);
    if (offVtblProj < 0x100u || offVtblProj >= 0x1000u || (offVtblProj & 7u) != 0) {
        Log("[proj-cache] decoded GetProjectionData vtable offset 0x%X out of bounds: disabled", offVtblProj);
        return false;
    }

    uint8_t* const camHit = FindPattern(game.text, kGetProjDataCamCache);
    if (!camHit) {
        Log("[proj-cache] GetProjectionData camera cache pattern not found uniquely: disabled");
        return false;
    }

    const uint32_t offPc = camHit[13];
    const uint32_t offCamMgr = ReadU32(camHit + 26);
    const uint32_t offVtblCam = ReadU32(camHit + 46);
    uint8_t* const defGetCam = RipTarget(camHit + 50, 3, 7);
    const uint32_t offPov = ReadU32(camHit + 69);

    if (offPc < 0x10u || offPc >= 0x200u ||
        offCamMgr < 0x100u || offCamMgr >= 0x1000u ||
        offVtblCam < 0x100u || offVtblCam >= 0x2000u || (offVtblCam & 7u) != 0 ||
        offPov < 0x100u || offPov >= 0x4000u ||
        !game.text.Contains(defGetCam, 8)) {
        Log("[proj-cache] GetProjectionData offsets failed invariant check: disabled");
        return false;
    }

    // Verify default APlayerCameraManager::GetCameraCacheView is `lea rax, [rcx + offPov]; ret`.
    if (defGetCam[0] != 0x48 || defGetCam[1] != 0x8D || defGetCam[2] != 0x81 ||
        ReadU32(defGetCam + 3) != offPov || defGetCam[7] != 0xC3) {
        Log("[proj-cache] default GetCameraCacheView prologue mismatch: disabled");
        return false;
    }

    uint8_t* const cvHit = FindPattern(game.text, kCachedViewOverride);
    if (!cvHit || cvHit >= camHit || static_cast<size_t>(camHit - cvHit) > 0x100u) {
        Log("[proj-cache] CachedView override pattern missing or misplaced: disabled");
        return false;
    }
    uint8_t* const cvLp = RipTarget(cvHit, 3, 7);
    uint8_t* const cvFlag = RipTarget(cvHit + 13, 3, 7);
    if (!game.data.Contains(cvLp, sizeof(void*)) || !game.data.Contains(cvFlag, sizeof(uint8_t))) {
        Log("[proj-cache] CachedView override globals out of .data range: disabled");
        return false;
    }

    uint8_t* const gfcHit = FindPattern(game.text, kFrameCounterInc);
    if (!gfcHit) {
        Log("[proj-cache] GFrameCounter increment pattern not found uniquely: disabled");
        return false;
    }
    uint8_t* const gfcLoad = RipTarget(gfcHit + 8, 3, 7);
    uint8_t* const gfcStore = RipTarget(gfcHit + 18, 3, 7);
    if (gfcLoad != gfcStore || !game.data.Contains(gfcLoad, sizeof(uint64_t))) {
        Log("[proj-cache] GFrameCounter decoded target mismatch: disabled");
        return false;
    }

    uint8_t* const stub = static_cast<uint8_t*>(AllocNearCode(game, 64));
    if (!stub) {
        Log("[proj-cache] failed to allocate near trampoline: disabled");
        return false;
    }

    const intptr_t rel64 = reinterpret_cast<intptr_t>(stub) - reinterpret_cast<intptr_t>(callSite + 5);
    if (rel64 < INT32_MIN || rel64 > INT32_MAX) {
        VirtualFree(stub, 0, MEM_RELEASE);
        Log("[proj-cache] trampoline out of rel32 range: disabled");
        return false;
    }

    uint8_t stubCode[14] = {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};
    const uintptr_t hookAddr = reinterpret_cast<uintptr_t>(&GetProjDataHook);
    std::memcpy(stubCode + 6, &hookAddr, sizeof(hookAddr));
    std::memcpy(stub, stubCode, sizeof(stubCode));
    FlushInstructionCache(GetCurrentProcess(), stub, sizeof(stubCode));

    std::memcpy(g_origBytes, callSite, sizeof(g_origBytes));
    uint8_t patch[6] = {0xE8, 0, 0, 0, 0, 0x90};
    const int32_t rel32 = static_cast<int32_t>(rel64);
    std::memcpy(patch + 1, &rel32, sizeof(rel32));

    g_offVtblGetProjData = offVtblProj;
    g_offPlayerController = offPc;
    g_offCameraManager = offCamMgr;
    g_offVtblGetCamCache = offVtblCam;
    g_offCameraCachePov = offPov;
    g_defaultGetCamCacheFn = defGetCam;
    g_cachedViewLocalPlayer = reinterpret_cast<void* const volatile*>(cvLp);
    g_cachedViewFlag = reinterpret_cast<const volatile uint8_t*>(cvFlag);
    g_frameCounter = reinterpret_cast<const volatile uint64_t*>(gfcLoad);
    g_callSite = callSite;
    g_stub = stub;
    ResetCounters();

    if (!PatchBytes(callSite, patch, sizeof(patch))) {
        VirtualFree(stub, 0, MEM_RELEASE);
        g_callSite = nullptr;
        g_stub = nullptr;
        g_frameCounter = nullptr;
        g_cachedViewLocalPlayer = nullptr;
        g_cachedViewFlag = nullptr;
        g_defaultGetCamCacheFn = nullptr;
        Log("[proj-cache] failed to patch WasRecentlyRendered call site: disabled");
        return false;
    }

    g_hooked = true;
    g_enabled.store(true, std::memory_order_release);
    Log("[proj-cache] hooked GetProjectionData call at exe+0x%zX "
        "(vtbl+0x%X pc+0x%X cam+0x%X pov+0x%X GFrameCounter data+0x%zX)",
        static_cast<size_t>(callSite - game.base),
        g_offVtblGetProjData, g_offPlayerController, g_offCameraManager, g_offCameraCachePov,
        static_cast<size_t>(gfcLoad - game.base));
    return true;
}

void TickProjDataCache(const Config& cfg)
{
    g_enabled.store(cfg.enabled && cfg.projDataCache, std::memory_order_relaxed);
}

void ShutdownProjDataCache()
{
    g_enabled.store(false, std::memory_order_release);

    if (g_hooked && g_callSite) {
        PatchBytes(g_callSite, g_origBytes, sizeof(g_origBytes));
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
    g_searched = false;

    const uint64_t hits = g_cacheHits.load(std::memory_order_relaxed);
    const uint64_t misses = g_cacheMisses.load(std::memory_order_relaxed);
    if (hits > 0 || misses > 0) {
        const uint64_t total = hits + misses;
        const double hitPct = total ? (static_cast<double>(hits) * 100.0 / static_cast<double>(total)) : 0.0;
        Log("[proj-cache] summary: hits=%llu misses=%llu (%.1f%% cached)",
            static_cast<unsigned long long>(hits),
            static_cast<unsigned long long>(misses),
            hitPct);
    }

    g_offVtblGetProjData = 0;
    g_offPlayerController = 0;
    g_offCameraManager = 0;
    g_offVtblGetCamCache = 0;
    g_offCameraCachePov = 0;
    g_defaultGetCamCacheFn = nullptr;
    g_cachedViewLocalPlayer = nullptr;
    g_cachedViewFlag = nullptr;
    g_frameCounter = nullptr;
    ResetCounters();
}

#ifdef S2PF_SELFTEST
uint8_t* ProjDataCacheCallSiteForTest()
{
    return g_callSite;
}

bool ProjDataCacheVerifyDynamicForTest(const GameModule& game)
{
    return game.base &&
           game.text.Contains(g_callSite, 6) &&
           game.text.Contains(g_defaultGetCamCacheFn, 16) &&
           g_offVtblGetProjData == 0x378u &&
           g_offPlayerController == 0x30u &&
           g_offCameraManager == 0x368u &&
           g_offVtblGetCamCache == 0x7A0u &&
           g_offCameraCachePov == 0x17C0u &&
           game.data.Contains(g_cachedViewLocalPlayer, sizeof(void*)) &&
           game.data.Contains(g_cachedViewFlag, sizeof(uint8_t)) &&
           game.data.Contains(g_frameCounter, sizeof(uint64_t)) &&
           static_cast<const volatile void*>(g_cachedViewLocalPlayer) != static_cast<const volatile void*>(g_cachedViewFlag) &&
           static_cast<const volatile void*>(g_cachedViewLocalPlayer) != static_cast<const volatile void*>(g_frameCounter) &&
           static_cast<const volatile void*>(g_cachedViewFlag) != static_cast<const volatile void*>(g_frameCounter);
}

namespace {
uint64_t g_testCallCount = 0;
uint8_t g_testFillByte = 0x5Au;

uint8_t __fastcall FakeGetProjData(void*, void*, void* outProjData, int32_t)
{
    ++g_testCallCount;
    std::memset(outProjData, g_testFillByte, kProjDataSize);
    return g_testFillByte != 0 ? 1 : 0;
}
}  // namespace

bool ProjDataCacheUnitTest()
{
    alignas(16) uint8_t lp[0x100]{};
    alignas(16) uint8_t pc[0x400]{};
    alignas(16) uint8_t cam[0x1900]{};
    alignas(16) uint8_t vp[0x100]{};
    uint8_t defCamSentinel = 0;
    uint8_t* camVtbl[2] = {nullptr, &defCamSentinel};
    void* ovLp = nullptr;
    uint8_t ovFlag = 0;
    uint64_t frame = 10;

    const auto savedEnabled = g_enabled.load(std::memory_order_relaxed);
    const uint32_t sOffPc = g_offPlayerController;
    const uint32_t sOffCam = g_offCameraManager;
    const uint32_t sOffVtblCam = g_offVtblGetCamCache;
    const uint32_t sOffPov = g_offCameraCachePov;
    const void* sDefCam = g_defaultGetCamCacheFn;
    auto sCvLp = g_cachedViewLocalPlayer;
    auto sCvFlag = g_cachedViewFlag;
    auto sFrame = g_frameCounter;

    auto cleanup = [&]() {
        g_enabled.store(savedEnabled, std::memory_order_relaxed);
        g_offPlayerController = sOffPc;
        g_offCameraManager = sOffCam;
        g_offVtblGetCamCache = sOffVtblCam;
        g_offCameraCachePov = sOffPov;
        g_defaultGetCamCacheFn = sDefCam;
        g_cachedViewLocalPlayer = sCvLp;
        g_cachedViewFlag = sCvFlag;
        g_frameCounter = sFrame;
        ResetCounters();
    };

    g_offPlayerController = 0x30;
    g_offCameraManager = 0x368;
    g_offVtblGetCamCache = sizeof(void*);
    g_offCameraCachePov = 0x17C0;
    g_defaultGetCamCacheFn = &defCamSentinel;
    g_cachedViewLocalPlayer = &ovLp;
    g_cachedViewFlag = &ovFlag;
    g_frameCounter = &frame;
    g_enabled.store(true, std::memory_order_relaxed);

    auto writePtr = [](uint8_t* dst, const void* p) { std::memcpy(dst, &p, sizeof(p)); };
    writePtr(cam, camVtbl);
    writePtr(pc + 0x368, cam);
    writePtr(lp + 0x30, pc);

    ProjCacheEntry cache{};
    uint8_t out[kProjDataSize + 16]{};
    constexpr uint8_t kGuardMagic = 0xCCu;
    std::memset(out + kProjDataSize, kGuardMagic, 16);

    g_testCallCount = 0;
    g_testFillByte = 0x5Au;

    // 1. First call misses and populates cache.
    if (EvalProjDataCache(lp, vp, out, -1, &FakeGetProjData, cache) != 1 ||
        g_testCallCount != 1 || out[0] != 0x5Au || out[kProjDataSize - 1] != 0x5Au ||
        out[kProjDataSize] != kGuardMagic) {
        cleanup();
        return false;
    }

    // 2. Same frame & state -> cache hit, origFn not called.
    g_testFillByte = 0x33u;
    std::memset(out, 0, kProjDataSize);
    if (EvalProjDataCache(lp, vp, out, -1, &FakeGetProjData, cache) != 1 ||
        g_testCallCount != 1 || out[0] != 0x5Au) {
        cleanup();
        return false;
    }

    // 3. Camera POV changes -> cache invalidates cleanly.
    cam[0x17C0] = 7;
    if (EvalProjDataCache(lp, vp, out, -1, &FakeGetProjData, cache) != 1 ||
        g_testCallCount != 2 || out[0] != 0x33u) {
        cleanup();
        return false;
    }

    // 4. Viewport rect changes -> cache invalidates cleanly.
    g_testFillByte = 0x44u;
    vp[kViewportRectOff + 8] = 1;
    if (EvalProjDataCache(lp, vp, out, -1, &FakeGetProjData, cache) != 1 ||
        g_testCallCount != 3 || out[0] != 0x44u) {
        cleanup();
        return false;
    }

    // 5. Next frame -> cache invalidates cleanly.
    g_testFillByte = 0x55u;
    ++frame;
    if (EvalProjDataCache(lp, vp, out, -1, &FakeGetProjData, cache) != 1 ||
        g_testCallCount != 4 || out[0] != 0x55u) {
        cleanup();
        return false;
    }

    // 6. CachedView override active -> bypasses cache.
    ovLp = lp;
    ovFlag = 1;
    g_testFillByte = 0x66u;
    if (EvalProjDataCache(lp, vp, out, -1, &FakeGetProjData, cache) != 1 ||
        g_testCallCount != 5 || out[0] != 0x66u) {
        cleanup();
        return false;
    }

    // 7. Failing origFn (returns 0) must not poison cache.
    ovFlag = 0;
    ++frame;
    g_testFillByte = 0;
    if (EvalProjDataCache(lp, vp, out, -1, &FakeGetProjData, cache) != 0 ||
        g_testCallCount != 6 || cache.valid) {
        cleanup();
        return false;
    }

    cleanup();
    return true;
}
#endif

}  // namespace s2pf

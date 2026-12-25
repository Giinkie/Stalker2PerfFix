// Stage 8 FX/Niagara/Frustum/Lumen/Compute-PostProcess/Streaming Batching & I/O ([batch-io]):
// All 15 CVars binary-verified in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
// Active zero-visual-loss Stage 8A (14):
//   FX.BatchAsync                                  RefInt  reg 0x03AC7404 -> var  data+0x0A2444C0 (0->1, reader 0x5890B6E)
//   FX.BatchAsyncBatchSize                         RefInt  reg 0x03AC7436 -> var  data+0x09ED37C4 (32->64, reader 0x5890B87)
//   FX.EarlyScheduleAsync                          TcvInt  reg 0x03AC73D1 -> slot data+0x0A2444A8 (0->1, reader 0x588FD0E)
//   fx.Niagara.SystemSimulation.TickBatchSize      RefInt  reg 0x03DF4FD4 -> var  data+0x09ED4788 (4->16, reader 0x21B8388)
//   fx.ParticleManagerAsyncBatchSize               RefInt  reg 0x03A89657 -> var  data+0x09ED37E4 (8->16, reader 0x06754F5)
//   r.Visibility.FrustumCull.NumPrimitivesPerTask  RefInt  reg 0x03B9AB9E -> var  data+0x0A19D5C8 (0->2048, reader 0x040C912)
//   r.LumenScene.PrimitivesPerTask                 RefInt  reg 0x03C692B2 -> var  data+0x09ED2720 (128->256, reader 0x21D798C)
//   r.LumenScene.MeshCardsPerTask                  RefInt  reg 0x03C692E3 -> var  data+0x09ED2724 (128->256, reader 0x21D7E34)
//   r.PostProcessing.PreferCompute                 TcvInt  reg 0x03B9EC3C -> slot data+0x0A182B08 (0->1, reader 0x032A4EA)
//   r.Streaming.AmortizeCPUToGPUCopy               TcvInt  reg 0x03DA7F5F -> slot data+0x0A25BA10 (0->1, reader 0x04BDD30)
//   r.ShaderCodeLibrary.AsyncIOAllowDontCache      RefInt  reg 0x03AEBD00 -> var  data+0x0A1E9F08 (0->1, reader 0x4FEB31D)
//   pakcache.UseNewTrim                            RefInt  reg 0x03B319EF -> var  data+0x0A116DE8 (0->1, reader 0x4BB55C1)
//   s.ProcessPrestreamingRequests                  RefInt  reg 0x03BE1B15 -> var  data+0x0A0B8688 (0->1, reader 0x42199EB)
//   s.MaxPrecacheRequestsInFlight                  RefInt  reg 0x03BE1AB3 -> var  data+0x09ED18E8 (2->8, reader 0x421C924)
// Opt-in Stage 8 (1, default 0):
//   r.Shadow.CSMCaching                            TcvInt  reg 0x03CA1202 -> slot data+0x0A1AD528 (0->1, reader 0x2274B96)
#include "common.h"

#include <algorithm>
#include <cstring>

namespace s2pf {
namespace {

enum class BatchKind { RefInt, TcvInt };

struct BatchVar {
    const char* logName;
    const wchar_t* cvarName;
    size_t nameBytes;
    BatchKind kind;
    int32_t stockVal;
    void* addr = nullptr;
    bool searched = false;
    bool ours = false;
    int32_t applied = 0;
    bool reportedOther = false;
    bool yielded = false;
};

constexpr wchar_t kFxBatchAsync[] = L"FX.BatchAsync";
constexpr wchar_t kFxBatchAsyncSize[] = L"FX.BatchAsyncBatchSize";
constexpr wchar_t kFxEarlyScheduleAsync[] = L"FX.EarlyScheduleAsync";
constexpr wchar_t kNiagaraTickBatchSize[] = L"fx.Niagara.SystemSimulation.TickBatchSize";
constexpr wchar_t kParticleManagerAsyncBatchSize[] = L"fx.ParticleManagerAsyncBatchSize";
constexpr wchar_t kFrustumCullPrimitivesPerTask[] = L"r.Visibility.FrustumCull.NumPrimitivesPerTask";
constexpr wchar_t kLumenScenePrimitivesPerTask[] = L"r.LumenScene.PrimitivesPerTask";
constexpr wchar_t kLumenSceneMeshCardsPerTask[] = L"r.LumenScene.MeshCardsPerTask";
constexpr wchar_t kPostProcessingPreferCompute[] = L"r.PostProcessing.PreferCompute";
constexpr wchar_t kStreamingAmortizeCopy[] = L"r.Streaming.AmortizeCPUToGPUCopy";
constexpr wchar_t kShaderLibraryAsyncDontCache[] = L"r.ShaderCodeLibrary.AsyncIOAllowDontCache";
constexpr wchar_t kPakCacheUseNewTrim[] = L"pakcache.UseNewTrim";
constexpr wchar_t kStreamingPrestreamingRequests[] = L"s.ProcessPrestreamingRequests";
constexpr wchar_t kMaxPrecacheRequestsInFlight[] = L"s.MaxPrecacheRequestsInFlight";
constexpr wchar_t kShadowCsmCaching[] = L"r.Shadow.CSMCaching";

BatchVar g_batchVars[] = {
    {"Fx.BatchAsync", kFxBatchAsync, sizeof(kFxBatchAsync), BatchKind::RefInt, 0},
    {"Fx.BatchAsyncBatchSize", kFxBatchAsyncSize, sizeof(kFxBatchAsyncSize), BatchKind::RefInt, 32},
    {"Fx.EarlyScheduleAsync", kFxEarlyScheduleAsync, sizeof(kFxEarlyScheduleAsync), BatchKind::TcvInt, 0},
    {"Niagara.TickBatchSize", kNiagaraTickBatchSize, sizeof(kNiagaraTickBatchSize), BatchKind::RefInt, 4},
    {"ParticleManager.AsyncBatchSize", kParticleManagerAsyncBatchSize, sizeof(kParticleManagerAsyncBatchSize), BatchKind::RefInt, 8},
    {"FrustumCull.NumPrimitivesPerTask", kFrustumCullPrimitivesPerTask, sizeof(kFrustumCullPrimitivesPerTask), BatchKind::RefInt, 0},
    {"LumenScene.PrimitivesPerTask", kLumenScenePrimitivesPerTask, sizeof(kLumenScenePrimitivesPerTask), BatchKind::RefInt, 128},
    {"LumenScene.MeshCardsPerTask", kLumenSceneMeshCardsPerTask, sizeof(kLumenSceneMeshCardsPerTask), BatchKind::RefInt, 128},
    {"PostProcessing.PreferCompute", kPostProcessingPreferCompute, sizeof(kPostProcessingPreferCompute), BatchKind::TcvInt, 0},
    {"Streaming.AmortizeCPUToGPUCopy", kStreamingAmortizeCopy, sizeof(kStreamingAmortizeCopy), BatchKind::TcvInt, 0},
    {"ShaderLibrary.AsyncIODontCache", kShaderLibraryAsyncDontCache, sizeof(kShaderLibraryAsyncDontCache), BatchKind::RefInt, 0},
    {"PakCache.UseNewTrim", kPakCacheUseNewTrim, sizeof(kPakCacheUseNewTrim), BatchKind::RefInt, 0},
    {"Streaming.ProcessPrestreaming", kStreamingPrestreamingRequests, sizeof(kStreamingPrestreamingRequests), BatchKind::RefInt, 0},
    {"Streaming.MaxPrecacheInFlight", kMaxPrecacheRequestsInFlight, sizeof(kMaxPrecacheRequestsInFlight), BatchKind::RefInt, 2},
    {"Shadow.CSMCaching", kShadowCsmCaching, sizeof(kShadowCsmCaching), BatchKind::TcvInt, 0},
};

constexpr size_t kBatchVarCount = sizeof(g_batchVars) / sizeof(g_batchVars[0]);

constexpr char kRegCvarRef[] =
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 05 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "E8 ?? ?? ?? ??";
constexpr char kRegCvarRefNoHelp[] =
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 05 ?? ?? ?? ?? "
    "49 89 ?? "
    "E8 ?? ?? ?? ??";

constexpr char kRegTcv[] =
    "48 8D 0D ?? ?? ?? ?? "
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "48 8D ?? 24 ?? "
    "49 89 ?? "
    "E8 ?? ?? ?? ??";

constexpr char kCtorRefInt[] = "FF 50 38";
constexpr char kCtorAsIntStore[] = "FF 50 68 48 89 46 10";

constexpr char kReadCmpDwordZero[] = "83 3D ?? ?? ?? ?? 00";
constexpr char kReadMovEax[] = "8B 05 ?? ?? ?? ??";
constexpr char kReadMovEcx[] = "8B 0D ?? ?? ?? ??";
constexpr char kReadCmpEax[] = "3B 05 ?? ?? ?? ??";

constexpr char kReadMovRax[] = "48 8B 05 ?? ?? ?? ??";
constexpr char kReadMovRbx[] = "48 8B 1D ?? ?? ?? ??";
constexpr char kReadMovRdi[] = "48 8B 3D ?? ?? ?? ??";

ULONGLONG g_initTickMs = 0;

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

bool HasRefIntReader(const GameModule& game, const uint8_t* varAddr)
{
    return !FindRipRefs(game.text, kReadCmpDwordZero, 2, 7, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovEax, 2, 6, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovEcx, 2, 6, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadCmpEax, 2, 6, varAddr, 1).empty();
}

bool HasTcvReader(const GameModule& game, const uint8_t* slotAddr)
{
    return !FindRipRefs(game.text, kReadMovRax, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRbx, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRdi, 3, 7, slotAddr, 1).empty();
}

bool FindOneBatchVar(const GameModule& game, BatchVar& v)
{
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, v.cvarName, v.nameBytes);
    if (!namePtr) {
        Log("[batch-io] %s name not found uniquely: disabled", v.logName);
        return false;
    }

    if (v.kind == BatchKind::RefInt) {
        auto regHits = FindRipRefs(game.text, kRegCvarRef, 3, 7, namePtr, 8);
        size_t ctorCallOffset = 21;
        if (regHits.empty()) {
            regHits = FindRipRefs(game.text, kRegCvarRefNoHelp, 3, 7, namePtr, 8);
            ctorCallOffset = 17;
        }
        if (regHits.size() != 1) {
            Log("[batch-io] %s Ref reg matched %zu times: disabled", v.logName, regHits.size());
            return false;
        }
        uint8_t* const site = regHits[0];
        uint8_t* const varAddr = RipTarget(site + 7, 3, 7);
        uint8_t* const ctor = RipTarget(site + ctorCallOffset, 1, 5);
        if ((reinterpret_cast<uintptr_t>(varAddr) & 3u) != 0) {
            Log("[batch-io] %s Ref32 var misaligned: disabled", v.logName);
            return false;
        }
        if (!game.data.Contains(varAddr, sizeof(int32_t)) || !game.text.Contains(ctor, 0x60)) {
            Log("[batch-io] %s Ref pointers out of range: disabled", v.logName);
            return false;
        }

        const Section ctorWindow{ctor, (std::min)(ctor + 0x60, game.text.end)};
        if (FindPatternAll(ctorWindow, kCtorRefInt, 4).size() != 1) {
            Log("[batch-io] %s ctor vtable mismatch: disabled", v.logName);
            return false;
        }

        if (!HasRefIntReader(game, varAddr)) {
            Log("[batch-io] %s has 0 .text readers at data+0x%zX: disabled",
                v.logName, static_cast<size_t>(varAddr - game.base));
            return false;
        }

        v.addr = varAddr;
        return true;
    }

    auto regHits = FindRipRefs(game.text, kRegTcv, 10, 14, namePtr, 8);
    constexpr size_t ctorCallOffset = 29;
    if (regHits.size() != 1) {
        Log("[batch-io] %s TCV reg matched %zu times: disabled", v.logName, regHits.size());
        return false;
    }

    uint8_t* const site = regHits[0];
    uint8_t* const autoVar = RipTarget(site, 3, 7);
    uint8_t* const ctor = RipTarget(site + ctorCallOffset, 1, 5);
    uint8_t* const slotAddr = autoVar + 0x10;
    if ((reinterpret_cast<uintptr_t>(autoVar) & 7u) != 0 ||
        !game.data.Contains(slotAddr, sizeof(void*)) ||
        !game.text.Contains(ctor, 0x80)) {
        Log("[batch-io] %s TCV pointers out of range: disabled", v.logName);
        return false;
    }

    const Section ctorWindow{ctor, (std::min)(ctor + 0x80, game.text.end)};
    if (FindPatternAll(ctorWindow, kCtorAsIntStore, 4).size() != 1) {
        Log("[batch-io] %s ctor vtable store mismatch: disabled", v.logName);
        return false;
    }

    if (!HasTcvReader(game, slotAddr)) {
        Log("[batch-io] %s has 0 .text readers at data+0x%zX: disabled",
            v.logName, static_cast<size_t>(slotAddr - game.base));
        return false;
    }

    v.addr = slotAddr;
    return true;
}

void EnsureBatchEntrySearched(BatchVar& v)
{
    if (v.searched) return;
    v.searched = true;
    if (g_initTickMs == 0) g_initTickMs = GetTickCount64();
    if (FindOneBatchVar(Game(), v)) {
        Log("[batch-io] located %s at data+0x%zX",
            v.logName, static_cast<size_t>(static_cast<uint8_t*>(v.addr) - Game().base));
    }
}

void WriteTcvInt(int32_t* values, int32_t val)
{
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&values[0]), val);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&values[1]), val);
}

void ApplyOneBatchVar(BatchVar& v, int32_t desired)
{
    if (!v.addr) return;
    const bool enabled = (desired > 0 && desired != v.stockVal);
    if (!enabled) v.yielded = false;

    const bool canReapplyStartup = (g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs);

    if (v.kind == BatchKind::RefInt) {
        auto* const slot = static_cast<volatile LONG*>(v.addr);
        const LONG cur = *slot;
        if (!enabled) {
            if (v.ours) {
                v.ours = false;
                if (cur == v.applied) {
                    InterlockedExchange(slot, v.stockVal);
                    v.applied = 0;
                    Log("[batch-io] %s restored to %d", v.logName, v.stockVal);
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (cur == v.stockVal) {
                InterlockedExchange(slot, desired);
                v.ours = true;
                v.applied = desired;
                Log("[batch-io] %s set to %d (was %d)", v.logName, desired, v.stockVal);
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[batch-io] %s already set externally to %ld: left untouched", v.logName, cur);
            }
        } else if (v.ours) {
            if (cur != v.applied) {
                if (cur == v.stockVal && canReapplyStartup) {
                    InterlockedExchange(slot, desired);
                    v.applied = desired;
                    Log("[batch-io] %s re-applied to %d after engine startup init", v.logName, desired);
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[batch-io] %s changed externally to %ld: yielding", v.logName, cur);
                }
            } else if (desired != v.applied) {
                InterlockedExchange(slot, desired);
                v.applied = desired;
                Log("[batch-io] %s updated live to %d", v.logName, desired);
            }
        }
        return;
    }

    int32_t* const values = *static_cast<int32_t* volatile*>(v.addr);
    if (!values) return;
    if (!enabled) {
        if (v.ours) {
            v.ours = false;
            if (values[0] == v.applied && values[1] == v.applied) {
                WriteTcvInt(values, v.stockVal);
                v.applied = 0;
                Log("[batch-io] %s restored to %d", v.logName, v.stockVal);
            }
        }
        return;
    }
    if (!v.ours && !v.yielded) {
        if (values[0] == v.stockVal && values[1] == v.stockVal) {
            WriteTcvInt(values, desired);
            v.ours = true;
            v.applied = desired;
            Log("[batch-io] %s set to %d (was %d)", v.logName, desired, v.stockVal);
        } else if (!v.reportedOther) {
            v.reportedOther = true;
            Log("[batch-io] %s is already %d/%d (external config): left untouched",
                v.logName, values[0], values[1]);
        }
    } else if (v.ours) {
        if (values[0] != v.applied || values[1] != v.applied) {
            if (values[0] == v.stockVal && values[1] == v.stockVal && canReapplyStartup) {
                WriteTcvInt(values, desired);
                v.applied = desired;
                Log("[batch-io] %s re-applied to %d after engine startup init", v.logName, desired);
            } else {
                v.ours = false;
                v.yielded = true;
                v.applied = 0;
                Log("[batch-io] %s changed externally to %d/%d: yielding",
                    v.logName, values[0], values[1]);
            }
        } else if (desired != v.applied) {
            WriteTcvInt(values, desired);
            v.applied = desired;
            Log("[batch-io] %s updated live to %d", v.logName, desired);
        }
    }
}

void BuildTargets(const Config& cfg, bool active, int32_t (&targets)[kBatchVarCount])
{
    targets[0] = (active && cfg.fxBatchAsync) ? 1 : 0;
    targets[1] = active ? cfg.fxBatchAsyncSize : 0;
    targets[2] = (active && cfg.fxEarlyScheduleAsync) ? 1 : 0;
    targets[3] = active ? cfg.niagaraTickBatchSize : 0;
    targets[4] = active ? cfg.particleManagerAsyncBatchSize : 0;
    targets[5] = active ? cfg.frustumCullPrimitivesPerTask : 0;
    targets[6] = active ? cfg.lumenScenePrimitivesPerTask : 0;
    targets[7] = active ? cfg.lumenSceneMeshCardsPerTask : 0;
    targets[8] = (active && ResolveVendorAutoBool(cfg.postProcessingPreferCompute, ActiveGpuInfo())) ? 1 : 0;
    targets[9] = (active && cfg.streamingAmortizeCpuToGpuCopy) ? 1 : 0;
    targets[10] = (active && cfg.shaderLibraryAsyncIoDontCache) ? 1 : 0;
    targets[11] = (active && cfg.pakCacheNewTrim) ? 1 : 0;
    targets[12] = (active && cfg.streamingPrestreamingRequests) ? 1 : 0;
    targets[13] = active ? cfg.maxPrecacheRequestsInFlight : 0;
    targets[14] = (active && cfg.shadowCsmCaching) ? 1 : 0;
}

}  // namespace

bool FindBatchStreamingTweaks()
{
    int found = 0;
    for (auto& v : g_batchVars) {
        EnsureBatchEntrySearched(v);
        if (v.addr) ++found;
    }
    Log("[batch-io] located %d/%zu batching & I/O CVars", found, kBatchVarCount);
    return found > 0;
}

void ApplyBatchStreamingTweaks(const Config& cfg, bool active)
{
    int32_t targets[kBatchVarCount]{};
    BuildTargets(cfg, active, targets);

    for (size_t i = 0; i < kBatchVarCount; ++i) {
        const bool wantActive = (targets[i] > 0 && targets[i] != g_batchVars[i].stockVal);
        if (wantActive && !g_batchVars[i].searched) {
            EnsureBatchEntrySearched(g_batchVars[i]);
        }
        ApplyOneBatchVar(g_batchVars[i], targets[i]);
    }
}

#ifdef S2PF_SELFTEST
size_t BatchStreamingTweaksFoundCountForTest()
{
    size_t n = 0;
    for (const auto& v : g_batchVars) {
        if (v.addr) ++n;
    }
    return n;
}

bool BatchStreamingTweaksVerifyDynamicForTest(const GameModule& game)
{
    for (size_t i = 0; i < kBatchVarCount; ++i) {
        const auto& v = g_batchVars[i];
        const size_t sz = (v.kind == BatchKind::RefInt) ? sizeof(LONG) : sizeof(void*);
        if (!v.addr || !game.data.Contains(v.addr, sz)) return false;
        for (size_t j = 0; j < i; ++j) {
            if (g_batchVars[j].addr == v.addr) return false;
        }
        if (v.kind == BatchKind::RefInt) {
            if (!v.ours || *static_cast<const volatile LONG*>(v.addr) != v.applied || v.applied == v.stockVal) return false;
        }
    }
    return true;
}

bool BatchStreamingTweaksVerifyRestoredForTest()
{
    for (const auto& v : g_batchVars) {
        if (v.ours) return false;
        if (v.kind == BatchKind::RefInt) {
            if (*static_cast<const volatile LONG*>(v.addr) != v.stockVal) return false;
        }
    }
    return true;
}

bool BatchStreamingTweaksUnitTest()
{
    volatile LONG fxBatchAsyncVal = 0;
    volatile LONG fxBatchSizeVal = 32;
    int32_t earlySchedVals[2] = {0, 0};
    int32_t* volatile earlySchedSlot = earlySchedVals;
    int32_t ppComputeVals[2] = {0, 0};
    int32_t* volatile ppComputeSlot = ppComputeVals;

    BatchVar saved[kBatchVarCount]{};
    std::memcpy(saved, g_batchVars, sizeof(g_batchVars));
    const ULONGLONG savedInit = g_initTickMs;

    auto restoreState = [&]() {
        std::memcpy(g_batchVars, saved, sizeof(g_batchVars));
        g_initTickMs = savedInit;
        GpuInfoResetForTest();
    };

    for (auto& v : g_batchVars) {
        v.addr = nullptr;
        v.searched = true;
        v.ours = false;
        v.applied = 0;
        v.reportedOther = false;
        v.yielded = false;
    }
    // 0: RefInt (0->1), 1: RefInt (32->64 with live update), 2: TcvInt (0->1),
    // 8: TcvInt (vendor-auto PostProcessing.PreferCompute).
    g_batchVars[0].addr = const_cast<void*>(static_cast<const volatile void*>(&fxBatchAsyncVal));
    g_batchVars[1].addr = const_cast<void*>(static_cast<const volatile void*>(&fxBatchSizeVal));
    g_batchVars[2].addr = const_cast<void*>(static_cast<const volatile void*>(&earlySchedSlot));
    g_batchVars[8].addr = const_cast<void*>(static_cast<const volatile void*>(&ppComputeSlot));
    g_initTickMs = 0;

    // Default -1 with non-AMD (NVIDIA) must leave PostProcessing.PreferCompute at stock 0.
    GpuAdapterInfo nvInfo{};
    nvInfo.detected = true;
    nvInfo.vendor = GpuVendor::Nvidia;
    nvInfo.vendorId = 0x10DEu;
    GpuInfoSetForTest(nvInfo);

    Config testCfg{};
    ApplyBatchStreamingTweaks(testCfg, true);
    if (fxBatchAsyncVal != 1 || fxBatchSizeVal != 64 ||
        earlySchedVals[0] != 1 || earlySchedVals[1] != 1 ||
        ppComputeVals[0] != 0 || ppComputeVals[1] != 0) {
        restoreState();
        return false;
    }

    // Default -1 with AMD must enable PostProcessing.PreferCompute -> 1.
    GpuAdapterInfo amdInfo{};
    amdInfo.detected = true;
    amdInfo.vendor = GpuVendor::Amd;
    amdInfo.vendorId = 0x1002u;
    GpuInfoSetForTest(amdInfo);
    ApplyBatchStreamingTweaks(testCfg, true);
    if (ppComputeVals[0] != 1 || ppComputeVals[1] != 1) {
        restoreState();
        return false;
    }

    // Live update on integer batch size while owned.
    testCfg.fxBatchAsyncSize = 48;
    ApplyBatchStreamingTweaks(testCfg, true);
    if (fxBatchSizeVal != 48 || fxBatchAsyncVal != 1 || earlySchedVals[0] != 1) {
        restoreState();
        return false;
    }

    // External override on fxBatchAsyncVal must yield cleanly without disturbing other entries.
    fxBatchAsyncVal = 5;
    ApplyBatchStreamingTweaks(testCfg, true);
    if (fxBatchAsyncVal != 5 || fxBatchSizeVal != 48 || earlySchedVals[0] != 1) {
        restoreState();
        return false;
    }

    // Disable must keep externally overridden fxBatchAsyncVal=5 while restoring all others cleanly.
    ApplyBatchStreamingTweaks(testCfg, false);
    if (fxBatchAsyncVal != 5 || fxBatchSizeVal != 32 ||
        earlySchedVals[0] != 0 || earlySchedVals[1] != 0 ||
        ppComputeVals[0] != 0 || ppComputeVals[1] != 0) {
        restoreState();
        return false;
    }

    restoreState();
    return true;
}
#endif

}  // namespace s2pf

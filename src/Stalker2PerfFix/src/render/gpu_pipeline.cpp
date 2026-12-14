// Stage 3 GPU Pipeline, Shader Coherency & Pacing ([gpu-pipe]):
// Enables 10 verified stock-suboptimal zero-visual-loss GPU/rendering CVars plus
// 2 opt-in pacing/async controls in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
//   r.Lumen.RadianceCache.SortTraceTiles                                       RefInt  reg 0x03C53A70 -> var  data+0x0A154030 (reader 0x24B97E7)
//   r.SkinCache.RecomputeTangentsParallelDispatch                              RefInt  reg 0x03AC4692 -> var  data+0x0A22EED4 (reader 0x2578EA8)
//   r.DistanceFields.MergeUpdateBounds                                         RefBool reg 0x03AE8F9A -> var  data+0x0A131C48 (reader 0x25BCB9D)
//   r.GPUScene.SortGeneratedNaniteInstances                                    RefBool reg 0x03AE9841 -> var  data+0x0A133928 (reader 0x1F78C5A)
//   r.Nanite.FastVisBufferClear                                                TcvInt  reg 0x03AE61E5 -> slot data+0x0A1755D0 (1->2, reader 0x23C3AB6)
//   r.Shadow.Virtual.OnePassProjection.UseLightExtentToCollectShadowMaskBits   TcvBool reg 0x03CB171C -> slot data+0x0A1B9070 (reader 0x4E6A295)
//   r.Shadow.Virtual.DynamicHZB                                                TcvInt  reg 0x03CB005E -> slot data+0x0A1B6530 (reader 0x2903B1)
//   r.VolumetricCloud.RenderViews.UseExecutionFlowEarlyOut                     TcvBool reg 0x03A8287B -> slot data+0x0A1BBA38 (reader 0x2BAA73)
//   r.HairStrands.Visibility.ComputeRaster.Culling                             RefInt  reg 0x03C3A139 -> var  data+0x0A13CFA0 (reader 0x4C45193)
//   r.HairStrands.Visibility.TileCompaction                                    RefInt  reg 0x03C3A4DC -> var  data+0x0A13D128 (reader 0x4C44B5C)
//   r.GTSyncType (opt-in)                                                      TcvInt  reg 0x03B81E94 -> slot data+0x0A25DE78 (readers 0x51B6E8, 0x51BCE6)
//   r.FidelityFX.FI.AllowAsyncWorkloads (opt-in)                               TcvInt  reg 0x03B7F709 -> slot data+0x0B1853F8 (reader 0x76CD6EB)
#include "common.h"

#include <algorithm>
#include <cstring>

namespace s2pf {
namespace {

enum class PipeKind { RefInt, RefBool, TcvInt, TcvBool };

struct PipeVar {
    const char* logName;
    const wchar_t* cvarName;
    size_t nameBytes;
    PipeKind kind;
    int32_t stockVal;
    void* addr = nullptr;
    bool searched = false;
    bool ours = false;
    int32_t applied = 0;
    bool reportedOther = false;
    bool yielded = false;
};

constexpr wchar_t kLumenSortTraceTiles[] = L"r.Lumen.RadianceCache.SortTraceTiles";
constexpr wchar_t kSkinCacheParallelDispatch[] = L"r.SkinCache.RecomputeTangentsParallelDispatch";
constexpr wchar_t kDistanceFieldsMergeBounds[] = L"r.DistanceFields.MergeUpdateBounds";
constexpr wchar_t kGpuSceneSortGenNanite[] = L"r.GPUScene.SortGeneratedNaniteInstances";
constexpr wchar_t kNaniteFastVisClear[] = L"r.Nanite.FastVisBufferClear";
constexpr wchar_t kVsmUseLightExtent[] = L"r.Shadow.Virtual.OnePassProjection.UseLightExtentToCollectShadowMaskBits";
constexpr wchar_t kVsmDynamicHzb[] = L"r.Shadow.Virtual.DynamicHZB";
constexpr wchar_t kCloudEarlyOut[] = L"r.VolumetricCloud.RenderViews.UseExecutionFlowEarlyOut";
constexpr wchar_t kHairComputeRasterCull[] = L"r.HairStrands.Visibility.ComputeRaster.Culling";
constexpr wchar_t kHairTileCompaction[] = L"r.HairStrands.Visibility.TileCompaction";
constexpr wchar_t kGtSyncType[] = L"r.GTSyncType";
constexpr wchar_t kFfxFiAllowAsync[] = L"r.FidelityFX.FI.AllowAsyncWorkloads";

PipeVar g_pipeVars[] = {
    {"Lumen.SortTraceTiles", kLumenSortTraceTiles, sizeof(kLumenSortTraceTiles), PipeKind::RefInt, 0},
    {"SkinCache.ParallelDispatch", kSkinCacheParallelDispatch, sizeof(kSkinCacheParallelDispatch), PipeKind::RefInt, 0},
    {"DistanceFields.MergeUpdateBounds", kDistanceFieldsMergeBounds, sizeof(kDistanceFieldsMergeBounds), PipeKind::RefBool, 0},
    {"GPUScene.SortGenNanite", kGpuSceneSortGenNanite, sizeof(kGpuSceneSortGenNanite), PipeKind::RefBool, 0},
    {"Nanite.FastVisBufferClear", kNaniteFastVisClear, sizeof(kNaniteFastVisClear), PipeKind::TcvInt, 1},
    {"VSM.UseLightExtentMask", kVsmUseLightExtent, sizeof(kVsmUseLightExtent), PipeKind::TcvBool, 0},
    {"VSM.DynamicHZB", kVsmDynamicHzb, sizeof(kVsmDynamicHzb), PipeKind::TcvInt, 0},
    {"VolumetricCloud.EarlyOut", kCloudEarlyOut, sizeof(kCloudEarlyOut), PipeKind::TcvBool, 0},
    {"Hair.ComputeRasterCulling", kHairComputeRasterCull, sizeof(kHairComputeRasterCull), PipeKind::RefInt, 0},
    {"Hair.TileCompaction", kHairTileCompaction, sizeof(kHairTileCompaction), PipeKind::RefInt, 0},
    {"Engine.GTSyncType", kGtSyncType, sizeof(kGtSyncType), PipeKind::TcvInt, 0},
    {"FidelityFX.FI.AllowAsync", kFfxFiAllowAsync, sizeof(kFfxFiAllowAsync), PipeKind::TcvInt, 0},
};

constexpr size_t kPipeVarCount = sizeof(g_pipeVars) / sizeof(g_pipeVars[0]);

constexpr char kRegCvarRef[] =
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 05 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "E8 ?? ?? ?? ??";
constexpr char kRegTcv[] =
    "48 8D 0D ?? ?? ?? ?? "
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "48 8D ?? 24 ?? "
    "49 89 ?? "
    "E8 ?? ?? ?? ??";
constexpr char kRegTcvDirectR8[] =
    "48 8D 0D ?? ?? ?? ?? "
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "4C 8D 44 24 ?? "
    "E8 ?? ?? ?? ??";

constexpr char kCtorRefInt[] = "FF 50 38";
constexpr char kCtorRefBool[] = "FF 50 40";
constexpr char kCtorAsIntStore[] = "FF 50 68 48 89 46 10";
constexpr char kCtorAsBoolStore[] = "FF 50 60 48 89 46 10";

constexpr char kReadCmpDwordZero[] = "83 3D ?? ?? ?? ?? 00";
constexpr char kReadMovEax[] = "8B 05 ?? ?? ?? ??";
constexpr char kReadCmpByteZero[] = "80 3D ?? ?? ?? ?? 00";
constexpr char kReadMovRax[] = "48 8B 05 ?? ?? ?? ??";
constexpr char kReadMovRcx[] = "48 8B 0D ?? ?? ?? ??";
constexpr char kReadMovRdx[] = "48 8B 15 ?? ?? ?? ??";
constexpr char kReadMovRsi[] = "48 8B 35 ?? ?? ?? ??";
constexpr char kReadMovRdi[] = "48 8B 3D ?? ?? ?? ??";
constexpr char kReadMovR14[] = "4C 8B 35 ?? ?? ?? ??";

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
           !FindRipRefs(game.text, kReadMovEax, 2, 6, varAddr, 1).empty();
}

bool HasRefBoolReader(const GameModule& game, const uint8_t* varAddr)
{
    return !FindRipRefs(game.text, kReadCmpByteZero, 2, 7, varAddr, 1).empty();
}

bool HasTcvReader(const GameModule& game, const uint8_t* slotAddr)
{
    return !FindRipRefs(game.text, kReadMovRax, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRcx, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRdx, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRsi, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRdi, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovR14, 3, 7, slotAddr, 1).empty();
}

bool FindOnePipeVar(const GameModule& game, PipeVar& v)
{
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, v.cvarName, v.nameBytes);
    if (!namePtr) {
        Log("[gpu-pipe] %s name not found uniquely: disabled", v.logName);
        return false;
    }

    if (v.kind == PipeKind::RefInt || v.kind == PipeKind::RefBool) {
        const auto regHits = FindRipRefs(game.text, kRegCvarRef, 3, 7, namePtr, 8);
        if (regHits.size() != 1) {
            Log("[gpu-pipe] %s Ref reg matched %zu times: disabled", v.logName, regHits.size());
            return false;
        }
        uint8_t* const site = regHits[0];
        uint8_t* const varAddr = RipTarget(site + 7, 3, 7);
        uint8_t* const ctor = RipTarget(site + 21, 1, 5);
        const size_t valSize = (v.kind == PipeKind::RefInt) ? sizeof(int32_t) : sizeof(uint8_t);
        if (v.kind == PipeKind::RefInt && (reinterpret_cast<uintptr_t>(varAddr) & 3u) != 0) {
            Log("[gpu-pipe] %s RefInt var misaligned: disabled", v.logName);
            return false;
        }
        if (!game.data.Contains(varAddr, valSize) || !game.text.Contains(ctor, 0x60)) {
            Log("[gpu-pipe] %s Ref pointers out of range: disabled", v.logName);
            return false;
        }

        const Section ctorWindow{ctor, (std::min)(ctor + 0x60, game.text.end)};
        const char* const ctorSig = (v.kind == PipeKind::RefInt) ? kCtorRefInt : kCtorRefBool;
        if (FindPatternAll(ctorWindow, ctorSig, 4).size() != 1) {
            Log("[gpu-pipe] %s ctor vtable mismatch: disabled", v.logName);
            return false;
        }

        const bool hasReader = (v.kind == PipeKind::RefInt) ? HasRefIntReader(game, varAddr)
                                                            : HasRefBoolReader(game, varAddr);
        if (!hasReader) {
            Log("[gpu-pipe] %s has 0 .text readers at data+0x%zX: disabled",
                v.logName, static_cast<size_t>(varAddr - game.base));
            return false;
        }

        v.addr = varAddr;
        return true;
    }

    auto regHits = FindRipRefs(game.text, kRegTcv, 10, 14, namePtr, 8);
    size_t ctorCallOffset = 29;
    if (regHits.empty()) {
        regHits = FindRipRefs(game.text, kRegTcvDirectR8, 10, 14, namePtr, 8);
        ctorCallOffset = 26;
    }
    if (regHits.size() != 1) {
        Log("[gpu-pipe] %s TCV reg matched %zu times: disabled", v.logName, regHits.size());
        return false;
    }

    uint8_t* const site = regHits[0];
    uint8_t* const autoVar = RipTarget(site, 3, 7);
    uint8_t* const ctor = RipTarget(site + ctorCallOffset, 1, 5);
    uint8_t* const slotAddr = autoVar + 0x10;
    if ((reinterpret_cast<uintptr_t>(autoVar) & 7u) != 0 ||
        !game.data.Contains(slotAddr, sizeof(void*)) ||
        !game.text.Contains(ctor, 0x80)) {
        Log("[gpu-pipe] %s TCV pointers out of range: disabled", v.logName);
        return false;
    }

    const Section ctorWindow{ctor, (std::min)(ctor + 0x80, game.text.end)};
    const char* const ctorSig = (v.kind == PipeKind::TcvInt) ? kCtorAsIntStore : kCtorAsBoolStore;
    if (FindPatternAll(ctorWindow, ctorSig, 4).size() != 1) {
        Log("[gpu-pipe] %s ctor vtable store mismatch: disabled", v.logName);
        return false;
    }

    if (!HasTcvReader(game, slotAddr)) {
        Log("[gpu-pipe] %s has 0 .text readers at data+0x%zX: disabled",
            v.logName, static_cast<size_t>(slotAddr - game.base));
        return false;
    }

    v.addr = slotAddr;
    return true;
}

void EnsurePipeEntrySearched(PipeVar& v)
{
    if (v.searched) return;
    v.searched = true;
    if (g_initTickMs == 0) g_initTickMs = GetTickCount64();
    if (FindOnePipeVar(Game(), v)) {
        Log("[gpu-pipe] located %s at data+0x%zX",
            v.logName, static_cast<size_t>(static_cast<uint8_t*>(v.addr) - Game().base));
    }
}

void WriteRefBool(volatile uint8_t* slot, uint8_t val)
{
    *slot = val;
    MemoryBarrier();
}

void WriteTcvInt(int32_t* values, int32_t val)
{
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&values[0]), val);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&values[1]), val);
}

void WriteTcvBool(volatile uint8_t* values, uint8_t val)
{
    values[0] = val;
    values[1] = val;
    MemoryBarrier();
}

void ApplyOnePipeVar(PipeVar& v, bool enabled, int targetVal)
{
    if (!v.addr) return;
    if (!enabled) v.yielded = false;

    const bool canReapplyStartup = (g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs);

    if (v.kind == PipeKind::RefInt) {
        auto* const slot = static_cast<volatile LONG*>(v.addr);
        const LONG cur = *slot;
        if (!enabled) {
            if (v.ours) {
                v.ours = false;
                if (cur == v.applied) {
                    InterlockedExchange(slot, v.stockVal);
                    v.applied = 0;
                    Log("[gpu-pipe] %s restored to %d", v.logName, v.stockVal);
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (cur == v.stockVal) {
                InterlockedExchange(slot, targetVal);
                v.ours = true;
                v.applied = targetVal;
                Log("[gpu-pipe] %s set to %d (was %d)", v.logName, targetVal, v.stockVal);
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[gpu-pipe] %s is already %ld (external config): left untouched", v.logName, cur);
            }
        } else if (v.ours) {
            if (cur != v.applied) {
                if (cur == v.stockVal && canReapplyStartup) {
                    InterlockedExchange(slot, targetVal);
                    v.applied = targetVal;
                    Log("[gpu-pipe] %s re-applied to %d after engine startup init", v.logName, targetVal);
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[gpu-pipe] %s changed externally to %ld: yielding", v.logName, cur);
                }
            } else if (targetVal != v.applied) {
                InterlockedExchange(slot, targetVal);
                v.applied = targetVal;
                Log("[gpu-pipe] %s updated to %d", v.logName, targetVal);
            }
        }
        return;
    }

    if (v.kind == PipeKind::RefBool) {
        auto* const slot = static_cast<volatile uint8_t*>(v.addr);
        const uint8_t cur = *slot;
        const uint8_t stockB = static_cast<uint8_t>(v.stockVal != 0 ? 1 : 0);
        const uint8_t targetB = static_cast<uint8_t>(targetVal != 0 ? 1 : 0);
        if (!enabled) {
            if (v.ours) {
                v.ours = false;
                if (cur == static_cast<uint8_t>(v.applied)) {
                    WriteRefBool(slot, stockB);
                    v.applied = 0;
                    Log("[gpu-pipe] %s restored to %u", v.logName, static_cast<unsigned>(stockB));
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (cur == stockB) {
                WriteRefBool(slot, targetB);
                v.ours = true;
                v.applied = targetB;
                Log("[gpu-pipe] %s set to %u (was %u)",
                    v.logName, static_cast<unsigned>(targetB), static_cast<unsigned>(stockB));
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[gpu-pipe] %s is already %u (external config): left untouched",
                    v.logName, static_cast<unsigned>(cur));
            }
        } else if (v.ours) {
            if (cur != static_cast<uint8_t>(v.applied)) {
                if (cur == stockB && canReapplyStartup) {
                    WriteRefBool(slot, targetB);
                    v.applied = targetB;
                    Log("[gpu-pipe] %s re-applied to %u after engine startup init",
                        v.logName, static_cast<unsigned>(targetB));
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[gpu-pipe] %s changed externally to %u: yielding",
                        v.logName, static_cast<unsigned>(cur));
                }
            } else if (static_cast<int32_t>(targetB) != v.applied) {
                WriteRefBool(slot, targetB);
                v.applied = targetB;
                Log("[gpu-pipe] %s updated to %u", v.logName, static_cast<unsigned>(targetB));
            }
        }
        return;
    }

    if (v.kind == PipeKind::TcvInt) {
        int32_t* const values = *static_cast<int32_t* volatile*>(v.addr);
        if (!values) return;
        if (!enabled) {
            if (v.ours) {
                v.ours = false;
                if (values[0] == v.applied && values[1] == v.applied) {
                    WriteTcvInt(values, v.stockVal);
                    v.applied = 0;
                    Log("[gpu-pipe] %s restored to %d", v.logName, v.stockVal);
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (values[0] == v.stockVal && values[1] == v.stockVal) {
                WriteTcvInt(values, targetVal);
                v.ours = true;
                v.applied = targetVal;
                Log("[gpu-pipe] %s set to %d (was %d)", v.logName, targetVal, v.stockVal);
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[gpu-pipe] %s is already %d/%d (external config): left untouched",
                    v.logName, values[0], values[1]);
            }
        } else if (v.ours) {
            if (values[0] != v.applied || values[1] != v.applied) {
                if (values[0] == v.stockVal && values[1] == v.stockVal && canReapplyStartup) {
                    WriteTcvInt(values, targetVal);
                    v.applied = targetVal;
                    Log("[gpu-pipe] %s re-applied to %d after engine startup init", v.logName, targetVal);
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[gpu-pipe] %s changed externally to %d/%d: yielding",
                        v.logName, values[0], values[1]);
                }
            } else if (targetVal != v.applied) {
                WriteTcvInt(values, targetVal);
                v.applied = targetVal;
                Log("[gpu-pipe] %s updated to %d", v.logName, targetVal);
            }
        }
        return;
    }

    volatile uint8_t* const values = *static_cast<uint8_t* volatile*>(v.addr);
    if (!values) return;
    const uint8_t stockB = static_cast<uint8_t>(v.stockVal != 0 ? 1 : 0);
    const uint8_t targetB = static_cast<uint8_t>(targetVal != 0 ? 1 : 0);
    const uint8_t v0 = values[0];
    const uint8_t v1 = values[1];
    if (!enabled) {
        if (v.ours) {
            v.ours = false;
            if (v0 == static_cast<uint8_t>(v.applied) && v1 == static_cast<uint8_t>(v.applied)) {
                WriteTcvBool(values, stockB);
                v.applied = 0;
                Log("[gpu-pipe] %s restored to %u", v.logName, static_cast<unsigned>(stockB));
            }
        }
        return;
    }
    if (!v.ours && !v.yielded) {
        if (v0 == stockB && v1 == stockB) {
            WriteTcvBool(values, targetB);
            v.ours = true;
            v.applied = targetB;
            Log("[gpu-pipe] %s set to %u (was %u)",
                v.logName, static_cast<unsigned>(targetB), static_cast<unsigned>(stockB));
        } else if (!v.reportedOther) {
            v.reportedOther = true;
            Log("[gpu-pipe] %s is already %u/%u (external config): left untouched",
                v.logName, static_cast<unsigned>(v0), static_cast<unsigned>(v1));
        }
    } else if (v.ours) {
        if (v0 != static_cast<uint8_t>(v.applied) || v1 != static_cast<uint8_t>(v.applied)) {
            if (v0 == stockB && v1 == stockB && canReapplyStartup) {
                WriteTcvBool(values, targetB);
                v.applied = targetB;
                Log("[gpu-pipe] %s re-applied to %u after engine startup init",
                    v.logName, static_cast<unsigned>(targetB));
            } else {
                v.ours = false;
                v.yielded = true;
                v.applied = 0;
                Log("[gpu-pipe] %s changed externally to %u/%u: yielding",
                    v.logName, static_cast<unsigned>(v0), static_cast<unsigned>(v1));
            }
        } else if (static_cast<int32_t>(targetB) != v.applied) {
            WriteTcvBool(values, targetB);
            v.applied = targetB;
            Log("[gpu-pipe] %s updated to %u", v.logName, static_cast<unsigned>(targetB));
        }
    }
}

}  // namespace

bool FindGpuPipeline()
{
    int found = 0;
    for (auto& v : g_pipeVars) {
        EnsurePipeEntrySearched(v);
        if (v.addr) ++found;
    }
    Log("[gpu-pipe] located %d/%zu GPU pipeline CVars", found, kPipeVarCount);
    return found > 0;
}

void ApplyGpuPipeline(
    bool lumenSortTraceTiles, bool skinCacheParallelDispatch,
    bool distanceFieldMergeUpdateBounds, bool sortGeneratedNaniteInstances,
    bool naniteTileVisBufferClear, bool vsmLightExtentShadowMask,
    bool vsmDynamicHzb, bool cloudExecutionFlowEarlyOut,
    bool hairComputeRasterCulling, bool hairVisibilityTileCompaction,
    int gameThreadSyncType, bool fidelityFxFiAsyncWorkloads)
{
    const bool enabled[kPipeVarCount] = {
        lumenSortTraceTiles,
        skinCacheParallelDispatch,
        distanceFieldMergeUpdateBounds,
        sortGeneratedNaniteInstances,
        naniteTileVisBufferClear,
        vsmLightExtentShadowMask,
        vsmDynamicHzb,
        cloudExecutionFlowEarlyOut,
        hairComputeRasterCulling,
        hairVisibilityTileCompaction,
        gameThreadSyncType > 0,
        fidelityFxFiAsyncWorkloads,
    };
    const int targets[kPipeVarCount] = {
        1, 1, 1, 1, 2, 1, 1, 1, 1, 1, gameThreadSyncType, 1,
    };

    for (size_t i = 0; i < kPipeVarCount; ++i) {
        if (enabled[i] && !g_pipeVars[i].searched) {
            EnsurePipeEntrySearched(g_pipeVars[i]);
        }
        ApplyOnePipeVar(g_pipeVars[i], enabled[i], targets[i]);
    }
}

#ifdef S2PF_SELFTEST
size_t GpuPipelineFoundCountForTest()
{
    size_t n = 0;
    for (const auto& v : g_pipeVars) {
        if (v.addr) ++n;
    }
    return n;
}

bool GpuPipelineVerifyDynamicForTest(const GameModule& game)
{
    for (size_t i = 0; i < kPipeVarCount; ++i) {
        const auto& v = g_pipeVars[i];
        const size_t sz = (v.kind == PipeKind::RefBool) ? sizeof(uint8_t)
                          : (v.kind == PipeKind::RefInt) ? sizeof(LONG)
                                                         : sizeof(void*);
        if (!v.addr || !game.data.Contains(v.addr, sz)) return false;
        for (size_t j = 0; j < i; ++j) {
            if (g_pipeVars[j].addr == v.addr) return false;
        }
        if (v.kind == PipeKind::RefInt) {
            if (!v.ours || *static_cast<const volatile LONG*>(v.addr) != v.applied || v.applied == v.stockVal) return false;
        } else if (v.kind == PipeKind::RefBool) {
            if (!v.ours ||
                *static_cast<const volatile uint8_t*>(v.addr) != static_cast<uint8_t>(v.applied) ||
                v.applied == v.stockVal) {
                return false;
            }
        }
    }
    return true;
}

bool GpuPipelineVerifyRestoredForTest()
{
    for (const auto& v : g_pipeVars) {
        if (v.ours) return false;
        if (v.kind == PipeKind::RefInt) {
            if (*static_cast<const volatile LONG*>(v.addr) != v.stockVal) return false;
        } else if (v.kind == PipeKind::RefBool) {
            if (*static_cast<const volatile uint8_t*>(v.addr) != static_cast<uint8_t>(v.stockVal != 0 ? 1 : 0)) {
                return false;
            }
        }
    }
    return true;
}

bool GpuPipelineUnitTest()
{
    volatile LONG refIntVal = 0;
    uint8_t refBoolBuf[4] = {0, 0xAA, 0xBB, 0xCC};
    int32_t visClearVals[2] = {1, 1};
    int32_t* volatile visClearSlot = visClearVals;
    uint8_t tcvBoolBuf[4] = {0, 0, 0xAA, 0xBB};
    uint8_t* volatile tcvBoolSlot = tcvBoolBuf;
    int32_t syncTypeVals[2] = {0, 0};
    int32_t* volatile syncTypeSlot = syncTypeVals;

    PipeVar saved[kPipeVarCount]{};
    std::memcpy(saved, g_pipeVars, sizeof(g_pipeVars));
    const ULONGLONG savedInit = g_initTickMs;

    auto restoreState = [&]() {
        std::memcpy(g_pipeVars, saved, sizeof(g_pipeVars));
        g_initTickMs = savedInit;
    };

    for (auto& v : g_pipeVars) {
        v.addr = nullptr;
        v.searched = true;
        v.ours = false;
        v.applied = 0;
        v.reportedOther = false;
        v.yielded = false;
    }
    // Entry 0 = RefInt (0->1->0), Entry 2 = RefBool (0->1->0), Entry 4 = TcvInt (1->2->1),
    // Entry 5 = TcvBool (0->1->0), Entry 10 = TcvInt live update & external yield (0->1->2).
    g_pipeVars[0].addr = const_cast<void*>(static_cast<const volatile void*>(&refIntVal));
    g_pipeVars[2].addr = const_cast<void*>(static_cast<const volatile void*>(refBoolBuf));
    g_pipeVars[4].addr = const_cast<void*>(static_cast<const volatile void*>(&visClearSlot));
    g_pipeVars[5].addr = const_cast<void*>(static_cast<const volatile void*>(&tcvBoolSlot));
    g_pipeVars[10].addr = const_cast<void*>(static_cast<const volatile void*>(&syncTypeSlot));
    g_initTickMs = 0;

    ApplyGpuPipeline(true, false, true, false, true, true, false, false, false, false, 1, false);
    if (refIntVal != 1 || refBoolBuf[0] != 1 ||
        refBoolBuf[1] != 0xAA || refBoolBuf[2] != 0xBB || refBoolBuf[3] != 0xCC ||
        visClearVals[0] != 2 || visClearVals[1] != 2 ||
        tcvBoolBuf[0] != 1 || tcvBoolBuf[1] != 1 || tcvBoolBuf[2] != 0xAA || tcvBoolBuf[3] != 0xBB ||
        syncTypeVals[0] != 1 || syncTypeVals[1] != 1) {
        restoreState();
        return false;
    }

    // Live update GTSyncType from 1 -> 2.
    ApplyGpuPipeline(true, false, true, false, true, true, false, false, false, false, 2, false);
    if (syncTypeVals[0] != 2 || syncTypeVals[1] != 2) {
        restoreState();
        return false;
    }

    // External override on GTSyncType must yield cleanly without disturbing other entries.
    syncTypeVals[0] = 0;
    syncTypeVals[1] = 0;
    ApplyGpuPipeline(true, false, true, false, true, true, false, false, false, false, 2, false);
    if (syncTypeVals[0] != 0 || syncTypeVals[1] != 0 || refIntVal != 1 || visClearVals[0] != 2 || tcvBoolBuf[0] != 1) {
        restoreState();
        return false;
    }

    // Disable must restore RefInt (0), RefBool (0), FastVis (1), TcvBool (0) and keep yielded GTSyncType untouched.
    syncTypeVals[0] = 5;
    syncTypeVals[1] = 5;
    ApplyGpuPipeline(false, false, false, false, false, false, false, false, false, false, 0, false);
    if (refIntVal != 0 || refBoolBuf[0] != 0 ||
        refBoolBuf[1] != 0xAA || refBoolBuf[2] != 0xBB || refBoolBuf[3] != 0xCC ||
        visClearVals[0] != 1 || visClearVals[1] != 1 ||
        tcvBoolBuf[0] != 0 || tcvBoolBuf[1] != 0 || tcvBoolBuf[2] != 0xAA || tcvBoolBuf[3] != 0xBB ||
        syncTypeVals[0] != 5 || syncTypeVals[1] != 5) {
        restoreState();
        return false;
    }

    restoreState();
    return true;
}
#endif

}  // namespace s2pf

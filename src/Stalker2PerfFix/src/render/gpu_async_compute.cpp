// GpuAsyncCompute ([gpu-async], GPU.GpuAsyncCompute / CustomDepthFastClear / HzbOcclusion):
// Opt-in GPU CVars (all 0 by default; GpuAsyncCompute=1 regressed -10% FPS on RX 580X WDDM,
// and HzbOcclusion=1 replaces HW occlusion queries with conservative HZB occlusion).
// Searches each group lazily only when enabled in INI to avoid startup scan overhead.
//
// Verified disassembly in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
//   [AsyncCompute]
//     r.Nanite.AsyncComputeMainPassCullingAndBinning       TcvBool reg 0x03AE6618 -> slot data+0x0A1757A8 (reader 0x02487B33)
//     r.SceneDepthHZBAsyncCompute                          TcvInt  reg 0x0306C610 -> slot data+0x0A129DF0 (reader 0x00242213)
//     r.Shadow.Virtual.OnePassProjection.AsyncCompute      TcvBool reg 0x03CA1721 -> slot data+0x0A1ADC98 (reader 0x002D39FD)
//     r.Shadow.Virtual.Projection.Directional.AsyncCompute TcvBool reg 0x03CA1756 -> slot data+0x0A1ADCB0 (reader 0x002D3F8B)
//     r.LumenScene.SurfaceCache.Nanite.AsyncRasterization  TcvInt  reg 0x03C6971A -> slot data+0x0A1606A0 (reader 0x02519CC5)
//     r.Lumen.TranslucencyReflections.FrontLayer.AsyncCompute TcvBool reg 0x0306C790 -> slot data+0x0A129E98 (reader 0x00242D08)
//     r.VolumetricFog.AsyncCompute                         TcvBool reg 0x0306C75A -> slot data+0x0A129E80 (reader 0x0024354C)
//     r.VolumetricRenderTarget.PreferAsyncCompute          TcvInt  reg 0x03A83FB0 -> slot data+0x0A1BE598 (reader 0x0024CBAD)
//     r.DFShadowAsyncCompute                               RefInt  reg 0x03C212B8 -> var  data+0x0A130E1C (reader 0x00257229)
//     r.EnableAsyncComputeTranslucencyLightingVolumeClear  RefInt  reg 0x0306C479 -> var  data+0x0A129D20 (reader 0x002429AE)
//   [CustomDepthFastClear]
//     r.CustomDepthEnableFastClear                         TcvBool reg 0x0306C014 -> slot data+0x0A1293C8 (reader 0x002B9D55)
//   [HzbOcclusion]
//     r.HZBOcclusion                                       RefInt  reg 0x03B9A72A -> var  data+0x0A19D428 (reader 0x00417195)
#include "common.h"

#include <algorithm>
#include <cstring>

namespace s2pf {
namespace {

enum class VarKind { TcvInt, TcvBool, RefInt };
enum class VarGroup { AsyncCompute, CustomDepthFastClear, HzbOcclusion };

struct GpuVar {
    const char* logName;
    const wchar_t* cvarName;
    size_t nameBytes;
    VarKind kind;
    VarGroup group;
    void* addr = nullptr;  // int32_t* volatile* for TcvInt, uint8_t* volatile* for TcvBool, volatile LONG* for RefInt
    bool ours = false;
    bool reportedOther = false;
    bool yielded = false;
};

constexpr wchar_t kNaniteCullBin[] = L"r.Nanite.AsyncComputeMainPassCullingAndBinning";
constexpr wchar_t kSceneDepthHzb[] = L"r.SceneDepthHZBAsyncCompute";
constexpr wchar_t kVsmOnePass[] = L"r.Shadow.Virtual.OnePassProjection.AsyncCompute";
constexpr wchar_t kVsmDirectional[] = L"r.Shadow.Virtual.Projection.Directional.AsyncCompute";
constexpr wchar_t kLumenNaniteRast[] = L"r.LumenScene.SurfaceCache.Nanite.AsyncRasterization";
constexpr wchar_t kLumenTranslucency[] = L"r.Lumen.TranslucencyReflections.FrontLayer.AsyncCompute";
constexpr wchar_t kVolumetricFog[] = L"r.VolumetricFog.AsyncCompute";
constexpr wchar_t kVolumetricRt[] = L"r.VolumetricRenderTarget.PreferAsyncCompute";
constexpr wchar_t kDfShadow[] = L"r.DFShadowAsyncCompute";
constexpr wchar_t kTranslucencyClear[] = L"r.EnableAsyncComputeTranslucencyLightingVolumeClear";
constexpr wchar_t kCustomDepthFastClear[] = L"r.CustomDepthEnableFastClear";
constexpr wchar_t kHzbOcclusion[] = L"r.HZBOcclusion";

GpuVar g_vars[] = {
    {"Nanite.AsyncComputeCullBin", kNaniteCullBin, sizeof(kNaniteCullBin), VarKind::TcvBool, VarGroup::AsyncCompute},
    {"SceneDepthHZBAsyncCompute", kSceneDepthHzb, sizeof(kSceneDepthHzb), VarKind::TcvInt, VarGroup::AsyncCompute},
    {"VSM.OnePassAsyncCompute", kVsmOnePass, sizeof(kVsmOnePass), VarKind::TcvBool, VarGroup::AsyncCompute},
    {"VSM.DirectionalAsyncCompute", kVsmDirectional, sizeof(kVsmDirectional), VarKind::TcvBool, VarGroup::AsyncCompute},
    {"Lumen.NaniteAsyncRaster", kLumenNaniteRast, sizeof(kLumenNaniteRast), VarKind::TcvInt, VarGroup::AsyncCompute},
    {"Lumen.FrontLayerAsyncCompute", kLumenTranslucency, sizeof(kLumenTranslucency), VarKind::TcvBool, VarGroup::AsyncCompute},
    {"VolumetricFog.AsyncCompute", kVolumetricFog, sizeof(kVolumetricFog), VarKind::TcvBool, VarGroup::AsyncCompute},
    {"VolumetricRT.PreferAsync", kVolumetricRt, sizeof(kVolumetricRt), VarKind::TcvInt, VarGroup::AsyncCompute},
    {"DFShadowAsyncCompute", kDfShadow, sizeof(kDfShadow), VarKind::RefInt, VarGroup::AsyncCompute},
    {"TranslucencyClearAsync", kTranslucencyClear, sizeof(kTranslucencyClear), VarKind::RefInt, VarGroup::AsyncCompute},
    {"CustomDepthEnableFastClear", kCustomDepthFastClear, sizeof(kCustomDepthFastClear), VarKind::TcvBool, VarGroup::CustomDepthFastClear},
    {"HZBOcclusion", kHzbOcclusion, sizeof(kHzbOcclusion), VarKind::RefInt, VarGroup::HzbOcclusion},
};

constexpr char kRegTcv[] =
    "48 8D 0D ?? ?? ?? ?? "
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "48 8D ?? 24 ?? "
    "49 89 ?? "
    "E8 ?? ?? ?? ??";
constexpr char kRegCvarRef[] =
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 05 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "E8 ?? ?? ?? ??";

constexpr char kCtorAsIntStore[] = "FF 50 68 48 89 46 10";
constexpr char kCtorAsBoolStore[] = "FF 50 60 48 89 46 10";

constexpr char kReadMovRax[] = "48 8B 05 ?? ?? ?? ??";
constexpr char kReadMovRcx[] = "48 8B 0D ?? ?? ?? ??";
constexpr char kReadMovRdx[] = "48 8B 15 ?? ?? ?? ??";
constexpr char kReadMovRbx[] = "48 8B 1D ?? ?? ?? ??";
constexpr char kReadCmpZero[] = "83 3D ?? ?? ?? ?? 00";
constexpr char kReadMovR8d[] = "44 8B 05 ?? ?? ?? ??";

bool g_groupSearched[3] = {false, false, false};
ULONGLONG g_initTickMs = 0;

size_t GroupIndex(VarGroup g)
{
    if (g == VarGroup::AsyncCompute) return 0u;
    if (g == VarGroup::CustomDepthFastClear) return 1u;
    return 2u;
}

const char* GroupName(VarGroup g)
{
    if (g == VarGroup::AsyncCompute) return "async";
    if (g == VarGroup::CustomDepthFastClear) return "fastclear";
    return "hzb";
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

bool HasTcvReader(const GameModule& game, const uint8_t* slotAddr)
{
    return !FindRipRefs(game.text, kReadMovRax, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRcx, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRdx, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRbx, 3, 7, slotAddr, 1).empty();
}

bool HasRefReader(const GameModule& game, const uint8_t* varAddr)
{
    return !FindRipRefs(game.text, kReadCmpZero, 2, 7, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovR8d, 3, 7, varAddr, 1).empty();
}

bool FindOneGpuVar(const GameModule& game, GpuVar& v)
{
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, v.cvarName, v.nameBytes);
    if (!namePtr) {
        Log("[gpu-async] %s name not found uniquely: disabled", v.logName);
        return false;
    }

    if (v.kind == VarKind::RefInt) {
        const auto regHits = FindRipRefs(game.text, kRegCvarRef, 3, 7, namePtr, 8);
        if (regHits.size() != 1) {
            Log("[gpu-async] %s Ref reg matched %zu times: disabled", v.logName, regHits.size());
            return false;
        }
        uint8_t* const varAddr = RipTarget(regHits[0] + 7, 3, 7);
        if ((reinterpret_cast<uintptr_t>(varAddr) & 3u) != 0 || !game.data.Contains(varAddr, sizeof(int32_t))) {
            Log("[gpu-async] %s Ref var out of .data range: disabled", v.logName);
            return false;
        }
        if (!HasRefReader(game, varAddr)) {
            Log("[gpu-async] %s Ref var has 0 .text readers at data+0x%zX: disabled",
                v.logName, static_cast<size_t>(varAddr - game.base));
            return false;
        }
        v.addr = varAddr;
        return true;
    }

    const auto regHits = FindRipRefs(game.text, kRegTcv, 10, 14, namePtr, 8);
    if (regHits.size() != 1) {
        Log("[gpu-async] %s TCV reg matched %zu times: disabled", v.logName, regHits.size());
        return false;
    }
    uint8_t* const site = regHits[0];
    uint8_t* const autoVar = RipTarget(site, 3, 7);
    uint8_t* const ctor = RipTarget(site + 29, 1, 5);
    uint8_t* const slotAddr = autoVar + 0x10;
    if ((reinterpret_cast<uintptr_t>(autoVar) & 7u) != 0 ||
        !game.data.Contains(slotAddr, sizeof(void*)) ||
        !game.text.Contains(ctor, 0x80)) {
        Log("[gpu-async] %s TCV pointers out of range: disabled", v.logName);
        return false;
    }

    const Section ctorWindow{ctor, (std::min)(ctor + 0x80, game.text.end)};
    const char* const ctorSig = (v.kind == VarKind::TcvBool) ? kCtorAsBoolStore : kCtorAsIntStore;
    if (FindPatternAll(ctorWindow, ctorSig, 4).size() != 1) {
        Log("[gpu-async] %s ctor vtable store mismatch: disabled", v.logName);
        return false;
    }

    if (!HasTcvReader(game, slotAddr)) {
        Log("[gpu-async] %s has 0 .text readers at data+0x%zX: disabled",
            v.logName, static_cast<size_t>(slotAddr - game.base));
        return false;
    }

    v.addr = slotAddr;
    return true;
}

void WriteTcvInt(int32_t* values, int32_t v)
{
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&values[0]), v);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&values[1]), v);
}

void WriteTcvBool(volatile uint8_t* values, uint8_t v)
{
    values[0] = v;
    values[1] = v;
    MemoryBarrier();
}

void ApplyOneVar(GpuVar& v, bool enabled)
{
    if (!v.addr) return;
    if (!enabled) v.yielded = false;

    if (v.kind == VarKind::RefInt) {
        auto* const slot = static_cast<volatile LONG*>(v.addr);
        const LONG cur = *slot;
        if (enabled && !v.ours && !v.yielded) {
            if (cur == 0) {
                InterlockedExchange(slot, 1);
                v.ours = true;
                Log("[gpu-async] %s set to 1 (was 0)", v.logName);
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[gpu-async] %s is already %ld (external config): left untouched", v.logName, cur);
            }
        } else if (!enabled && v.ours) {
            v.ours = false;
            if (cur == 1) {
                InterlockedExchange(slot, 0);
                Log("[gpu-async] %s restored to 0", v.logName);
            }
        } else if (enabled && v.ours && cur != 1) {
            if (cur == 0 && g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs) {
                InterlockedExchange(slot, 1);
                Log("[gpu-async] %s re-applied to 1 after engine startup init", v.logName);
            } else {
                v.ours = false;
                v.yielded = true;
                Log("[gpu-async] %s changed externally to %ld: yielding", v.logName, cur);
            }
        }
        return;
    }

    if (v.kind == VarKind::TcvBool) {
        volatile uint8_t* const values = *static_cast<uint8_t* volatile*>(v.addr);
        if (!values) return;
        const uint8_t v0 = values[0];
        const uint8_t v1 = values[1];
        if (enabled && !v.ours && !v.yielded) {
            if (v0 == 0 && v1 == 0) {
                WriteTcvBool(values, 1);
                v.ours = true;
                Log("[gpu-async] %s set to 1 (was 0)", v.logName);
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[gpu-async] %s is already %u/%u (external config): left untouched",
                    v.logName, static_cast<unsigned>(v0), static_cast<unsigned>(v1));
            }
        } else if (!enabled && v.ours) {
            v.ours = false;
            if (v0 == 1 && v1 == 1) {
                WriteTcvBool(values, 0);
                Log("[gpu-async] %s restored to 0", v.logName);
            }
        } else if (enabled && v.ours && (v0 != 1 || v1 != 1)) {
            v.ours = false;
            v.yielded = true;
            Log("[gpu-async] %s changed externally to %u/%u: yielding",
                v.logName, static_cast<unsigned>(v0), static_cast<unsigned>(v1));
        }
        return;
    }

    int32_t* const values = *static_cast<int32_t* volatile*>(v.addr);
    if (!values) return;
    if (enabled && !v.ours && !v.yielded) {
        if (values[0] == 0 && values[1] == 0) {
            WriteTcvInt(values, 1);
            v.ours = true;
            Log("[gpu-async] %s set to 1 (was 0)", v.logName);
        } else if (!v.reportedOther) {
            v.reportedOther = true;
            Log("[gpu-async] %s is already %d/%d (external config): left untouched",
                v.logName, values[0], values[1]);
        }
    } else if (!enabled && v.ours) {
        v.ours = false;
        if (values[0] == 1 && values[1] == 1) {
            WriteTcvInt(values, 0);
            Log("[gpu-async] %s restored to 0", v.logName);
        }
    } else if (enabled && v.ours && (values[0] != 1 || values[1] != 1)) {
        v.ours = false;
        v.yielded = true;
        Log("[gpu-async] %s changed externally to %d/%d: yielding", v.logName, values[0], values[1]);
    }
}

void EnsureGroupSearched(VarGroup group)
{
    const size_t idx = GroupIndex(group);
    if (g_groupSearched[idx]) return;
    g_groupSearched[idx] = true;
    if (g_initTickMs == 0) g_initTickMs = GetTickCount64();

    const GameModule& game = Game();
    int found = 0;
    int total = 0;
    for (auto& v : g_vars) {
        if (v.group != group) continue;
        ++total;
        if (FindOneGpuVar(game, v)) ++found;
    }
    Log("[gpu-async] located %d/%d CVars for group %s", found, total, GroupName(group));
}

}  // namespace

bool FindGpuAsyncCompute()
{
    EnsureGroupSearched(VarGroup::AsyncCompute);
    EnsureGroupSearched(VarGroup::CustomDepthFastClear);
    EnsureGroupSearched(VarGroup::HzbOcclusion);

    int totalFound = 0;
    int asyncFound = 0;
    int fastClearFound = 0;
    int hzbFound = 0;
    for (const auto& v : g_vars) {
        if (!v.addr) continue;
        ++totalFound;
        if (v.group == VarGroup::AsyncCompute) ++asyncFound;
        else if (v.group == VarGroup::CustomDepthFastClear) ++fastClearFound;
        else ++hzbFound;
    }
    Log("[gpu-async] located %d/%zu GPU CVars (async=%d, fastclear=%d, hzb=%d)",
        totalFound, sizeof(g_vars) / sizeof(g_vars[0]), asyncFound, fastClearFound, hzbFound);
    return totalFound > 0;
}

void ApplyGpuAsyncCompute(bool asyncCompute, bool customDepthFastClear, bool hzbOcclusion)
{
    if (asyncCompute) EnsureGroupSearched(VarGroup::AsyncCompute);
    if (customDepthFastClear) EnsureGroupSearched(VarGroup::CustomDepthFastClear);
    if (hzbOcclusion) EnsureGroupSearched(VarGroup::HzbOcclusion);

    for (auto& v : g_vars) {
        const bool en = (v.group == VarGroup::AsyncCompute) ? asyncCompute
                      : (v.group == VarGroup::CustomDepthFastClear) ? customDepthFastClear
                      : hzbOcclusion;
        ApplyOneVar(v, en);
    }
}

#ifdef S2PF_SELFTEST
size_t GpuAsyncComputeFoundCountForTest()
{
    size_t n = 0;
    for (const auto& v : g_vars) {
        if (v.addr) ++n;
    }
    return n;
}

bool GpuAsyncComputeVerifyDynamicForTest(const GameModule& game)
{
    constexpr size_t kCount = sizeof(g_vars) / sizeof(g_vars[0]);
    for (size_t i = 0; i < kCount; ++i) {
        const auto& v = g_vars[i];
        const size_t sz = (v.kind == VarKind::RefInt) ? sizeof(LONG) : sizeof(void*);
        if (!v.addr || !game.data.Contains(v.addr, sz)) return false;
        for (size_t j = 0; j < i; ++j) {
            if (g_vars[j].addr == v.addr) return false;
        }
        if (v.kind == VarKind::RefInt) {
            if (!v.ours || *static_cast<const volatile LONG*>(v.addr) != 1) return false;
        }
    }
    return true;
}

bool GpuAsyncComputeVerifyRestoredForTest()
{
    for (const auto& v : g_vars) {
        if (v.ours) return false;
        if (v.kind == VarKind::RefInt) {
            if (*static_cast<const volatile LONG*>(v.addr) != 0) return false;
        }
    }
    return true;
}

bool GpuAsyncComputeUnitTest()
{
    int32_t tcvIntVals[2] = {0, 0};
    int32_t* volatile tcvIntSlot = tcvIntVals;
    uint8_t tcvBoolBuf[4] = {0, 0, 0xAA, 0xBB};  // trailing canary bytes must never be overwritten
    uint8_t* volatile tcvBoolSlot = tcvBoolBuf;
    volatile LONG refVal = 0;

    GpuVar saved[sizeof(g_vars) / sizeof(g_vars[0])]{};
    std::memcpy(saved, g_vars, sizeof(g_vars));
    bool savedGroupSearched[3]{};
    std::memcpy(savedGroupSearched, g_groupSearched, sizeof(g_groupSearched));
    const ULONGLONG savedInit = g_initTickMs;

    auto restoreState = [&]() {
        std::memcpy(g_vars, saved, sizeof(g_vars));
        std::memcpy(g_groupSearched, savedGroupSearched, sizeof(g_groupSearched));
        g_initTickMs = savedInit;
    };

    for (auto& v : g_vars) {
        v.addr = nullptr;
        v.ours = false;
        v.reportedOther = false;
        v.yielded = false;
    }
    // Use entry 0 (TcvBool), entry 1 (TcvInt), entry 11 (RefInt).
    g_vars[0].addr = const_cast<void*>(static_cast<const volatile void*>(&tcvBoolSlot));
    g_vars[1].addr = const_cast<void*>(static_cast<const volatile void*>(&tcvIntSlot));
    g_vars[11].addr = const_cast<void*>(static_cast<const volatile void*>(&refVal));
    g_groupSearched[0] = true;
    g_groupSearched[1] = true;
    g_groupSearched[2] = true;
    g_initTickMs = 0;

    ApplyGpuAsyncCompute(true, false, true);
    if (tcvBoolBuf[0] != 1 || tcvBoolBuf[1] != 1 || tcvBoolBuf[2] != 0xAA || tcvBoolBuf[3] != 0xBB ||
        tcvIntVals[0] != 1 || tcvIntVals[1] != 1 || refVal != 1) {
        restoreState();
        return false;
    }

    // External override must cause yield.
    tcvBoolBuf[0] = 0;
    tcvBoolBuf[1] = 0;
    ApplyGpuAsyncCompute(true, false, true);
    if (tcvBoolBuf[0] != 0 || tcvBoolBuf[1] != 0 || tcvBoolBuf[2] != 0xAA || refVal != 1) {
        restoreState();
        return false;
    }

    // Disable must restore our remaining vars back to 0 without touching canary bytes.
    ApplyGpuAsyncCompute(false, false, false);
    if (tcvIntVals[0] != 0 || tcvIntVals[1] != 0 || refVal != 0 ||
        tcvBoolBuf[2] != 0xAA || tcvBoolBuf[3] != 0xBB) {
        restoreState();
        return false;
    }

    restoreState();
    return true;
}
#endif

}  // namespace s2pf

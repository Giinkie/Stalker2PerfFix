// Stage 1 GPU & Visibility Culling ([gpu-cull]):
// Enables 5 stock-disabled (0) zero-visual-loss UE5 culling & workload CVars in
// Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
//   r.DownsampledOcclusionQueries               RefInt  reg 0x0105FC7F -> var  data+0x0A197CD8 (readers 0x282225, 0x410220)
//   r.OcclusionCullLights                       RefBool reg 0x0105FBEB -> var  data+0x0A19CFF8 (reader  0x293822)
//   r.InstanceCulling.OcclusionCull             TcvInt  reg 0x03B7B3C3 -> slot data+0x0A14AEB8 (readers 0x2836FB, 0x2D1B4A, 0x2DC8F6, 0x50ACFB)
//   r.Visibility.FrustumCull.UseSphereTestFirst RefBool reg 0x03B9AC31 -> var  data+0x0A19D608 (reader  0x2465F1D)
//   r.LightCulling.WorkloadDistributionMode     TcvInt  reg 0x03AF93C5 -> slot data+0x0A14DB10 (reader  0x3058D8)
#include "common.h"

#include <algorithm>
#include <cstring>

namespace s2pf {
namespace {

enum class CullKind { RefInt, RefBool, TcvInt };

struct CullVar {
    const char* logName;
    const wchar_t* cvarName;
    size_t nameBytes;
    CullKind kind;
    void* addr = nullptr;
    bool searched = false;
    bool ours = false;
    int applied = 0;
    bool reportedOther = false;
    bool yielded = false;
};

constexpr wchar_t kDownsampledOcc[] = L"r.DownsampledOcclusionQueries";
constexpr wchar_t kOcclusionCullLights[] = L"r.OcclusionCullLights";
constexpr wchar_t kInstanceOccCull[] = L"r.InstanceCulling.OcclusionCull";
constexpr wchar_t kFrustumSphereFirst[] = L"r.Visibility.FrustumCull.UseSphereTestFirst";
constexpr wchar_t kLightCullWorkload[] = L"r.LightCulling.WorkloadDistributionMode";

CullVar g_cullVars[] = {
    {"DownsampledOcclusionQueries", kDownsampledOcc, sizeof(kDownsampledOcc), CullKind::RefInt},
    {"OcclusionCullLights", kOcclusionCullLights, sizeof(kOcclusionCullLights), CullKind::RefBool},
    {"InstanceCulling.OcclusionCull", kInstanceOccCull, sizeof(kInstanceOccCull), CullKind::TcvInt},
    {"FrustumCull.UseSphereTestFirst", kFrustumSphereFirst, sizeof(kFrustumSphereFirst), CullKind::RefBool},
    {"LightCulling.WorkloadMode", kLightCullWorkload, sizeof(kLightCullWorkload), CullKind::TcvInt},
};

constexpr size_t kCullVarCount = sizeof(g_cullVars) / sizeof(g_cullVars[0]);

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
constexpr char kRegTcvCompact[] =
    "48 8D 0D ?? ?? ?? ?? "
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "49 89 ?? "
    "E8 ?? ?? ?? ??";

constexpr char kCtorRefInt[] = "FF 50 38";
constexpr char kCtorRefBool[] = "FF 50 40";
constexpr char kCtorAsIntStore[] = "FF 50 68 48 89 46 10";

constexpr char kReadCmpDwordZero[] = "83 3D ?? ?? ?? ?? 00";
constexpr char kReadCmpByteZero[] = "80 3D ?? ?? ?? ?? 00";
constexpr char kReadMovCl[] = "8A 0D ?? ?? ?? ??";
constexpr char kReadMovRax[] = "48 8B 05 ?? ?? ?? ??";
constexpr char kReadMovRdx[] = "48 8B 15 ?? ?? ?? ??";
constexpr char kReadMovRdi[] = "48 8B 3D ?? ?? ?? ??";
constexpr char kReadMovR12[] = "4C 8B 25 ?? ?? ?? ??";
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
    return !FindRipRefs(game.text, kReadCmpDwordZero, 2, 7, varAddr, 1).empty();
}

bool HasRefBoolReader(const GameModule& game, const uint8_t* varAddr)
{
    return !FindRipRefs(game.text, kReadCmpByteZero, 2, 7, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovCl, 2, 6, varAddr, 1).empty();
}

bool HasTcvIntReader(const GameModule& game, const uint8_t* slotAddr)
{
    return !FindRipRefs(game.text, kReadMovRax, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRdx, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRdi, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovR12, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovR14, 3, 7, slotAddr, 1).empty();
}

bool FindOneCullVar(const GameModule& game, CullVar& v)
{
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, v.cvarName, v.nameBytes);
    if (!namePtr) {
        Log("[gpu-cull] %s name not found uniquely: disabled", v.logName);
        return false;
    }

    if (v.kind == CullKind::RefInt || v.kind == CullKind::RefBool) {
        const auto regHits = FindRipRefs(game.text, kRegCvarRef, 3, 7, namePtr, 8);
        if (regHits.size() != 1) {
            Log("[gpu-cull] %s Ref reg matched %zu times: disabled", v.logName, regHits.size());
            return false;
        }
        uint8_t* const site = regHits[0];
        uint8_t* const varAddr = RipTarget(site + 7, 3, 7);
        uint8_t* const ctor = RipTarget(site + 21, 1, 5);
        const size_t valSize = (v.kind == CullKind::RefInt) ? sizeof(int32_t) : sizeof(uint8_t);
        if (v.kind == CullKind::RefInt && (reinterpret_cast<uintptr_t>(varAddr) & 3u) != 0) {
            Log("[gpu-cull] %s RefInt var misaligned: disabled", v.logName);
            return false;
        }
        if (!game.data.Contains(varAddr, valSize) || !game.text.Contains(ctor, 0x60)) {
            Log("[gpu-cull] %s Ref pointers out of range: disabled", v.logName);
            return false;
        }

        const Section ctorWindow{ctor, (std::min)(ctor + 0x60, game.text.end)};
        const char* const ctorSig = (v.kind == CullKind::RefInt) ? kCtorRefInt : kCtorRefBool;
        if (FindPatternAll(ctorWindow, ctorSig, 4).size() != 1) {
            Log("[gpu-cull] %s ctor vtable mismatch: disabled", v.logName);
            return false;
        }

        const bool hasReader = (v.kind == CullKind::RefInt) ? HasRefIntReader(game, varAddr)
                                                            : HasRefBoolReader(game, varAddr);
        if (!hasReader) {
            Log("[gpu-cull] %s has 0 .text readers at data+0x%zX: disabled",
                v.logName, static_cast<size_t>(varAddr - game.base));
            return false;
        }

        v.addr = varAddr;
        return true;
    }

    auto regHits = FindRipRefs(game.text, kRegTcv, 10, 14, namePtr, 8);
    size_t ctorCallOffset = 29;
    if (regHits.empty()) {
        regHits = FindRipRefs(game.text, kRegTcvCompact, 10, 14, namePtr, 8);
        ctorCallOffset = 24;
    }
    if (regHits.size() != 1) {
        Log("[gpu-cull] %s TCV reg matched %zu times: disabled", v.logName, regHits.size());
        return false;
    }

    uint8_t* const site = regHits[0];
    uint8_t* const autoVar = RipTarget(site, 3, 7);
    uint8_t* const ctor = RipTarget(site + ctorCallOffset, 1, 5);
    uint8_t* const slotAddr = autoVar + 0x10;
    if ((reinterpret_cast<uintptr_t>(autoVar) & 7u) != 0 ||
        !game.data.Contains(slotAddr, sizeof(void*)) ||
        !game.text.Contains(ctor, 0x80)) {
        Log("[gpu-cull] %s TCV pointers out of range: disabled", v.logName);
        return false;
    }

    const Section ctorWindow{ctor, (std::min)(ctor + 0x80, game.text.end)};
    if (FindPatternAll(ctorWindow, kCtorAsIntStore, 4).size() != 1) {
        Log("[gpu-cull] %s ctor vtable store mismatch: disabled", v.logName);
        return false;
    }

    if (!HasTcvIntReader(game, slotAddr)) {
        Log("[gpu-cull] %s has 0 .text readers at data+0x%zX: disabled",
            v.logName, static_cast<size_t>(slotAddr - game.base));
        return false;
    }

    v.addr = slotAddr;
    return true;
}

void EnsureEntrySearched(CullVar& v)
{
    if (v.searched) return;
    v.searched = true;
    if (g_initTickMs == 0) g_initTickMs = GetTickCount64();
    if (FindOneCullVar(Game(), v)) {
        Log("[gpu-cull] located %s at data+0x%zX",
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

void ApplyOneCullVar(CullVar& v, int desired)
{
    if (!v.addr) return;

    if (v.kind == CullKind::RefInt) {
        auto* const slot = static_cast<volatile LONG*>(v.addr);
        const LONG cur = *slot;
        if (desired <= 0) {
            v.yielded = false;
            if (v.ours) {
                v.ours = false;
                if (cur == v.applied) {
                    InterlockedExchange(slot, 0);
                    v.applied = 0;
                    Log("[gpu-cull] %s restored to 0", v.logName);
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (cur == 0) {
                InterlockedExchange(slot, desired);
                v.ours = true;
                v.applied = desired;
                Log("[gpu-cull] %s set to %d (was 0)", v.logName, desired);
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[gpu-cull] %s is already %ld (external config): left untouched", v.logName, cur);
            }
        } else if (v.ours) {
            if (cur != v.applied) {
                if (cur == 0 && g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs) {
                    InterlockedExchange(slot, desired);
                    v.applied = desired;
                    Log("[gpu-cull] %s re-applied to %d after engine startup init", v.logName, desired);
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[gpu-cull] %s changed externally to %ld: yielding", v.logName, cur);
                }
            } else if (desired != v.applied) {
                InterlockedExchange(slot, desired);
                v.applied = desired;
                Log("[gpu-cull] %s updated to %d", v.logName, desired);
            }
        }
        return;
    }

    if (v.kind == CullKind::RefBool) {
        auto* const slot = static_cast<volatile uint8_t*>(v.addr);
        const uint8_t cur = *slot;
        const uint8_t target = static_cast<uint8_t>(desired > 0 ? 1 : 0);
        if (desired <= 0) {
            v.yielded = false;
            if (v.ours) {
                v.ours = false;
                if (cur == static_cast<uint8_t>(v.applied)) {
                    WriteRefBool(slot, 0);
                    v.applied = 0;
                    Log("[gpu-cull] %s restored to 0", v.logName);
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (cur == 0) {
                WriteRefBool(slot, target);
                v.ours = true;
                v.applied = target;
                Log("[gpu-cull] %s set to %d (was 0)", v.logName, static_cast<int>(target));
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[gpu-cull] %s is already %u (external config): left untouched",
                    v.logName, static_cast<unsigned>(cur));
            }
        } else if (v.ours) {
            if (cur != static_cast<uint8_t>(v.applied)) {
                if (cur == 0 && g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs) {
                    WriteRefBool(slot, target);
                    v.applied = target;
                    Log("[gpu-cull] %s re-applied to %d after engine startup init",
                        v.logName, static_cast<int>(target));
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[gpu-cull] %s changed externally to %u: yielding",
                        v.logName, static_cast<unsigned>(cur));
                }
            } else if (static_cast<int>(target) != v.applied) {
                WriteRefBool(slot, target);
                v.applied = target;
                Log("[gpu-cull] %s updated to %d", v.logName, static_cast<int>(target));
            }
        }
        return;
    }

    int32_t* const values = *static_cast<int32_t* volatile*>(v.addr);
    if (!values) return;
    if (desired <= 0) {
        v.yielded = false;
        if (v.ours) {
            v.ours = false;
            if (values[0] == v.applied && values[1] == v.applied) {
                WriteTcvInt(values, 0);
                v.applied = 0;
                Log("[gpu-cull] %s restored to 0", v.logName);
            }
        }
        return;
    }
    if (!v.ours && !v.yielded) {
        if (values[0] == 0 && values[1] == 0) {
            WriteTcvInt(values, desired);
            v.ours = true;
            v.applied = desired;
            Log("[gpu-cull] %s set to %d (was 0)", v.logName, desired);
        } else if (!v.reportedOther) {
            v.reportedOther = true;
            Log("[gpu-cull] %s is already %d/%d (external config): left untouched",
                v.logName, values[0], values[1]);
        }
    } else if (v.ours) {
        if (values[0] != v.applied || values[1] != v.applied) {
            if (values[0] == 0 && values[1] == 0 &&
                g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs) {
                WriteTcvInt(values, desired);
                v.applied = desired;
                Log("[gpu-cull] %s re-applied to %d after engine startup init", v.logName, desired);
            } else {
                v.ours = false;
                v.yielded = true;
                v.applied = 0;
                Log("[gpu-cull] %s changed externally to %d/%d: yielding",
                    v.logName, values[0], values[1]);
            }
        } else if (desired != v.applied) {
            WriteTcvInt(values, desired);
            v.applied = desired;
            Log("[gpu-cull] %s updated to %d", v.logName, desired);
        }
    }
}

}  // namespace

bool FindGpuCulling()
{
    int found = 0;
    for (auto& v : g_cullVars) {
        EnsureEntrySearched(v);
        if (v.addr) ++found;
    }
    Log("[gpu-cull] located %d/%zu GPU culling CVars", found, kCullVarCount);
    return found > 0;
}

void ApplyGpuCulling(
    bool downsampledOcclusion, bool occlusionCullLights, bool instanceOcclusionCull,
    bool frustumSphereFirst, int lightCullingWorkloadMode)
{
    const int desired[kCullVarCount] = {
        downsampledOcclusion ? 1 : 0,
        occlusionCullLights ? 1 : 0,
        instanceOcclusionCull ? 1 : 0,
        frustumSphereFirst ? 1 : 0,
        lightCullingWorkloadMode,
    };

    for (size_t i = 0; i < kCullVarCount; ++i) {
        if (desired[i] > 0 && !g_cullVars[i].searched) {
            EnsureEntrySearched(g_cullVars[i]);
        }
        ApplyOneCullVar(g_cullVars[i], desired[i]);
    }
}

#ifdef S2PF_SELFTEST
size_t GpuCullingFoundCountForTest()
{
    size_t n = 0;
    for (const auto& v : g_cullVars) {
        if (v.addr) ++n;
    }
    return n;
}

bool GpuCullingVerifyDynamicForTest(const GameModule& game)
{
    for (size_t i = 0; i < kCullVarCount; ++i) {
        const auto& v = g_cullVars[i];
        const size_t sz = (v.kind == CullKind::RefBool) ? sizeof(uint8_t)
                          : (v.kind == CullKind::RefInt) ? sizeof(LONG)
                                                         : sizeof(void*);
        if (!v.addr || !game.data.Contains(v.addr, sz)) return false;
        for (size_t j = 0; j < i; ++j) {
            if (g_cullVars[j].addr == v.addr) return false;
        }
        if (v.kind == CullKind::RefInt) {
            if (!v.ours || *static_cast<const volatile LONG*>(v.addr) != v.applied || v.applied == 0) return false;
        } else if (v.kind == CullKind::RefBool) {
            if (!v.ours || *static_cast<const volatile uint8_t*>(v.addr) != static_cast<uint8_t>(v.applied) || v.applied == 0) {
                return false;
            }
        }
    }
    return true;
}

bool GpuCullingVerifyRestoredForTest()
{
    for (const auto& v : g_cullVars) {
        if (v.ours) return false;
        if (v.kind == CullKind::RefInt) {
            if (*static_cast<const volatile LONG*>(v.addr) != 0) return false;
        } else if (v.kind == CullKind::RefBool) {
            if (*static_cast<const volatile uint8_t*>(v.addr) != 0) return false;
        }
    }
    return true;
}

bool GpuCullingUnitTest()
{
    volatile LONG refIntVal = 0;
    uint8_t refBoolBuf[4] = {0, 0xAA, 0xBB, 0xCC};  // trailing canary bytes must stay intact
    int32_t tcvIntVals[2] = {0, 0};
    int32_t* volatile tcvIntSlot = tcvIntVals;

    CullVar saved[kCullVarCount]{};
    std::memcpy(saved, g_cullVars, sizeof(g_cullVars));
    const ULONGLONG savedInit = g_initTickMs;

    auto restoreState = [&]() {
        std::memcpy(g_cullVars, saved, sizeof(g_cullVars));
        g_initTickMs = savedInit;
    };

    for (auto& v : g_cullVars) {
        v.addr = nullptr;
        v.searched = true;
        v.ours = false;
        v.applied = 0;
        v.reportedOther = false;
        v.yielded = false;
    }
    // Entry 0 = RefInt, Entry 1 = RefBool, Entry 4 = TcvInt.
    g_cullVars[0].addr = const_cast<void*>(static_cast<const volatile void*>(&refIntVal));
    g_cullVars[1].addr = const_cast<void*>(static_cast<const volatile void*>(refBoolBuf));
    g_cullVars[4].addr = const_cast<void*>(static_cast<const volatile void*>(&tcvIntSlot));
    g_initTickMs = 0;

    ApplyGpuCulling(true, true, false, false, 1);
    if (refIntVal != 1 || refBoolBuf[0] != 1 ||
        refBoolBuf[1] != 0xAA || refBoolBuf[2] != 0xBB || refBoolBuf[3] != 0xCC ||
        tcvIntVals[0] != 1 || tcvIntVals[1] != 1) {
        restoreState();
        return false;
    }

    // Live update TcvInt from 1 -> 2.
    ApplyGpuCulling(true, true, false, false, 2);
    if (tcvIntVals[0] != 2 || tcvIntVals[1] != 2) {
        restoreState();
        return false;
    }

    // External override on TcvInt must cause yield without reverting or clobbering.
    tcvIntVals[0] = 0;
    tcvIntVals[1] = 0;
    ApplyGpuCulling(true, true, false, false, 2);
    if (tcvIntVals[0] != 0 || tcvIntVals[1] != 0 || refIntVal != 1 || refBoolBuf[0] != 1) {
        restoreState();
        return false;
    }

    // Disable must restore RefInt and RefBool to 0 without overwriting yielded TcvInt or canaries.
    tcvIntVals[0] = 9;
    tcvIntVals[1] = 9;
    ApplyGpuCulling(false, false, false, false, 0);
    if (refIntVal != 0 || refBoolBuf[0] != 0 ||
        refBoolBuf[1] != 0xAA || refBoolBuf[2] != 0xBB || refBoolBuf[3] != 0xCC ||
        tcvIntVals[0] != 9 || tcvIntVals[1] != 9) {
        restoreState();
        return false;
    }

    restoreState();
    return true;
}
#endif

}  // namespace s2pf

// Stage 2 GPU VRAM, D3D12 Memory & Streaming ([gpu-vram]):
// Enables 7 verified stock-disabled (0->1) / debug-strip (1->0) zero-visual-loss CVars plus
// 1 opt-in safety-valve CVar in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
//   r.Nanite.Streaming.ReservedResources             RefInt  reg 0x03A23E2F -> var  data+0x0A2502E0 (reader 0x38DBAFB)
//   r.RDG.TransientAllocator.IndirectArgumentBuffers RefInt  reg 0x039C6CB9 -> var  data+0x0A1E6F18 (reader 0x2069DD7)
//   D3D12.PSO.KeepUsedPSOsInLowLevelCache            RefBool reg 0x03CB9496 -> var  data+0x0A1C8CC0 (reader 0x8344D9)
//   D3D12.PSOPrecache.KeepLowLevel                   RefBool reg 0x03CB9465 -> var  data+0x0A1C8CA8 (reader 0x8344CB)
//   d3d12.BindResourceLabels                         RefInt  reg 0x03CB98F0 -> var  data+0x09ED2C08 (1->0, readers 0x10FF0F8, 0x4ED5DD8)
//   r.Streaming.AllowParallelStreamingRenderAssets   RefInt  reg 0x03DA7E22 -> var  data+0x0A25B8A0 (reader 0x223BBAF)
//   r.VT.ParallelFeedbackTasks                       TcvInt  reg 0x03B3065B -> slot data+0x0A1C31D8 (reader 0x24BB58)
//   D3D12.AdjustTexturePoolSizeBasedOnBudget (opt)   RefInt  reg 0x03CB9D72 -> var  data+0x0A1C9090 (reader 0x1F7DD52)
#include "common.h"

#include <algorithm>
#include <cstring>

namespace s2pf {
namespace {

enum class VramKind { RefInt, RefBool, TcvInt };

struct VramVar {
    const char* logName;
    const wchar_t* cvarName;
    size_t nameBytes;
    VramKind kind;
    int32_t stockVal;
    int32_t targetVal;
    void* addr = nullptr;
    bool searched = false;
    bool ours = false;
    bool reportedOther = false;
    bool yielded = false;
};

constexpr wchar_t kNaniteReserved[] = L"r.Nanite.Streaming.ReservedResources";
constexpr wchar_t kTransientIndirect[] = L"r.RDG.TransientAllocator.IndirectArgumentBuffers";
constexpr wchar_t kKeepUsedPsos[] = L"D3D12.PSO.KeepUsedPSOsInLowLevelCache";
constexpr wchar_t kKeepPrecachedPsos[] = L"D3D12.PSOPrecache.KeepLowLevel";
constexpr wchar_t kBindResourceLabels[] = L"d3d12.BindResourceLabels";
constexpr wchar_t kParallelStreaming[] = L"r.Streaming.AllowParallelStreamingRenderAssets";
constexpr wchar_t kParallelVtFeedback[] = L"r.VT.ParallelFeedbackTasks";
constexpr wchar_t kAdjustTexPoolBudget[] = L"D3D12.AdjustTexturePoolSizeBasedOnBudget";

VramVar g_vramVars[] = {
    {"Nanite.ReservedResources", kNaniteReserved, sizeof(kNaniteReserved), VramKind::RefInt, 0, 1},
    {"RDG.TransientIndirectArgs", kTransientIndirect, sizeof(kTransientIndirect), VramKind::RefInt, 0, 1},
    {"D3D12.KeepUsedPSOs", kKeepUsedPsos, sizeof(kKeepUsedPsos), VramKind::RefBool, 0, 1},
    {"D3D12.KeepPrecachedPSOs", kKeepPrecachedPsos, sizeof(kKeepPrecachedPsos), VramKind::RefBool, 0, 1},
    {"D3D12.BindResourceLabels", kBindResourceLabels, sizeof(kBindResourceLabels), VramKind::RefInt, 1, 0},
    {"Streaming.ParallelRenderAssets", kParallelStreaming, sizeof(kParallelStreaming), VramKind::RefInt, 0, 1},
    {"VT.ParallelFeedbackTasks", kParallelVtFeedback, sizeof(kParallelVtFeedback), VramKind::TcvInt, 0, 1},
    {"D3D12.AdjustTexPoolToBudget", kAdjustTexPoolBudget, sizeof(kAdjustTexPoolBudget), VramKind::RefInt, 0, 1},
};

constexpr size_t kVramVarCount = sizeof(g_vramVars) / sizeof(g_vramVars[0]);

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

constexpr char kCtorRefInt[] = "FF 50 38";
constexpr char kCtorRefBool[] = "FF 50 40";
constexpr char kCtorAsIntStore[] = "FF 50 68 48 89 46 10";

constexpr char kReadCmpDwordZero[] = "83 3D ?? ?? ?? ?? 00";
constexpr char kReadMovR11d[] = "44 8B 1D ?? ?? ?? ??";
constexpr char kReadCmpByteZero[] = "80 3D ?? ?? ?? ?? 00";
constexpr char kReadMovRax[] = "48 8B 05 ?? ?? ?? ??";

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
           !FindRipRefs(game.text, kReadMovR11d, 3, 7, varAddr, 1).empty();
}

bool HasRefBoolReader(const GameModule& game, const uint8_t* varAddr)
{
    return !FindRipRefs(game.text, kReadCmpByteZero, 2, 7, varAddr, 1).empty();
}

bool HasTcvIntReader(const GameModule& game, const uint8_t* slotAddr)
{
    return !FindRipRefs(game.text, kReadMovRax, 3, 7, slotAddr, 1).empty();
}

bool FindOneVramVar(const GameModule& game, VramVar& v)
{
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, v.cvarName, v.nameBytes);
    if (!namePtr) {
        Log("[gpu-vram] %s name not found uniquely: disabled", v.logName);
        return false;
    }

    if (v.kind == VramKind::RefInt || v.kind == VramKind::RefBool) {
        const auto regHits = FindRipRefs(game.text, kRegCvarRef, 3, 7, namePtr, 8);
        if (regHits.size() != 1) {
            Log("[gpu-vram] %s Ref reg matched %zu times: disabled", v.logName, regHits.size());
            return false;
        }
        uint8_t* const site = regHits[0];
        uint8_t* const varAddr = RipTarget(site + 7, 3, 7);
        uint8_t* const ctor = RipTarget(site + 21, 1, 5);
        const size_t valSize = (v.kind == VramKind::RefInt) ? sizeof(int32_t) : sizeof(uint8_t);
        if (v.kind == VramKind::RefInt && (reinterpret_cast<uintptr_t>(varAddr) & 3u) != 0) {
            Log("[gpu-vram] %s RefInt var misaligned: disabled", v.logName);
            return false;
        }
        if (!game.data.Contains(varAddr, valSize) || !game.text.Contains(ctor, 0x60)) {
            Log("[gpu-vram] %s Ref pointers out of range: disabled", v.logName);
            return false;
        }

        const Section ctorWindow{ctor, (std::min)(ctor + 0x60, game.text.end)};
        const char* const ctorSig = (v.kind == VramKind::RefInt) ? kCtorRefInt : kCtorRefBool;
        if (FindPatternAll(ctorWindow, ctorSig, 4).size() != 1) {
            Log("[gpu-vram] %s ctor vtable mismatch: disabled", v.logName);
            return false;
        }

        const bool hasReader = (v.kind == VramKind::RefInt) ? HasRefIntReader(game, varAddr)
                                                            : HasRefBoolReader(game, varAddr);
        if (!hasReader) {
            Log("[gpu-vram] %s has 0 .text readers at data+0x%zX: disabled",
                v.logName, static_cast<size_t>(varAddr - game.base));
            return false;
        }

        v.addr = varAddr;
        return true;
    }

    const auto regHits = FindRipRefs(game.text, kRegTcv, 10, 14, namePtr, 8);
    if (regHits.size() != 1) {
        Log("[gpu-vram] %s TCV reg matched %zu times: disabled", v.logName, regHits.size());
        return false;
    }

    uint8_t* const site = regHits[0];
    uint8_t* const autoVar = RipTarget(site, 3, 7);
    uint8_t* const ctor = RipTarget(site + 29, 1, 5);
    uint8_t* const slotAddr = autoVar + 0x10;
    if ((reinterpret_cast<uintptr_t>(autoVar) & 7u) != 0 ||
        !game.data.Contains(slotAddr, sizeof(void*)) ||
        !game.text.Contains(ctor, 0x80)) {
        Log("[gpu-vram] %s TCV pointers out of range: disabled", v.logName);
        return false;
    }

    const Section ctorWindow{ctor, (std::min)(ctor + 0x80, game.text.end)};
    if (FindPatternAll(ctorWindow, kCtorAsIntStore, 4).size() != 1) {
        Log("[gpu-vram] %s ctor vtable store mismatch: disabled", v.logName);
        return false;
    }

    if (!HasTcvIntReader(game, slotAddr)) {
        Log("[gpu-vram] %s has 0 .text readers at data+0x%zX: disabled",
            v.logName, static_cast<size_t>(slotAddr - game.base));
        return false;
    }

    v.addr = slotAddr;
    return true;
}

void EnsureVramEntrySearched(VramVar& v)
{
    if (v.searched) return;
    v.searched = true;
    if (g_initTickMs == 0) g_initTickMs = GetTickCount64();
    if (FindOneVramVar(Game(), v)) {
        Log("[gpu-vram] located %s at data+0x%zX",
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

void ApplyOneVramVar(VramVar& v, bool enabled)
{
    if (!v.addr) return;
    if (!enabled) v.yielded = false;

    if (v.kind == VramKind::RefInt) {
        auto* const slot = static_cast<volatile LONG*>(v.addr);
        const LONG cur = *slot;
        if (enabled && !v.ours && !v.yielded) {
            if (cur == v.stockVal) {
                InterlockedExchange(slot, v.targetVal);
                v.ours = true;
                Log("[gpu-vram] %s set to %d (was %d)", v.logName, v.targetVal, v.stockVal);
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[gpu-vram] %s is already %ld (external config): left untouched", v.logName, cur);
            }
        } else if (!enabled && v.ours) {
            v.ours = false;
            if (cur == v.targetVal) {
                InterlockedExchange(slot, v.stockVal);
                Log("[gpu-vram] %s restored to %d", v.logName, v.stockVal);
            }
        } else if (enabled && v.ours && cur != v.targetVal) {
            if (cur == v.stockVal && g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs) {
                InterlockedExchange(slot, v.targetVal);
                Log("[gpu-vram] %s re-applied to %d after engine startup init", v.logName, v.targetVal);
            } else {
                v.ours = false;
                v.yielded = true;
                Log("[gpu-vram] %s changed externally to %ld: yielding", v.logName, cur);
            }
        }
        return;
    }

    if (v.kind == VramKind::RefBool) {
        auto* const slot = static_cast<volatile uint8_t*>(v.addr);
        const uint8_t cur = *slot;
        const uint8_t stockB = static_cast<uint8_t>(v.stockVal != 0 ? 1 : 0);
        const uint8_t targetB = static_cast<uint8_t>(v.targetVal != 0 ? 1 : 0);
        if (enabled && !v.ours && !v.yielded) {
            if (cur == stockB) {
                WriteRefBool(slot, targetB);
                v.ours = true;
                Log("[gpu-vram] %s set to %u (was %u)",
                    v.logName, static_cast<unsigned>(targetB), static_cast<unsigned>(stockB));
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[gpu-vram] %s is already %u (external config): left untouched",
                    v.logName, static_cast<unsigned>(cur));
            }
        } else if (!enabled && v.ours) {
            v.ours = false;
            if (cur == targetB) {
                WriteRefBool(slot, stockB);
                Log("[gpu-vram] %s restored to %u", v.logName, static_cast<unsigned>(stockB));
            }
        } else if (enabled && v.ours && cur != targetB) {
            if (cur == stockB && g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs) {
                WriteRefBool(slot, targetB);
                Log("[gpu-vram] %s re-applied to %u after engine startup init",
                    v.logName, static_cast<unsigned>(targetB));
            } else {
                v.ours = false;
                v.yielded = true;
                Log("[gpu-vram] %s changed externally to %u: yielding",
                    v.logName, static_cast<unsigned>(cur));
            }
        }
        return;
    }

    int32_t* const values = *static_cast<int32_t* volatile*>(v.addr);
    if (!values) return;
    if (enabled && !v.ours && !v.yielded) {
        if (values[0] == v.stockVal && values[1] == v.stockVal) {
            WriteTcvInt(values, v.targetVal);
            v.ours = true;
            Log("[gpu-vram] %s set to %d (was %d)", v.logName, v.targetVal, v.stockVal);
        } else if (!v.reportedOther) {
            v.reportedOther = true;
            Log("[gpu-vram] %s is already %d/%d (external config): left untouched",
                v.logName, values[0], values[1]);
        }
    } else if (!enabled && v.ours) {
        v.ours = false;
        if (values[0] == v.targetVal && values[1] == v.targetVal) {
            WriteTcvInt(values, v.stockVal);
            Log("[gpu-vram] %s restored to %d", v.logName, v.stockVal);
        }
    } else if (enabled && v.ours && (values[0] != v.targetVal || values[1] != v.targetVal)) {
        if (values[0] == v.stockVal && values[1] == v.stockVal &&
            g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs) {
            WriteTcvInt(values, v.targetVal);
            Log("[gpu-vram] %s re-applied to %d after engine startup init", v.logName, v.targetVal);
        } else {
            v.ours = false;
            v.yielded = true;
            Log("[gpu-vram] %s changed externally to %d/%d: yielding", v.logName, values[0], values[1]);
        }
    }
}

}  // namespace

bool FindGpuVram()
{
    int found = 0;
    for (auto& v : g_vramVars) {
        EnsureVramEntrySearched(v);
        if (v.addr) ++found;
    }
    Log("[gpu-vram] located %d/%zu GPU VRAM CVars", found, kVramVarCount);
    return found > 0;
}

void ApplyGpuVram(
    bool naniteReservedResources, bool transientIndirectArgs,
    bool keepUsedPsos, bool keepPrecachedPsos,
    bool disableD3D12ResourceLabels, bool parallelStreamingAssets,
    bool parallelVtFeedback, bool adjustTexPoolToBudget)
{
    const bool desired[kVramVarCount] = {
        naniteReservedResources,
        transientIndirectArgs,
        keepUsedPsos,
        keepPrecachedPsos,
        disableD3D12ResourceLabels,
        parallelStreamingAssets,
        parallelVtFeedback,
        adjustTexPoolToBudget,
    };

    for (size_t i = 0; i < kVramVarCount; ++i) {
        if (desired[i] && !g_vramVars[i].searched) {
            EnsureVramEntrySearched(g_vramVars[i]);
        }
        ApplyOneVramVar(g_vramVars[i], desired[i]);
    }
}

#ifdef S2PF_SELFTEST
size_t GpuVramFoundCountForTest()
{
    size_t n = 0;
    for (const auto& v : g_vramVars) {
        if (v.addr) ++n;
    }
    return n;
}

bool GpuVramVerifyDynamicForTest(const GameModule& game)
{
    for (size_t i = 0; i < kVramVarCount; ++i) {
        const auto& v = g_vramVars[i];
        const size_t sz = (v.kind == VramKind::RefBool) ? sizeof(uint8_t)
                          : (v.kind == VramKind::RefInt) ? sizeof(LONG)
                                                         : sizeof(void*);
        if (!v.addr || !game.data.Contains(v.addr, sz)) return false;
        for (size_t j = 0; j < i; ++j) {
            if (g_vramVars[j].addr == v.addr) return false;
        }
        if (v.kind == VramKind::RefInt) {
            if (!v.ours || *static_cast<const volatile LONG*>(v.addr) != v.targetVal) return false;
        } else if (v.kind == VramKind::RefBool) {
            if (!v.ours || *static_cast<const volatile uint8_t*>(v.addr) != static_cast<uint8_t>(v.targetVal != 0 ? 1 : 0)) {
                return false;
            }
        }
    }
    return true;
}

bool GpuVramVerifyRestoredForTest()
{
    for (const auto& v : g_vramVars) {
        if (v.ours) return false;
        if (v.kind == VramKind::RefInt) {
            if (*static_cast<const volatile LONG*>(v.addr) != v.stockVal) return false;
        } else if (v.kind == VramKind::RefBool) {
            if (*static_cast<const volatile uint8_t*>(v.addr) != static_cast<uint8_t>(v.stockVal != 0 ? 1 : 0)) {
                return false;
            }
        }
    }
    return true;
}

bool GpuVramUnitTest()
{
    volatile LONG refInt0to1 = 0;
    volatile LONG refInt1to0 = 1;
    uint8_t refBoolBuf[4] = {0, 0xAA, 0xBB, 0xCC};  // trailing canary bytes must stay intact
    int32_t tcvIntVals[2] = {0, 0};
    int32_t* volatile tcvIntSlot = tcvIntVals;

    VramVar saved[kVramVarCount]{};
    std::memcpy(saved, g_vramVars, sizeof(g_vramVars));
    const ULONGLONG savedInit = g_initTickMs;

    auto restoreState = [&]() {
        std::memcpy(g_vramVars, saved, sizeof(g_vramVars));
        g_initTickMs = savedInit;
    };

    for (auto& v : g_vramVars) {
        v.addr = nullptr;
        v.searched = true;
        v.ours = false;
        v.reportedOther = false;
        v.yielded = false;
    }
    // Entry 0 = RefInt (0->1), Entry 2 = RefBool (0->1), Entry 4 = RefInt (1->0), Entry 6 = TcvInt (0->1).
    g_vramVars[0].addr = const_cast<void*>(static_cast<const volatile void*>(&refInt0to1));
    g_vramVars[2].addr = const_cast<void*>(static_cast<const volatile void*>(refBoolBuf));
    g_vramVars[4].addr = const_cast<void*>(static_cast<const volatile void*>(&refInt1to0));
    g_vramVars[6].addr = const_cast<void*>(static_cast<const volatile void*>(&tcvIntSlot));
    g_initTickMs = 0;

    ApplyGpuVram(true, false, true, false, true, false, true, false);
    if (refInt0to1 != 1 || refInt1to0 != 0 || refBoolBuf[0] != 1 ||
        refBoolBuf[1] != 0xAA || refBoolBuf[2] != 0xBB || refBoolBuf[3] != 0xCC ||
        tcvIntVals[0] != 1 || tcvIntVals[1] != 1) {
        restoreState();
        return false;
    }

    // External override on TcvInt must yield cleanly.
    tcvIntVals[0] = 0;
    tcvIntVals[1] = 0;
    ApplyGpuVram(true, false, true, false, true, false, true, false);
    if (tcvIntVals[0] != 0 || tcvIntVals[1] != 0 || refInt0to1 != 1 || refInt1to0 != 0 || refBoolBuf[0] != 1) {
        restoreState();
        return false;
    }

    // Disable must restore RefInt (0<-1 and 1<-0) and RefBool without touching yielded TcvInt or canaries.
    tcvIntVals[0] = 7;
    tcvIntVals[1] = 7;
    ApplyGpuVram(false, false, false, false, false, false, false, false);
    if (refInt0to1 != 0 || refInt1to0 != 1 || refBoolBuf[0] != 0 ||
        refBoolBuf[1] != 0xAA || refBoolBuf[2] != 0xBB || refBoolBuf[3] != 0xCC ||
        tcvIntVals[0] != 7 || tcvIntVals[1] != 7) {
        restoreState();
        return false;
    }

    restoreState();
    return true;
}
#endif

}  // namespace s2pf

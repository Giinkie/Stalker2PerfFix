// v1.2.0 screening candidates ([v120], 7 opt-in 0 by default; zero visual loss):
//   TaskGraph.TaskPriorities.IoDispatcherAsyncTasks   TaskPrio (0x800->0)
//   TaskGraph.TaskPriorities.AsyncIOCPUWork           TaskPrio (0x800->0)
//   p.Chaos.Solver.Collision.DeferNarrowPhase         RefInt   (0->1)
//   r.Nanite.BinningTechnique                         RefInt   (0->1)
//   a.ForceParallelAnimUpdate                         TcvInt   (0->1)
//   r.RHICmdMinDrawsPerParallelCmdList                TcvInt   (64->32)
//   D3D12.ZeroBufferSizeInMB                          TcvInt   (4->16)
#include "common.h"

#include <algorithm>
#include <cstring>

namespace s2pf {
namespace {

enum class V120Kind { TaskPrio, RefInt, TcvInt };

struct V120Var {
    const char* logName;
    const wchar_t* cvarName;
    size_t nameBytes;
    V120Kind kind;
    int32_t stockVal;
    void* addr = nullptr;
    bool searched = false;
    bool ours = false;
    int32_t applied = 0;
    bool reportedOther = false;
    bool yielded = false;
};

constexpr wchar_t kIoDispTaskPrio[] = L"TaskGraph.TaskPriorities.IoDispatcherAsyncTasks";
constexpr wchar_t kAsyncIoCpuWorkPrio[] = L"TaskGraph.TaskPriorities.AsyncIOCPUWork";
constexpr wchar_t kChaosDeferNarrowPhase[] = L"p.Chaos.Solver.Collision.DeferNarrowPhase";
constexpr wchar_t kNaniteBinningTechnique[] = L"r.Nanite.BinningTechnique";
constexpr wchar_t kForceParallelAnimUpdate[] = L"a.ForceParallelAnimUpdate";
constexpr wchar_t kRhiMinDrawsPerParallelCmdList[] = L"r.RHICmdMinDrawsPerParallelCmdList";
constexpr wchar_t kD3D12ZeroBufferSizeMB[] = L"D3D12.ZeroBufferSizeInMB";

V120Var g_v120Vars[] = {
    {"IoDispatcher.AsyncTasksPriority", kIoDispTaskPrio, sizeof(kIoDispTaskPrio), V120Kind::TaskPrio, 0x800},
    {"AsyncIO.CpuWorkPriority", kAsyncIoCpuWorkPrio, sizeof(kAsyncIoCpuWorkPrio), V120Kind::TaskPrio, 0x800},
    {"Chaos.DeferNarrowPhase", kChaosDeferNarrowPhase, sizeof(kChaosDeferNarrowPhase), V120Kind::RefInt, 0},
    {"Nanite.BinningTechnique", kNaniteBinningTechnique, sizeof(kNaniteBinningTechnique), V120Kind::RefInt, 0},
    {"Anim.ForceParallelUpdate", kForceParallelAnimUpdate, sizeof(kForceParallelAnimUpdate), V120Kind::TcvInt, 0},
    {"RHI.MinDrawsPerParallelCmdList", kRhiMinDrawsPerParallelCmdList, sizeof(kRhiMinDrawsPerParallelCmdList), V120Kind::TcvInt, 64},
    {"D3D12.ZeroBufferSizeMB", kD3D12ZeroBufferSizeMB, sizeof(kD3D12ZeroBufferSizeMB), V120Kind::TcvInt, 4},
};

constexpr size_t kV120VarCount = sizeof(g_v120Vars) / sizeof(g_v120Vars[0]);

constexpr char kRegTaskPrio[] =
    "48 8D 0D ?? ?? ?? ?? "
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 05 ?? ?? ?? ?? "
    "41 B9 00 08 00 00 "
    "E8 ?? ?? ?? ??";
constexpr char kCtorTaskPrioStore[] = "89 7E 30 89 6E 34 89 5E 38";
constexpr char kReadMovR12d[] = "44 8B 25 ?? ?? ?? ??";
constexpr char kReadMovEbp[]  = "8B 2D ?? ?? ?? ??";
constexpr char kReadMovEbx[]  = "8B 1D ?? ?? ?? ??";
constexpr char kReadMovEcx[]  = "8B 0D ?? ?? ?? ??";
constexpr char kReadMovEdi[]  = "8B 3D ?? ?? ?? ??";
constexpr char kReadMovEsi[]  = "8B 35 ?? ?? ?? ??";
constexpr char kReadMovEdx[]  = "8B 15 ?? ?? ?? ??";

constexpr char kRegCvarRef[] =
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 05 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "E8 ?? ?? ?? ??";
constexpr char kRegCvarRefEmptyHelp[] =
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 05 ?? ?? ?? ?? "
    "49 89 F1 "
    "E8 ?? ?? ?? ??";
constexpr char kCtorRefInt[] = "FF 50 38";

constexpr char kReadCmpDwordZero[] = "83 3D ?? ?? ?? ?? 00";
constexpr char kReadCmpDwordEsi[] = "39 35 ?? ?? ?? ??";
constexpr char kReadMovEax[] = "8B 05 ?? ?? ?? ??";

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
constexpr char kCtorAsIntStore[] = "FF 50 68 48 89 46 10";

constexpr char kReadMovRax[] = "48 8B 05 ?? ?? ?? ??";
constexpr char kReadMovRsi[] = "48 8B 35 ?? ?? ?? ??";
constexpr char kReadMovR13[] = "4C 8B 2D ?? ?? ?? ??";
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

bool HasTaskPrioReader(const GameModule& game, const uint8_t* slotAddr)
{
    return !FindRipRefs(game.text, kReadMovR12d, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovEbp, 2, 6, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovEbx, 2, 6, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovEcx, 2, 6, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovEdi, 2, 6, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovEsi, 2, 6, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovEdx, 2, 6, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovEax, 2, 6, slotAddr, 1).empty();
}

bool HasRefIntReader(const GameModule& game, const uint8_t* varAddr)
{
    return !FindRipRefs(game.text, kReadCmpDwordZero, 2, 7, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadCmpDwordEsi, 2, 6, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovEax, 2, 6, varAddr, 1).empty();
}

bool HasTcvReader(const GameModule& game, const uint8_t* slotAddr)
{
    return !FindRipRefs(game.text, kReadMovRax, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRsi, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovR13, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovR14, 3, 7, slotAddr, 1).empty();
}

bool FindOneV120Var(const GameModule& game, V120Var& v)
{
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, v.cvarName, v.nameBytes);
    if (!namePtr) {
        Log("[v120] %s name not found uniquely: disabled", v.logName);
        return false;
    }

    if (v.kind == V120Kind::TaskPrio) {
        auto regHits = FindRipRefs(game.text, kRegTaskPrio, 10, 14, namePtr, 8);
        if (regHits.size() != 1) {
            Log("[v120] %s TaskPrio reg matched %zu times: disabled", v.logName, regHits.size());
            return false;
        }
        uint8_t* const site = regHits[0];
        uint8_t* const objAddr = RipTarget(site, 3, 7);
        uint8_t* const ctor = RipTarget(site + 27, 1, 5);
        uint8_t* const slotAddr = objAddr + 0x30;
        if ((reinterpret_cast<uintptr_t>(slotAddr) & 3u) != 0 ||
            !game.data.Contains(slotAddr, sizeof(int32_t) * 3) ||
            !game.text.Contains(ctor, 0x110)) {
            Log("[v120] %s TaskPrio pointers out of range: disabled", v.logName);
            return false;
        }

        const Section ctorWindow{ctor, (std::min)(ctor + 0x110, game.text.end)};
        if (FindPatternAll(ctorWindow, kCtorTaskPrioStore, 4).size() != 1) {
            Log("[v120] %s TaskPrio ctor store mismatch: disabled", v.logName);
            return false;
        }

        if (!HasTaskPrioReader(game, slotAddr)) {
            Log("[v120] %s has 0 .text readers at data+0x%zX: disabled",
                v.logName, static_cast<size_t>(slotAddr - game.base));
            return false;
        }

        v.addr = slotAddr;
        return true;
    }

    if (v.kind == V120Kind::RefInt) {
        auto regHits = FindRipRefs(game.text, kRegCvarRef, 3, 7, namePtr, 8);
        size_t ctorCallOffset = 21;
        if (regHits.empty()) {
            regHits = FindRipRefs(game.text, kRegCvarRefEmptyHelp, 3, 7, namePtr, 8);
            ctorCallOffset = 17;
        }
        if (regHits.size() != 1) {
            Log("[v120] %s RefInt reg matched %zu times: disabled", v.logName, regHits.size());
            return false;
        }
        uint8_t* const site = regHits[0];
        uint8_t* const varAddr = RipTarget(site + 7, 3, 7);
        uint8_t* const ctor = RipTarget(site + ctorCallOffset, 1, 5);
        if ((reinterpret_cast<uintptr_t>(varAddr) & 3u) != 0 ||
            !game.data.Contains(varAddr, sizeof(LONG)) ||
            !game.text.Contains(ctor, 0x60)) {
            Log("[v120] %s RefInt pointers out of range: disabled", v.logName);
            return false;
        }

        const Section ctorWindow{ctor, (std::min)(ctor + 0x60, game.text.end)};
        if (FindPatternAll(ctorWindow, kCtorRefInt, 4).size() != 1) {
            Log("[v120] %s ctor vtable mismatch: disabled", v.logName);
            return false;
        }

        if (!HasRefIntReader(game, varAddr)) {
            Log("[v120] %s has 0 .text readers at data+0x%zX: disabled",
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
        Log("[v120] %s TCV reg matched %zu times: disabled", v.logName, regHits.size());
        return false;
    }

    uint8_t* const site = regHits[0];
    uint8_t* const autoVar = RipTarget(site, 3, 7);
    uint8_t* const ctor = RipTarget(site + ctorCallOffset, 1, 5);
    uint8_t* const slotAddr = autoVar + 0x10;
    if ((reinterpret_cast<uintptr_t>(autoVar) & 7u) != 0 ||
        !game.data.Contains(slotAddr, sizeof(void*)) ||
        !game.text.Contains(ctor, 0x80)) {
        Log("[v120] %s TCV pointers out of range: disabled", v.logName);
        return false;
    }

    const Section ctorWindow{ctor, (std::min)(ctor + 0x80, game.text.end)};
    if (FindPatternAll(ctorWindow, kCtorAsIntStore, 4).size() != 1) {
        Log("[v120] %s ctor vtable store mismatch: disabled", v.logName);
        return false;
    }

    if (!HasTcvReader(game, slotAddr)) {
        Log("[v120] %s has 0 .text readers at data+0x%zX: disabled",
            v.logName, static_cast<size_t>(slotAddr - game.base));
        return false;
    }

    v.addr = slotAddr;
    return true;
}

void EnsureV120EntrySearched(V120Var& v)
{
    if (v.searched) return;
    v.searched = true;
    if (g_initTickMs == 0) g_initTickMs = GetTickCount64();
    if (FindOneV120Var(Game(), v)) {
        Log("[v120] located %s at data+0x%zX",
            v.logName, static_cast<size_t>(static_cast<uint8_t*>(v.addr) - Game().base));
    }
}

void WriteTcvInt(int32_t* values, int32_t val)
{
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&values[0]), val);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&values[1]), val);
}

void ApplyOneV120Var(V120Var& v, bool enabled, int32_t targetVal)
{
    if (!v.addr) return;
    if (!enabled) v.yielded = false;

    const bool canReapplyStartup = (g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs);

    if (v.kind == V120Kind::TaskPrio || v.kind == V120Kind::RefInt) {
        auto* const slot = static_cast<volatile LONG*>(v.addr);
        const LONG cur = *slot;
        if (!enabled) {
            if (v.ours) {
                v.ours = false;
                if (cur == v.applied) {
                    InterlockedExchange(slot, v.stockVal);
                    v.applied = 0;
                    Log("[v120] %s restored to %d", v.logName, v.stockVal);
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (cur == v.stockVal) {
                InterlockedExchange(slot, targetVal);
                v.ours = true;
                v.applied = targetVal;
                Log("[v120] %s set to %d (was %d)", v.logName, targetVal, v.stockVal);
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[v120] %s is already %ld (external config): left untouched", v.logName, cur);
            }
        } else if (v.ours) {
            if (cur != v.applied) {
                if (cur == v.stockVal && canReapplyStartup) {
                    InterlockedExchange(slot, targetVal);
                    v.applied = targetVal;
                    Log("[v120] %s re-applied to %d after engine startup init", v.logName, targetVal);
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[v120] %s changed externally to %ld: yielding", v.logName, cur);
                }
            } else if (v.applied != targetVal) {
                InterlockedExchange(slot, targetVal);
                v.applied = targetVal;
                Log("[v120] %s updated to %d", v.logName, targetVal);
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
                Log("[v120] %s restored to %d", v.logName, v.stockVal);
            }
        }
        return;
    }
    if (!v.ours && !v.yielded) {
        if (values[0] == v.stockVal && values[1] == v.stockVal) {
            WriteTcvInt(values, targetVal);
            v.ours = true;
            v.applied = targetVal;
            Log("[v120] %s set to %d (was %d)", v.logName, targetVal, v.stockVal);
        } else if (!v.reportedOther) {
            v.reportedOther = true;
            Log("[v120] %s is already %d/%d (external config): left untouched",
                v.logName, values[0], values[1]);
        }
    } else if (v.ours) {
        if (values[0] != v.applied || values[1] != v.applied) {
            if (values[0] == v.stockVal && values[1] == v.stockVal && canReapplyStartup) {
                WriteTcvInt(values, targetVal);
                v.applied = targetVal;
                Log("[v120] %s re-applied to %d after engine startup init", v.logName, targetVal);
            } else {
                v.ours = false;
                v.yielded = true;
                v.applied = 0;
                Log("[v120] %s changed externally to %d/%d: yielding",
                    v.logName, values[0], values[1]);
            }
        } else if (v.applied != targetVal) {
            WriteTcvInt(values, targetVal);
            v.applied = targetVal;
            Log("[v120] %s updated to %d", v.logName, targetVal);
        }
    }
}

void BuildTargets(const Config& cfg, bool active, bool (&enableOut)[kV120VarCount], int32_t (&valOut)[kV120VarCount])
{
    enableOut[0] = active && cfg.ioDispatcherTaskPriority;
    valOut[0] = 0;

    enableOut[1] = active && cfg.asyncIoCpuWorkPriority;
    valOut[1] = 0;

    enableOut[2] = active && cfg.chaosDeferNarrowPhase;
    valOut[2] = 1;

    enableOut[3] = active && cfg.naniteBinningTechnique;
    valOut[3] = 1;

    enableOut[4] = active && cfg.forceParallelAnimUpdate;
    valOut[4] = 1;

    enableOut[5] = active && cfg.rhiMinDrawsPerParallelCmdList > 0 && cfg.rhiMinDrawsPerParallelCmdList != 64;
    valOut[5] = cfg.rhiMinDrawsPerParallelCmdList;

    enableOut[6] = active && cfg.d3d12ZeroBufferSizeMB > 0 && cfg.d3d12ZeroBufferSizeMB != 4;
    valOut[6] = cfg.d3d12ZeroBufferSizeMB;
}

}  // namespace

bool FindV120Tweaks()
{
    int found = 0;
    for (auto& v : g_v120Vars) {
        EnsureV120EntrySearched(v);
        if (v.addr) ++found;
    }
    Log("[v120] located %d/%zu v1.2.0 CVars", found, kV120VarCount);
    return found > 0;
}

void ApplyV120Tweaks(const Config& cfg, bool active)
{
    bool enabled[kV120VarCount]{};
    int32_t targets[kV120VarCount]{};
    BuildTargets(cfg, active, enabled, targets);

    for (size_t i = 0; i < kV120VarCount; ++i) {
        if (enabled[i] && !g_v120Vars[i].searched) {
            EnsureV120EntrySearched(g_v120Vars[i]);
        }
        ApplyOneV120Var(g_v120Vars[i], enabled[i], targets[i]);
    }
}

#ifdef S2PF_SELFTEST
size_t V120TweaksFoundCountForTest()
{
    size_t n = 0;
    for (const auto& v : g_v120Vars) {
        if (v.addr) ++n;
    }
    return n;
}

void V120TweaksSeedTaskPrioForTest()
{
    FindV120Tweaks();
    for (const auto& v : g_v120Vars) {
        if (v.kind == V120Kind::TaskPrio && v.addr) {
            *static_cast<volatile LONG*>(v.addr) = v.stockVal;
        }
    }
}

bool V120TweaksVerifyDynamicForTest(const GameModule& game)
{
    for (size_t i = 0; i < kV120VarCount; ++i) {
        const auto& v = g_v120Vars[i];
        const size_t sz = (v.kind == V120Kind::TaskPrio || v.kind == V120Kind::RefInt)
                              ? sizeof(LONG)
                              : sizeof(void*);
        if (!v.addr || !game.data.Contains(v.addr, sz)) return false;
        for (size_t j = 0; j < i; ++j) {
            if (g_v120Vars[j].addr == v.addr) return false;
        }
        if (v.kind == V120Kind::TaskPrio || v.kind == V120Kind::RefInt) {
            const LONG cur = *static_cast<const volatile LONG*>(v.addr);
            if (!v.ours || cur != v.applied || v.applied == v.stockVal) return false;
        }
    }
    return true;
}

bool V120TweaksVerifyRestoredForTest()
{
    for (const auto& v : g_v120Vars) {
        if (!v.addr) return false;
        if (v.ours) return false;
        if (v.kind == V120Kind::TaskPrio || v.kind == V120Kind::RefInt) {
            if (*static_cast<const volatile LONG*>(v.addr) != v.stockVal) return false;
        }
    }
    return true;
}

bool V120TweaksUnitTest()
{
    volatile LONG ioDispPrioVal = 0x800;
    volatile LONG asyncIoPrioVal = 0x800;
    volatile LONG chaosDeferVal = 0;
    volatile LONG naniteBinVal = 0;
    int32_t animForceVals[2] = {0, 0};
    int32_t* volatile animForceSlot = animForceVals;
    int32_t rhiMinDrawsVals[2] = {64, 64};
    int32_t* volatile rhiMinDrawsSlot = rhiMinDrawsVals;
    int32_t zeroBufVals[2] = {4, 4};
    int32_t* volatile zeroBufSlot = zeroBufVals;

    V120Var saved[kV120VarCount]{};
    std::memcpy(saved, g_v120Vars, sizeof(g_v120Vars));
    const ULONGLONG savedInit = g_initTickMs;

    auto restoreState = [&]() {
        std::memcpy(g_v120Vars, saved, sizeof(g_v120Vars));
        g_initTickMs = savedInit;
    };

    for (auto& v : g_v120Vars) {
        v.addr = nullptr;
        v.searched = true;
        v.ours = false;
        v.applied = 0;
        v.reportedOther = false;
        v.yielded = false;
    }
    g_v120Vars[0].addr = const_cast<void*>(static_cast<const volatile void*>(&ioDispPrioVal));
    g_v120Vars[1].addr = const_cast<void*>(static_cast<const volatile void*>(&asyncIoPrioVal));
    g_v120Vars[2].addr = const_cast<void*>(static_cast<const volatile void*>(&chaosDeferVal));
    g_v120Vars[3].addr = const_cast<void*>(static_cast<const volatile void*>(&naniteBinVal));
    g_v120Vars[4].addr = const_cast<void*>(static_cast<const volatile void*>(&animForceSlot));
    g_v120Vars[5].addr = const_cast<void*>(static_cast<const volatile void*>(&rhiMinDrawsSlot));
    g_v120Vars[6].addr = const_cast<void*>(static_cast<const volatile void*>(&zeroBufSlot));
    g_initTickMs = 0;

    Config testCfg{};
    testCfg.ioDispatcherTaskPriority = true;
    testCfg.asyncIoCpuWorkPriority = true;
    testCfg.chaosDeferNarrowPhase = true;
    testCfg.naniteBinningTechnique = true;
    testCfg.forceParallelAnimUpdate = true;
    testCfg.rhiMinDrawsPerParallelCmdList = 32;
    testCfg.d3d12ZeroBufferSizeMB = 16;

    ApplyV120Tweaks(testCfg, true);
    if (ioDispPrioVal != 0 || asyncIoPrioVal != 0 ||
        chaosDeferVal != 1 || naniteBinVal != 1 ||
        animForceVals[0] != 1 || animForceVals[1] != 1 ||
        rhiMinDrawsVals[0] != 32 || rhiMinDrawsVals[1] != 32 ||
        zeroBufVals[0] != 16 || zeroBufVals[1] != 16) {
        restoreState();
        return false;
    }

    // External override on chaosDeferVal must yield cleanly without disturbing other entries.
    chaosDeferVal = 2;
    ApplyV120Tweaks(testCfg, true);
    if (chaosDeferVal != 2 || naniteBinVal != 1 || zeroBufVals[0] != 16) {
        restoreState();
        return false;
    }

    // Disable must keep externally overridden chaosDeferVal=2 while restoring all others cleanly.
    ApplyV120Tweaks(testCfg, false);
    if (chaosDeferVal != 2 ||
        ioDispPrioVal != 0x800 || asyncIoPrioVal != 0x800 ||
        naniteBinVal != 0 ||
        animForceVals[0] != 0 || animForceVals[1] != 0 ||
        rhiMinDrawsVals[0] != 64 || rhiMinDrawsVals[1] != 64 ||
        zeroBufVals[0] != 4 || zeroBufVals[1] != 4) {
        restoreState();
        return false;
    }

    restoreState();
    return true;
}
#endif

}  // namespace s2pf

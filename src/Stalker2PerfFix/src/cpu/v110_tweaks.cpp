// Verified v1.1.0 optimizations ([v110], 4 active zero-loss CVars):
//   TaskGraph.TaskPriorities.NavTriggerAsyncQueries              TaskPrio (0x800->0)
//   p.Chaos.AABBTransform.Optimized                              RefBool  (0->1)
//   r.HalfResDepthNoFastClear                                    TcvInt   (1->0)
//   wp.Runtime.TaskPriorities.AsyncUpdateStreamingStateTask      TaskPrio (0x800->0)
#include "common.h"

#include <algorithm>
#include <cstring>

namespace s2pf {
namespace {

enum class V110Kind { TaskPrio, RefBool, TcvInt };

struct V110Var {
    const char* logName;
    const wchar_t* cvarName;
    size_t nameBytes;
    V110Kind kind;
    int32_t stockVal;
    int32_t defaultTargetOn;
    void* addr = nullptr;
    bool searched = false;
    bool ours = false;
    int32_t applied = 0;
    bool reportedOther = false;
    bool yielded = false;
};

constexpr wchar_t kNavQueryPriority[] = L"TaskGraph.TaskPriorities.NavTriggerAsyncQueries";
constexpr wchar_t kChaosOptimizedAabb[] = L"p.Chaos.AABBTransform.Optimized";
constexpr wchar_t kHalfResDepthNoFastClear[] = L"r.HalfResDepthNoFastClear";
constexpr wchar_t kWpAsyncStreamingPriority[] = L"wp.Runtime.TaskPriorities.AsyncUpdateStreamingStateTask";

V110Var g_v110Vars[] = {
    {"Nav.TriggerAsyncQueriesPriority", kNavQueryPriority, sizeof(kNavQueryPriority), V110Kind::TaskPrio, 0x800, 0},
    {"Chaos.OptimizedAabbTransform", kChaosOptimizedAabb, sizeof(kChaosOptimizedAabb), V110Kind::RefBool, 0, 1},
    {"Depth.HalfResNoFastClear", kHalfResDepthNoFastClear, sizeof(kHalfResDepthNoFastClear), V110Kind::TcvInt, 1, 0},
    {"WP.AsyncStreamingTaskPriority", kWpAsyncStreamingPriority, sizeof(kWpAsyncStreamingPriority), V110Kind::TaskPrio, 0x800, 0},
};

constexpr size_t kV110VarCount = sizeof(g_v110Vars) / sizeof(g_v110Vars[0]);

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
constexpr char kReadMovEax[]  = "8B 05 ?? ?? ?? ??";

constexpr char kRegCvarRef[] =
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 05 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "E8 ?? ?? ?? ??";
constexpr char kCtorRefBool[] = "FF 50 40";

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

constexpr char kReadCmpByteZero[] = "80 3D ?? ?? ?? ?? 00";
constexpr char kReadMovCl[] = "8A 0D ?? ?? ?? ??";
constexpr char kReadMovBl[] = "8A 1D ?? ?? ?? ??";

constexpr char kReadMovRax[] = "48 8B 05 ?? ?? ?? ??";
constexpr char kReadMovRsi[] = "48 8B 35 ?? ?? ?? ??";
constexpr char kReadMovR13[] = "4C 8B 2D ?? ?? ?? ??";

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

bool HasRefBoolReader(const GameModule& game, const uint8_t* varAddr)
{
    return !FindRipRefs(game.text, kReadCmpByteZero, 2, 7, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovCl, 2, 6, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovBl, 2, 6, varAddr, 1).empty();
}

bool HasTcvReader(const GameModule& game, const uint8_t* slotAddr)
{
    return !FindRipRefs(game.text, kReadMovRax, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRsi, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovR13, 3, 7, slotAddr, 1).empty();
}

bool FindOneV110Var(const GameModule& game, V110Var& v)
{
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, v.cvarName, v.nameBytes);
    if (!namePtr) {
        Log("[v110] %s name not found uniquely: disabled", v.logName);
        return false;
    }

    if (v.kind == V110Kind::TaskPrio) {
        auto regHits = FindRipRefs(game.text, kRegTaskPrio, 10, 14, namePtr, 8);
        if (regHits.size() != 1) {
            Log("[v110] %s TaskPrio reg matched %zu times: disabled", v.logName, regHits.size());
            return false;
        }
        uint8_t* const site = regHits[0];
        uint8_t* const objAddr = RipTarget(site, 3, 7);
        uint8_t* const ctor = RipTarget(site + 27, 1, 5);
        uint8_t* const slotAddr = objAddr + 0x30;
        if ((reinterpret_cast<uintptr_t>(slotAddr) & 3u) != 0 ||
            !game.data.Contains(slotAddr, sizeof(int32_t) * 3) ||
            !game.text.Contains(ctor, 0x110)) {
            Log("[v110] %s TaskPrio pointers out of range: disabled", v.logName);
            return false;
        }

        const Section ctorWindow{ctor, (std::min)(ctor + 0x110, game.text.end)};
        if (FindPatternAll(ctorWindow, kCtorTaskPrioStore, 4).size() != 1) {
            Log("[v110] %s TaskPrio ctor store mismatch: disabled", v.logName);
            return false;
        }

        if (!HasTaskPrioReader(game, slotAddr)) {
            Log("[v110] %s has 0 .text readers at data+0x%zX: disabled",
                v.logName, static_cast<size_t>(slotAddr - game.base));
            return false;
        }

        v.addr = slotAddr;
        return true;
    }

    if (v.kind == V110Kind::RefBool) {
        auto regHits = FindRipRefs(game.text, kRegCvarRef, 3, 7, namePtr, 8);
        if (regHits.size() != 1) {
            Log("[v110] %s Ref reg matched %zu times: disabled", v.logName, regHits.size());
            return false;
        }
        uint8_t* const site = regHits[0];
        uint8_t* const varAddr = RipTarget(site + 7, 3, 7);
        uint8_t* const ctor = RipTarget(site + 21, 1, 5);
        if (!game.data.Contains(varAddr, sizeof(uint8_t)) ||
            !game.text.Contains(ctor, 0x60)) {
            Log("[v110] %s Ref pointers out of range: disabled", v.logName);
            return false;
        }

        const Section ctorWindow{ctor, (std::min)(ctor + 0x60, game.text.end)};
        if (FindPatternAll(ctorWindow, kCtorRefBool, 4).size() != 1) {
            Log("[v110] %s ctor vtable mismatch: disabled", v.logName);
            return false;
        }

        if (!HasRefBoolReader(game, varAddr)) {
            Log("[v110] %s has 0 .text readers at data+0x%zX: disabled",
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
        Log("[v110] %s TCV reg matched %zu times: disabled", v.logName, regHits.size());
        return false;
    }

    uint8_t* const site = regHits[0];
    uint8_t* const autoVar = RipTarget(site, 3, 7);
    uint8_t* const ctor = RipTarget(site + ctorCallOffset, 1, 5);
    uint8_t* const slotAddr = autoVar + 0x10;
    if ((reinterpret_cast<uintptr_t>(autoVar) & 7u) != 0 ||
        !game.data.Contains(slotAddr, sizeof(void*)) ||
        !game.text.Contains(ctor, 0x80)) {
        Log("[v110] %s TCV pointers out of range: disabled", v.logName);
        return false;
    }

    const Section ctorWindow{ctor, (std::min)(ctor + 0x80, game.text.end)};
    if (FindPatternAll(ctorWindow, kCtorAsIntStore, 4).size() != 1) {
        Log("[v110] %s ctor vtable store mismatch: disabled", v.logName);
        return false;
    }

    if (!HasTcvReader(game, slotAddr)) {
        Log("[v110] %s has 0 .text readers at data+0x%zX: disabled",
            v.logName, static_cast<size_t>(slotAddr - game.base));
        return false;
    }

    v.addr = slotAddr;
    return true;
}

void EnsureV110EntrySearched(V110Var& v)
{
    if (v.searched) return;
    v.searched = true;
    if (g_initTickMs == 0) g_initTickMs = GetTickCount64();
    if (FindOneV110Var(Game(), v)) {
        Log("[v110] located %s at data+0x%zX",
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

void ApplyOneV110Var(V110Var& v, bool enabled, int32_t targetVal)
{
    if (!v.addr) return;
    if (!enabled) v.yielded = false;

    const bool canReapplyStartup = (g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs);

    if (v.kind == V110Kind::TaskPrio) {
        auto* const slot = static_cast<volatile LONG*>(v.addr);
        const LONG cur = *slot;
        if (!enabled) {
            if (v.ours) {
                v.ours = false;
                if (cur == v.applied) {
                    InterlockedExchange(slot, v.stockVal);
                    v.applied = 0;
                    Log("[v110] %s restored to %d", v.logName, v.stockVal);
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (cur == v.stockVal) {
                InterlockedExchange(slot, targetVal);
                v.ours = true;
                v.applied = targetVal;
                Log("[v110] %s set to %d (was %d)", v.logName, targetVal, v.stockVal);
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[v110] %s is already %ld (external config): left untouched", v.logName, cur);
            }
        } else if (v.ours) {
            if (cur != v.applied) {
                if (cur == v.stockVal && canReapplyStartup) {
                    InterlockedExchange(slot, targetVal);
                    v.applied = targetVal;
                    Log("[v110] %s re-applied to %d after engine startup init", v.logName, targetVal);
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[v110] %s changed externally to %ld: yielding", v.logName, cur);
                }
            } else if (v.applied != targetVal) {
                InterlockedExchange(slot, targetVal);
                v.applied = targetVal;
                Log("[v110] %s updated to %d", v.logName, targetVal);
            }
        }
        return;
    }

    if (v.kind == V110Kind::RefBool) {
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
                    Log("[v110] %s restored to %u", v.logName, static_cast<unsigned>(stockB));
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (cur == stockB) {
                WriteRefBool(slot, targetB);
                v.ours = true;
                v.applied = targetB;
                Log("[v110] %s set to %u (was %u)",
                    v.logName, static_cast<unsigned>(targetB), static_cast<unsigned>(stockB));
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[v110] %s is already %u (external config): left untouched",
                    v.logName, static_cast<unsigned>(cur));
            }
        } else if (v.ours) {
            if (cur != static_cast<uint8_t>(v.applied)) {
                if (cur == stockB && canReapplyStartup) {
                    WriteRefBool(slot, targetB);
                    v.applied = targetB;
                    Log("[v110] %s re-applied to %u after engine startup init",
                        v.logName, static_cast<unsigned>(targetB));
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[v110] %s changed externally to %u: yielding",
                        v.logName, static_cast<unsigned>(cur));
                }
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
                Log("[v110] %s restored to %d", v.logName, v.stockVal);
            }
        }
        return;
    }
    if (!v.ours && !v.yielded) {
        if (values[0] == v.stockVal && values[1] == v.stockVal) {
            WriteTcvInt(values, targetVal);
            v.ours = true;
            v.applied = targetVal;
            Log("[v110] %s set to %d (was %d)", v.logName, targetVal, v.stockVal);
        } else if (!v.reportedOther) {
            v.reportedOther = true;
            Log("[v110] %s is already %d/%d (external config): left untouched",
                v.logName, values[0], values[1]);
        }
    } else if (v.ours) {
        if (values[0] != v.applied || values[1] != v.applied) {
            if (values[0] == v.stockVal && values[1] == v.stockVal && canReapplyStartup) {
                WriteTcvInt(values, targetVal);
                v.applied = targetVal;
                Log("[v110] %s re-applied to %d after engine startup init", v.logName, targetVal);
            } else {
                v.ours = false;
                v.yielded = true;
                v.applied = 0;
                Log("[v110] %s changed externally to %d/%d: yielding",
                    v.logName, values[0], values[1]);
            }
        } else if (v.applied != targetVal) {
            WriteTcvInt(values, targetVal);
            v.applied = targetVal;
            Log("[v110] %s updated to %d", v.logName, targetVal);
        }
    }
}

void BuildTargets(const Config& cfg, bool active, bool (&enableOut)[kV110VarCount], int32_t (&valOut)[kV110VarCount])
{
    enableOut[0] = active && cfg.navQueryPriority;
    valOut[0] = 0;

    enableOut[1] = active && cfg.chaosOptimizedAabb;
    valOut[1] = 1;

    enableOut[2] = active && cfg.halfResDepthFastClear;
    valOut[2] = 0;

    enableOut[3] = active && cfg.wpAsyncStreamingPriority;
    valOut[3] = 0;
}

}  // namespace

bool FindV110Tweaks()
{
    int found = 0;
    for (auto& v : g_v110Vars) {
        EnsureV110EntrySearched(v);
        if (v.addr) ++found;
    }
    Log("[v110] located %d/%zu v1.1.0 CVars", found, kV110VarCount);
    return found > 0;
}

void ApplyV110Tweaks(const Config& cfg, bool active)
{
    bool enabled[kV110VarCount]{};
    int32_t targets[kV110VarCount]{};
    BuildTargets(cfg, active, enabled, targets);

    for (size_t i = 0; i < kV110VarCount; ++i) {
        if (enabled[i] && !g_v110Vars[i].searched) {
            EnsureV110EntrySearched(g_v110Vars[i]);
        }
        ApplyOneV110Var(g_v110Vars[i], enabled[i], targets[i]);
    }
}

#ifdef S2PF_SELFTEST
size_t V110TweaksFoundCountForTest()
{
    size_t n = 0;
    for (const auto& v : g_v110Vars) {
        if (v.addr) ++n;
    }
    return n;
}

void V110TweaksSeedTaskPrioForTest()
{
    FindV110Tweaks();
    for (const auto& v : g_v110Vars) {
        if (v.kind == V110Kind::TaskPrio && v.addr) {
            *static_cast<volatile LONG*>(v.addr) = v.stockVal;
        }
    }
}

bool V110TweaksVerifyDynamicForTest(const GameModule& game)
{
    for (size_t i = 0; i < kV110VarCount; ++i) {
        const auto& v = g_v110Vars[i];
        const size_t sz = (v.kind == V110Kind::RefBool) ? sizeof(uint8_t)
                          : (v.kind == V110Kind::TaskPrio) ? sizeof(LONG)
                                                           : sizeof(void*);
        if (!v.addr || !game.data.Contains(v.addr, sz)) return false;
        for (size_t j = 0; j < i; ++j) {
            if (g_v110Vars[j].addr == v.addr) return false;
        }
        if (v.kind == V110Kind::TaskPrio) {
            const LONG cur = *static_cast<const volatile LONG*>(v.addr);
            if (!v.ours || cur != v.applied || v.applied == v.stockVal) return false;
        } else if (v.kind == V110Kind::RefBool) {
            const uint8_t cur = *static_cast<const volatile uint8_t*>(v.addr);
            if (!v.ours || cur != static_cast<uint8_t>(v.applied) || v.applied == v.stockVal) return false;
        }
    }
    return true;
}

bool V110TweaksVerifyRestoredForTest()
{
    for (const auto& v : g_v110Vars) {
        if (!v.addr) return false;
        if (v.ours) return false;
        if (v.kind == V110Kind::TaskPrio) {
            if (*static_cast<const volatile LONG*>(v.addr) != v.stockVal) return false;
        } else if (v.kind == V110Kind::RefBool) {
            if (*static_cast<const volatile uint8_t*>(v.addr) != static_cast<uint8_t>(v.stockVal)) return false;
        }
    }
    return true;
}

bool V110TweaksUnitTest()
{
    volatile LONG navPrioVal = 0x800;
    uint8_t chaosOptBuf[4] = {0, 0x11, 0x22, 0x33};
    int32_t halfResVals[2] = {1, 1};
    int32_t* volatile halfResSlot = halfResVals;
    volatile LONG wpPrioVal = 0x800;

    V110Var saved[kV110VarCount]{};
    std::memcpy(saved, g_v110Vars, sizeof(g_v110Vars));
    const ULONGLONG savedInit = g_initTickMs;

    auto restoreState = [&]() {
        std::memcpy(g_v110Vars, saved, sizeof(g_v110Vars));
        g_initTickMs = savedInit;
    };

    for (auto& v : g_v110Vars) {
        v.addr = nullptr;
        v.searched = true;
        v.ours = false;
        v.applied = 0;
        v.reportedOther = false;
        v.yielded = false;
    }
    // 0: TaskPrio (0x800->0), 1: RefBool (0->1), 2: TcvInt inverted (1->0), 3: TaskPrio (0x800->0).
    g_v110Vars[0].addr = const_cast<void*>(static_cast<const volatile void*>(&navPrioVal));
    g_v110Vars[1].addr = const_cast<void*>(static_cast<const volatile void*>(chaosOptBuf));
    g_v110Vars[2].addr = const_cast<void*>(static_cast<const volatile void*>(&halfResSlot));
    g_v110Vars[3].addr = const_cast<void*>(static_cast<const volatile void*>(&wpPrioVal));
    g_initTickMs = 0;

    Config testCfg{};
    testCfg.navQueryPriority = true;
    testCfg.chaosOptimizedAabb = true;
    testCfg.halfResDepthFastClear = true;
    testCfg.wpAsyncStreamingPriority = true;

    ApplyV110Tweaks(testCfg, true);
    if (navPrioVal != 0 ||
        chaosOptBuf[0] != 1 || chaosOptBuf[1] != 0x11 || chaosOptBuf[2] != 0x22 || chaosOptBuf[3] != 0x33 ||
        halfResVals[0] != 0 || halfResVals[1] != 0 ||
        wpPrioVal != 0) {
        restoreState();
        return false;
    }

    // External override on navPrioVal must yield cleanly without disturbing other entries.
    navPrioVal = 0x400;
    ApplyV110Tweaks(testCfg, true);
    if (navPrioVal != 0x400 || halfResVals[0] != 0 || wpPrioVal != 0) {
        restoreState();
        return false;
    }

    // Disable must keep externally overridden navPrioVal=0x400 while restoring all others cleanly.
    ApplyV110Tweaks(testCfg, false);
    if (navPrioVal != 0x400 ||
        chaosOptBuf[0] != 0 || chaosOptBuf[1] != 0x11 || chaosOptBuf[2] != 0x22 || chaosOptBuf[3] != 0x33 ||
        halfResVals[0] != 1 || halfResVals[1] != 1 ||
        wpPrioVal != 0x800) {
        restoreState();
        return false;
    }

    restoreState();
    return true;
}
#endif

}  // namespace s2pf

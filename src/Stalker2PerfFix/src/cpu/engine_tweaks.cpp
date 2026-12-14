// Stage 4 Engine, Tick Batching, D3D12 Submission & Streaming Tweaks ([engine-tw]):
// Verified Engine.ini-derived CVars in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
// Active zero-loss (3):
//   tick.AllowBatchedTicks                      TcvInt  reg 0x0331C8DD -> slot data+0x0A25CE68 (stock 0 -> 1, reader 0x20302C0)
//   D3D12.MaxCommandsPerCommandList             RefInt  reg 0x03CB905E -> var  data+0x09ED2BDC (stock 10000 -> 20000, 25 readers e.g. 0x79DCA)
//   D3D12.InsertOuterOcclusionQuery             RefInt  reg 0x03CB94C7 -> var  data+0x0A1C8CDC (stock 0 -> 1, reader 0x10FE1B0)
// Opt-in streaming / memory (3, default 0):
//   s.AdaptiveAddToWorld.Enabled                RefInt  reg 0x03BC518F -> var  data+0x0A261680 (stock 0, reader 0x51C46)
//   wp.Runtime.UpdateStreaming.EnableAsyncUpdate RefBool reg 0x03DB447B -> var data+0x0A2639D0 (stock 0, reader 0x55B7A2)
//   r.Streaming.LimitPoolSizeToVRAM             TcvInt  reg 0x03DA9466 -> slot data+0x0A25BF58 (stock 0, reader 0x4C59ED)
#include "common.h"

#include <algorithm>
#include <cstring>

namespace s2pf {
namespace {

enum class TweakKind { RefInt, RefBool, TcvInt, TcvBool };

struct TweakVar {
    const char* logName;
    const wchar_t* cvarName;
    size_t nameBytes;
    TweakKind kind;
    int32_t stockVal;
    void* addr = nullptr;
    bool searched = false;
    bool ours = false;
    int32_t applied = 0;
    bool reportedOther = false;
    bool yielded = false;
};

constexpr wchar_t kAllowBatchedTicks[] = L"tick.AllowBatchedTicks";
constexpr wchar_t kD3d12MaxCommandsPerList[] = L"D3D12.MaxCommandsPerCommandList";
constexpr wchar_t kD3d12OuterOcclusionQuery[] = L"D3D12.InsertOuterOcclusionQuery";
constexpr wchar_t kAdaptiveAddToWorld[] = L"s.AdaptiveAddToWorld.Enabled";
constexpr wchar_t kWpAsyncUpdateStreaming[] = L"wp.Runtime.UpdateStreaming.EnableAsyncUpdate";
constexpr wchar_t kLimitPoolSizeToVram[] = L"r.Streaming.LimitPoolSizeToVRAM";

TweakVar g_tweakVars[] = {
    {"Tick.AllowBatchedTicks", kAllowBatchedTicks, sizeof(kAllowBatchedTicks), TweakKind::TcvInt, 0},
    {"D3D12.MaxCommandsPerList", kD3d12MaxCommandsPerList, sizeof(kD3d12MaxCommandsPerList), TweakKind::RefInt, 10000},
    {"D3D12.OuterOcclusionQuery", kD3d12OuterOcclusionQuery, sizeof(kD3d12OuterOcclusionQuery), TweakKind::RefInt, 0},
    {"Streaming.AdaptiveAddToWorld", kAdaptiveAddToWorld, sizeof(kAdaptiveAddToWorld), TweakKind::RefInt, 0},
    {"WP.AsyncUpdateStreaming", kWpAsyncUpdateStreaming, sizeof(kWpAsyncUpdateStreaming), TweakKind::RefBool, 0},
    {"Streaming.LimitPoolToVRAM", kLimitPoolSizeToVram, sizeof(kLimitPoolSizeToVram), TweakKind::TcvInt, 0},
};

constexpr size_t kTweakVarCount = sizeof(g_tweakVars) / sizeof(g_tweakVars[0]);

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

constexpr char kReadCmpDwordImm8[] = "83 3D ?? ?? ?? ?? ??";
constexpr char kReadMovEax[] = "8B 05 ?? ?? ?? ??";
constexpr char kReadMovEcx[] = "8B 0D ?? ?? ?? ??";
constexpr char kReadCmpByteZero[] = "80 3D ?? ?? ?? ?? 00";
constexpr char kReadMovRax[] = "48 8B 05 ?? ?? ?? ??";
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
    return !FindRipRefs(game.text, kReadCmpDwordImm8, 2, 7, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovEax, 2, 6, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovEcx, 2, 6, varAddr, 1).empty();
}

bool HasRefBoolReader(const GameModule& game, const uint8_t* varAddr)
{
    return !FindRipRefs(game.text, kReadCmpByteZero, 2, 7, varAddr, 1).empty();
}

bool HasTcvReader(const GameModule& game, const uint8_t* slotAddr)
{
    return !FindRipRefs(game.text, kReadMovRax, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovR14, 3, 7, slotAddr, 1).empty();
}

bool FindOneTweakVar(const GameModule& game, TweakVar& v)
{
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, v.cvarName, v.nameBytes);
    if (!namePtr) {
        Log("[engine-tw] %s name not found uniquely: disabled", v.logName);
        return false;
    }

    if (v.kind == TweakKind::RefInt || v.kind == TweakKind::RefBool) {
        const auto regHits = FindRipRefs(game.text, kRegCvarRef, 3, 7, namePtr, 8);
        if (regHits.size() != 1) {
            Log("[engine-tw] %s Ref reg matched %zu times: disabled", v.logName, regHits.size());
            return false;
        }
        uint8_t* const site = regHits[0];
        uint8_t* const varAddr = RipTarget(site + 7, 3, 7);
        uint8_t* const ctor = RipTarget(site + 21, 1, 5);
        const size_t valSize = (v.kind == TweakKind::RefInt) ? sizeof(int32_t) : sizeof(uint8_t);
        if (v.kind == TweakKind::RefInt && (reinterpret_cast<uintptr_t>(varAddr) & 3u) != 0) {
            Log("[engine-tw] %s RefInt var misaligned: disabled", v.logName);
            return false;
        }
        if (!game.data.Contains(varAddr, valSize) || !game.text.Contains(ctor, 0x60)) {
            Log("[engine-tw] %s Ref pointers out of range: disabled", v.logName);
            return false;
        }

        const Section ctorWindow{ctor, (std::min)(ctor + 0x60, game.text.end)};
        const char* const ctorSig = (v.kind == TweakKind::RefInt) ? kCtorRefInt : kCtorRefBool;
        if (FindPatternAll(ctorWindow, ctorSig, 4).size() != 1) {
            Log("[engine-tw] %s ctor vtable mismatch: disabled", v.logName);
            return false;
        }

        const bool hasReader = (v.kind == TweakKind::RefInt) ? HasRefIntReader(game, varAddr)
                                                             : HasRefBoolReader(game, varAddr);
        if (!hasReader) {
            Log("[engine-tw] %s has 0 .text readers at data+0x%zX: disabled",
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
        Log("[engine-tw] %s TCV reg matched %zu times: disabled", v.logName, regHits.size());
        return false;
    }

    uint8_t* const site = regHits[0];
    uint8_t* const autoVar = RipTarget(site, 3, 7);
    uint8_t* const ctor = RipTarget(site + ctorCallOffset, 1, 5);
    uint8_t* const slotAddr = autoVar + 0x10;
    if ((reinterpret_cast<uintptr_t>(autoVar) & 7u) != 0 ||
        !game.data.Contains(slotAddr, sizeof(void*)) ||
        !game.text.Contains(ctor, 0x80)) {
        Log("[engine-tw] %s TCV pointers out of range: disabled", v.logName);
        return false;
    }

    const Section ctorWindow{ctor, (std::min)(ctor + 0x80, game.text.end)};
    const char* const ctorSig = (v.kind == TweakKind::TcvInt) ? kCtorAsIntStore : kCtorAsBoolStore;
    if (FindPatternAll(ctorWindow, ctorSig, 4).size() != 1) {
        Log("[engine-tw] %s ctor vtable store mismatch: disabled", v.logName);
        return false;
    }

    if (!HasTcvReader(game, slotAddr)) {
        Log("[engine-tw] %s has 0 .text readers at data+0x%zX: disabled",
            v.logName, static_cast<size_t>(slotAddr - game.base));
        return false;
    }

    v.addr = slotAddr;
    return true;
}

void EnsureTweakEntrySearched(TweakVar& v)
{
    if (v.searched) return;
    v.searched = true;
    if (g_initTickMs == 0) g_initTickMs = GetTickCount64();
    if (FindOneTweakVar(Game(), v)) {
        Log("[engine-tw] located %s at data+0x%zX",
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

void ApplyOneTweakVar(TweakVar& v, bool enabled, int targetVal)
{
    if (!v.addr) return;
    if (!enabled) v.yielded = false;

    const bool canReapplyStartup = (g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs);

    if (v.kind == TweakKind::RefInt) {
        auto* const slot = static_cast<volatile LONG*>(v.addr);
        const LONG cur = *slot;
        if (!enabled) {
            if (v.ours) {
                v.ours = false;
                if (cur == v.applied) {
                    InterlockedExchange(slot, v.stockVal);
                    v.applied = 0;
                    Log("[engine-tw] %s restored to %d", v.logName, v.stockVal);
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (cur == v.stockVal) {
                InterlockedExchange(slot, targetVal);
                v.ours = true;
                v.applied = targetVal;
                Log("[engine-tw] %s set to %d (was %d)", v.logName, targetVal, v.stockVal);
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[engine-tw] %s is already %ld (external config): left untouched", v.logName, cur);
            }
        } else if (v.ours) {
            if (cur != v.applied) {
                if (cur == v.stockVal && canReapplyStartup) {
                    InterlockedExchange(slot, targetVal);
                    v.applied = targetVal;
                    Log("[engine-tw] %s re-applied to %d after engine startup init", v.logName, targetVal);
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[engine-tw] %s changed externally to %ld: yielding", v.logName, cur);
                }
            } else if (targetVal != v.applied) {
                InterlockedExchange(slot, targetVal);
                v.applied = targetVal;
                Log("[engine-tw] %s updated to %d", v.logName, targetVal);
            }
        }
        return;
    }

    if (v.kind == TweakKind::RefBool) {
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
                    Log("[engine-tw] %s restored to %u", v.logName, static_cast<unsigned>(stockB));
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (cur == stockB) {
                WriteRefBool(slot, targetB);
                v.ours = true;
                v.applied = targetB;
                Log("[engine-tw] %s set to %u (was %u)",
                    v.logName, static_cast<unsigned>(targetB), static_cast<unsigned>(stockB));
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[engine-tw] %s is already %u (external config): left untouched",
                    v.logName, static_cast<unsigned>(cur));
            }
        } else if (v.ours) {
            if (cur != static_cast<uint8_t>(v.applied)) {
                if (cur == stockB && canReapplyStartup) {
                    WriteRefBool(slot, targetB);
                    v.applied = targetB;
                    Log("[engine-tw] %s re-applied to %u after engine startup init",
                        v.logName, static_cast<unsigned>(targetB));
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[engine-tw] %s changed externally to %u: yielding",
                        v.logName, static_cast<unsigned>(cur));
                }
            } else if (static_cast<int32_t>(targetB) != v.applied) {
                WriteRefBool(slot, targetB);
                v.applied = targetB;
                Log("[engine-tw] %s updated to %u", v.logName, static_cast<unsigned>(targetB));
            }
        }
        return;
    }

    if (v.kind == TweakKind::TcvInt) {
        int32_t* const values = *static_cast<int32_t* volatile*>(v.addr);
        if (!values) return;
        if (!enabled) {
            if (v.ours) {
                v.ours = false;
                if (values[0] == v.applied && values[1] == v.applied) {
                    WriteTcvInt(values, v.stockVal);
                    v.applied = 0;
                    Log("[engine-tw] %s restored to %d", v.logName, v.stockVal);
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (values[0] == v.stockVal && values[1] == v.stockVal) {
                WriteTcvInt(values, targetVal);
                v.ours = true;
                v.applied = targetVal;
                Log("[engine-tw] %s set to %d (was %d)", v.logName, targetVal, v.stockVal);
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[engine-tw] %s is already %d/%d (external config): left untouched",
                    v.logName, values[0], values[1]);
            }
        } else if (v.ours) {
            if (values[0] != v.applied || values[1] != v.applied) {
                if (values[0] == v.stockVal && values[1] == v.stockVal && canReapplyStartup) {
                    WriteTcvInt(values, targetVal);
                    v.applied = targetVal;
                    Log("[engine-tw] %s re-applied to %d after engine startup init", v.logName, targetVal);
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[engine-tw] %s changed externally to %d/%d: yielding",
                        v.logName, values[0], values[1]);
                }
            } else if (targetVal != v.applied) {
                WriteTcvInt(values, targetVal);
                v.applied = targetVal;
                Log("[engine-tw] %s updated to %d", v.logName, targetVal);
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
                Log("[engine-tw] %s restored to %u", v.logName, static_cast<unsigned>(stockB));
            }
        }
        return;
    }
    if (!v.ours && !v.yielded) {
        if (v0 == stockB && v1 == stockB) {
            WriteTcvBool(values, targetB);
            v.ours = true;
            v.applied = targetB;
            Log("[engine-tw] %s set to %u (was %u)",
                v.logName, static_cast<unsigned>(targetB), static_cast<unsigned>(stockB));
        } else if (!v.reportedOther) {
            v.reportedOther = true;
            Log("[engine-tw] %s is already %u/%u (external config): left untouched",
                v.logName, static_cast<unsigned>(v0), static_cast<unsigned>(v1));
        }
    } else if (v.ours) {
        if (v0 != static_cast<uint8_t>(v.applied) || v1 != static_cast<uint8_t>(v.applied)) {
            if (v0 == stockB && v1 == stockB && canReapplyStartup) {
                WriteTcvBool(values, targetB);
                v.applied = targetB;
                Log("[engine-tw] %s re-applied to %u after engine startup init",
                    v.logName, static_cast<unsigned>(targetB));
            } else {
                v.ours = false;
                v.yielded = true;
                v.applied = 0;
                Log("[engine-tw] %s changed externally to %u/%u: yielding",
                    v.logName, static_cast<unsigned>(v0), static_cast<unsigned>(v1));
            }
        } else if (static_cast<int32_t>(targetB) != v.applied) {
            WriteTcvBool(values, targetB);
            v.applied = targetB;
            Log("[engine-tw] %s updated to %u", v.logName, static_cast<unsigned>(targetB));
        }
    }
}

}  // namespace

bool FindEngineTweaks()
{
    int found = 0;
    for (auto& v : g_tweakVars) {
        EnsureTweakEntrySearched(v);
        if (v.addr) ++found;
    }
    Log("[engine-tw] located %d/%zu engine CVars", found, kTweakVarCount);
    return found > 0;
}

void ApplyEngineTweaks(
    bool allowBatchedTicks, int d3d12MaxCommandsPerList,
    bool d3d12OuterOcclusionQuery, bool adaptiveAddToWorld,
    bool wpAsyncStreamingUpdate, bool limitTexturePoolToVram)
{
    const bool enabled[kTweakVarCount] = {
        allowBatchedTicks,
        d3d12MaxCommandsPerList > 0 && d3d12MaxCommandsPerList != 10000,
        d3d12OuterOcclusionQuery,
        adaptiveAddToWorld,
        wpAsyncStreamingUpdate,
        limitTexturePoolToVram,
    };
    const int targets[kTweakVarCount] = {
        1,
        std::clamp(d3d12MaxCommandsPerList, 1000, 100000),
        1,
        1,
        1,
        1,
    };

    for (size_t i = 0; i < kTweakVarCount; ++i) {
        if (enabled[i] && !g_tweakVars[i].searched) {
            EnsureTweakEntrySearched(g_tweakVars[i]);
        }
        ApplyOneTweakVar(g_tweakVars[i], enabled[i], targets[i]);
    }
}

#ifdef S2PF_SELFTEST
size_t EngineTweaksFoundCountForTest()
{
    size_t n = 0;
    for (const auto& v : g_tweakVars) {
        if (v.addr) ++n;
    }
    return n;
}

bool EngineTweaksVerifyDynamicForTest(const GameModule& game)
{
    for (size_t i = 0; i < kTweakVarCount; ++i) {
        const auto& v = g_tweakVars[i];
        const size_t sz = (v.kind == TweakKind::RefBool) ? sizeof(uint8_t)
                          : (v.kind == TweakKind::RefInt) ? sizeof(LONG)
                                                          : sizeof(void*);
        if (!v.addr || !game.data.Contains(v.addr, sz)) return false;
        for (size_t j = 0; j < i; ++j) {
            if (g_tweakVars[j].addr == v.addr) return false;
        }
        if (v.kind == TweakKind::RefInt) {
            if (!v.ours || *static_cast<const volatile LONG*>(v.addr) != v.applied || v.applied == v.stockVal) return false;
        } else if (v.kind == TweakKind::RefBool) {
            if (!v.ours ||
                *static_cast<const volatile uint8_t*>(v.addr) != static_cast<uint8_t>(v.applied) ||
                v.applied == v.stockVal) {
                return false;
            }
        }
    }
    return true;
}

bool EngineTweaksVerifyRestoredForTest()
{
    for (const auto& v : g_tweakVars) {
        if (v.ours) return false;
        if (v.kind == TweakKind::RefInt) {
            if (*static_cast<const volatile LONG*>(v.addr) != v.stockVal) return false;
        } else if (v.kind == TweakKind::RefBool) {
            if (*static_cast<const volatile uint8_t*>(v.addr) != static_cast<uint8_t>(v.stockVal != 0 ? 1 : 0)) {
                return false;
            }
        }
    }
    return true;
}

bool EngineTweaksUnitTest()
{
    volatile LONG maxCmdVal = 10000;
    uint8_t wpAsyncBuf[4] = {0, 0xAA, 0xBB, 0xCC};
    int32_t batchVals[2] = {0, 0};
    int32_t* volatile batchSlot = batchVals;

    TweakVar saved[kTweakVarCount]{};
    std::memcpy(saved, g_tweakVars, sizeof(g_tweakVars));
    const ULONGLONG savedInit = g_initTickMs;

    auto restoreState = [&]() {
        std::memcpy(g_tweakVars, saved, sizeof(g_tweakVars));
        g_initTickMs = savedInit;
    };

    for (auto& v : g_tweakVars) {
        v.addr = nullptr;
        v.searched = true;
        v.ours = false;
        v.applied = 0;
        v.reportedOther = false;
        v.yielded = false;
    }
    g_tweakVars[0].addr = const_cast<void*>(static_cast<const volatile void*>(&batchSlot));
    g_tweakVars[1].addr = const_cast<void*>(static_cast<const volatile void*>(&maxCmdVal));
    g_tweakVars[4].addr = const_cast<void*>(static_cast<const volatile void*>(wpAsyncBuf));
    g_initTickMs = 0;

    ApplyEngineTweaks(true, 20000, false, false, true, false);
    if (maxCmdVal != 20000 ||
        wpAsyncBuf[0] != 1 || wpAsyncBuf[1] != 0xAA || wpAsyncBuf[2] != 0xBB || wpAsyncBuf[3] != 0xCC ||
        batchVals[0] != 1 || batchVals[1] != 1) {
        restoreState();
        return false;
    }

    // Live update D3D12.MaxCommandsPerList from 20000 -> 30000.
    ApplyEngineTweaks(true, 30000, false, false, true, false);
    if (maxCmdVal != 30000) {
        restoreState();
        return false;
    }

    // External override on RefInt must yield cleanly without disturbing other entries.
    maxCmdVal = 12345;
    ApplyEngineTweaks(true, 30000, false, false, true, false);
    if (maxCmdVal != 12345 || wpAsyncBuf[0] != 1 || batchVals[0] != 1 || batchVals[1] != 1) {
        restoreState();
        return false;
    }

    // Disable must keep yielded RefInt at 12345 and restore RefBool (0) + TcvInt (0).
    ApplyEngineTweaks(false, 0, false, false, false, false);
    if (maxCmdVal != 12345 ||
        wpAsyncBuf[0] != 0 || wpAsyncBuf[1] != 0xAA || wpAsyncBuf[2] != 0xBB || wpAsyncBuf[3] != 0xCC ||
        batchVals[0] != 0 || batchVals[1] != 0) {
        restoreState();
        return false;
    }

    restoreState();
    return true;
}
#endif

}  // namespace s2pf

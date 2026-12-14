// Stage 6 RAM / IoStore Streaming Cache, Render Target Growth & UI Tweaks ([ram-io]):
// Verified CVars in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
// Active zero-loss (3):
//   s.IoDispatcherCacheSizeMB            RefInt  reg 0x03B31284 -> var  data+0x0A1169D8 (stock 0, reader 0x3903802)
//   s.IoDispatcherBufferMemoryMB         RefInt  reg 0x03B31222 -> var  data+0x09ED213C (stock 8, reader 0x39037DE)
//   r.SceneRenderTargetResizeMethod      TcvInt  reg 0x03B9A3DA -> slot data+0x0A19D290 (stock 0 -> 2, reader 0x40CBDB)
// Opt-in (3, default 0):
//   s.IoDispatcherDecompressionWorkerCount RefInt reg 0x03B31253 -> var data+0x09ED2140 (stock 4, reader 0x3903850)
//   D3D12.UseUpdateTexture3DComputeShader  TcvInt reg 0x03CB9DA6 -> slot data+0x0A1C90B8 (stock 0, reader 0x0F78F17)
//   Slate.EnableGlobalInvalidation         RefBool reg 0x03B6825E -> var data+0x0A0EC5B0 (stock 0, readers 0x440926B, 0x3651579)
#include "common.h"

#include <algorithm>
#include <cstring>

namespace s2pf {
namespace {

enum class RamIoKind { RefInt, RefBool, TcvInt };

struct RamIoVar {
    const char* logName;
    const wchar_t* cvarName;
    size_t nameBytes;
    RamIoKind kind;
    int32_t stockVal;
    void* addr = nullptr;
    bool searched = false;
    bool ours = false;
    int32_t applied = 0;
    bool reportedOther = false;
    bool yielded = false;
};

constexpr wchar_t kIoCacheSize[] = L"s.IoDispatcherCacheSizeMB";
constexpr wchar_t kIoBufferMem[] = L"s.IoDispatcherBufferMemoryMB";
constexpr wchar_t kIoDecompWorkers[] = L"s.IoDispatcherDecompressionWorkerCount";
constexpr wchar_t kRtResizeMethod[] = L"r.SceneRenderTargetResizeMethod";
constexpr wchar_t kD3d12Tex3dCompute[] = L"D3D12.UseUpdateTexture3DComputeShader";
constexpr wchar_t kSlateGlobalInvalidation[] = L"Slate.EnableGlobalInvalidation";

RamIoVar g_ramIoVars[] = {
    {"IoDispatcher.CacheSizeMB", kIoCacheSize, sizeof(kIoCacheSize), RamIoKind::RefInt, 0},
    {"IoDispatcher.BufferMemoryMB", kIoBufferMem, sizeof(kIoBufferMem), RamIoKind::RefInt, 8},
    {"IoDispatcher.DecompWorkers", kIoDecompWorkers, sizeof(kIoDecompWorkers), RamIoKind::RefInt, 4},
    {"RenderTarget.ResizeMethod", kRtResizeMethod, sizeof(kRtResizeMethod), RamIoKind::TcvInt, 0},
    {"D3D12.UpdateTex3DCompute", kD3d12Tex3dCompute, sizeof(kD3d12Tex3dCompute), RamIoKind::TcvInt, 0},
    {"Slate.GlobalInvalidation", kSlateGlobalInvalidation, sizeof(kSlateGlobalInvalidation), RamIoKind::RefBool, 0},
};

constexpr size_t kRamIoVarCount = sizeof(g_ramIoVars) / sizeof(g_ramIoVars[0]);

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

constexpr char kReadMovsxdRdx[] = "48 63 15 ?? ?? ?? ??";
constexpr char kReadMovEax[] = "8B 05 ?? ?? ?? ??";
constexpr char kReadCmpDwordImm8[] = "83 3D ?? ?? ?? ?? ??";
constexpr char kReadMovDl[] = "8A 15 ?? ?? ?? ??";
constexpr char kReadCmpBl[] = "38 1D ?? ?? ?? ??";
constexpr char kReadCmpByteZero[] = "80 3D ?? ?? ?? ?? 00";
constexpr char kReadMovRax[] = "48 8B 05 ?? ?? ?? ??";

ULONGLONG g_initTickMs = 0;
uint64_t g_totalPhysRam = 0;
bool g_loggedAutoTier = false;

uint64_t GetTotalPhysRam()
{
    if (g_totalPhysRam == 0) {
        MEMORYSTATUSEX ms{};
        ms.dwLength = sizeof(ms);
        if (GlobalMemoryStatusEx(&ms)) {
            g_totalPhysRam = ms.ullTotalPhys;
        }
    }
    return g_totalPhysRam;
}

int ResolveAutoIoCacheMB(uint64_t totalPhys)
{
    if (totalPhys >= (23ULL << 30)) return 128;
    if (totalPhys >= (15ULL << 30)) return 64;
    return 0;
}

int ResolveAutoIoBufferMB(uint64_t totalPhys)
{
    if (totalPhys >= (23ULL << 30)) return 32;
    if (totalPhys >= (15ULL << 30)) return 16;
    return 8;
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

bool HasRefIntReader(const GameModule& game, const uint8_t* varAddr)
{
    return !FindRipRefs(game.text, kReadMovsxdRdx, 3, 7, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovEax, 2, 6, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadCmpDwordImm8, 2, 7, varAddr, 1).empty();
}

bool HasRefBoolReader(const GameModule& game, const uint8_t* varAddr)
{
    return !FindRipRefs(game.text, kReadMovDl, 2, 6, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadCmpBl, 2, 6, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadCmpByteZero, 2, 7, varAddr, 1).empty();
}

bool HasTcvReader(const GameModule& game, const uint8_t* slotAddr)
{
    return !FindRipRefs(game.text, kReadMovRax, 3, 7, slotAddr, 1).empty();
}

bool FindOneRamIoVar(const GameModule& game, RamIoVar& v)
{
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, v.cvarName, v.nameBytes);
    if (!namePtr) {
        Log("[ram-io] %s name not found uniquely: disabled", v.logName);
        return false;
    }

    if (v.kind == RamIoKind::RefInt || v.kind == RamIoKind::RefBool) {
        const auto regHits = FindRipRefs(game.text, kRegCvarRef, 3, 7, namePtr, 8);
        if (regHits.size() != 1) {
            Log("[ram-io] %s Ref reg matched %zu times: disabled", v.logName, regHits.size());
            return false;
        }
        uint8_t* const site = regHits[0];
        uint8_t* const varAddr = RipTarget(site + 7, 3, 7);
        uint8_t* const ctor = RipTarget(site + 21, 1, 5);
        const size_t valSize = (v.kind == RamIoKind::RefInt) ? sizeof(int32_t) : sizeof(uint8_t);
        if (v.kind == RamIoKind::RefInt && (reinterpret_cast<uintptr_t>(varAddr) & 3u) != 0) {
            Log("[ram-io] %s RefInt var misaligned: disabled", v.logName);
            return false;
        }
        if (!game.data.Contains(varAddr, valSize) || !game.text.Contains(ctor, 0x60)) {
            Log("[ram-io] %s Ref pointers out of range: disabled", v.logName);
            return false;
        }

        const Section ctorWindow{ctor, (std::min)(ctor + 0x60, game.text.end)};
        const char* const ctorSig = (v.kind == RamIoKind::RefInt) ? kCtorRefInt : kCtorRefBool;
        if (FindPatternAll(ctorWindow, ctorSig, 4).size() != 1) {
            Log("[ram-io] %s ctor vtable mismatch: disabled", v.logName);
            return false;
        }

        const bool hasReader = (v.kind == RamIoKind::RefInt) ? HasRefIntReader(game, varAddr)
                                                             : HasRefBoolReader(game, varAddr);
        if (!hasReader) {
            Log("[ram-io] %s has 0 .text readers at data+0x%zX: disabled",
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
        Log("[ram-io] %s TCV reg matched %zu times: disabled", v.logName, regHits.size());
        return false;
    }

    uint8_t* const site = regHits[0];
    uint8_t* const autoVar = RipTarget(site, 3, 7);
    uint8_t* const ctor = RipTarget(site + ctorCallOffset, 1, 5);
    uint8_t* const slotAddr = autoVar + 0x10;
    if ((reinterpret_cast<uintptr_t>(autoVar) & 7u) != 0 ||
        !game.data.Contains(slotAddr, sizeof(void*)) ||
        !game.text.Contains(ctor, 0x80)) {
        Log("[ram-io] %s TCV pointers out of range: disabled", v.logName);
        return false;
    }

    const Section ctorWindow{ctor, (std::min)(ctor + 0x80, game.text.end)};
    if (FindPatternAll(ctorWindow, kCtorAsIntStore, 4).size() != 1) {
        Log("[ram-io] %s ctor vtable store mismatch: disabled", v.logName);
        return false;
    }

    if (!HasTcvReader(game, slotAddr)) {
        Log("[ram-io] %s has 0 .text readers at data+0x%zX: disabled",
            v.logName, static_cast<size_t>(slotAddr - game.base));
        return false;
    }

    v.addr = slotAddr;
    return true;
}

void EnsureRamIoEntrySearched(RamIoVar& v)
{
    if (v.searched) return;
    v.searched = true;
    if (g_initTickMs == 0) g_initTickMs = GetTickCount64();
    if (FindOneRamIoVar(Game(), v)) {
        Log("[ram-io] located %s at data+0x%zX",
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

void ApplyOneRamIoVar(RamIoVar& v, bool enabled, int targetVal)
{
    if (!v.addr) return;
    if (!enabled) v.yielded = false;

    const bool canReapplyStartup = (g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs);

    if (v.kind == RamIoKind::RefInt) {
        auto* const slot = static_cast<volatile LONG*>(v.addr);
        const LONG cur = *slot;
        if (!enabled) {
            if (v.ours) {
                v.ours = false;
                if (cur == v.applied) {
                    InterlockedExchange(slot, v.stockVal);
                    v.applied = 0;
                    Log("[ram-io] %s restored to %d", v.logName, v.stockVal);
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (cur == v.stockVal) {
                InterlockedExchange(slot, targetVal);
                v.ours = true;
                v.applied = targetVal;
                Log("[ram-io] %s set to %d (was %d)", v.logName, targetVal, v.stockVal);
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[ram-io] %s is already %ld (external config): left untouched", v.logName, cur);
            }
        } else if (v.ours) {
            if (cur != v.applied) {
                if (cur == v.stockVal && canReapplyStartup) {
                    InterlockedExchange(slot, targetVal);
                    v.applied = targetVal;
                    Log("[ram-io] %s re-applied to %d after engine startup init", v.logName, targetVal);
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[ram-io] %s changed externally to %ld: yielding", v.logName, cur);
                }
            } else if (targetVal != v.applied) {
                InterlockedExchange(slot, targetVal);
                v.applied = targetVal;
                Log("[ram-io] %s updated to %d", v.logName, targetVal);
            }
        }
        return;
    }

    if (v.kind == RamIoKind::RefBool) {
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
                    Log("[ram-io] %s restored to %u", v.logName, static_cast<unsigned>(stockB));
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (cur == stockB) {
                WriteRefBool(slot, targetB);
                v.ours = true;
                v.applied = targetB;
                Log("[ram-io] %s set to %u (was %u)",
                    v.logName, static_cast<unsigned>(targetB), static_cast<unsigned>(stockB));
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[ram-io] %s is already %u (external config): left untouched",
                    v.logName, static_cast<unsigned>(cur));
            }
        } else if (v.ours) {
            if (cur != static_cast<uint8_t>(v.applied)) {
                if (cur == stockB && canReapplyStartup) {
                    WriteRefBool(slot, targetB);
                    v.applied = targetB;
                    Log("[ram-io] %s re-applied to %u after engine startup init",
                        v.logName, static_cast<unsigned>(targetB));
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[ram-io] %s changed externally to %u: yielding",
                        v.logName, static_cast<unsigned>(cur));
                }
            } else if (static_cast<int32_t>(targetB) != v.applied) {
                WriteRefBool(slot, targetB);
                v.applied = targetB;
                Log("[ram-io] %s updated to %u", v.logName, static_cast<unsigned>(targetB));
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
                Log("[ram-io] %s restored to %d", v.logName, v.stockVal);
            }
        }
        return;
    }
    if (!v.ours && !v.yielded) {
        if (values[0] == v.stockVal && values[1] == v.stockVal) {
            WriteTcvInt(values, targetVal);
            v.ours = true;
            v.applied = targetVal;
            Log("[ram-io] %s set to %d (was %d)", v.logName, targetVal, v.stockVal);
        } else if (!v.reportedOther) {
            v.reportedOther = true;
            Log("[ram-io] %s is already %d/%d (external config): left untouched",
                v.logName, values[0], values[1]);
        }
    } else if (v.ours) {
        if (values[0] != v.applied || values[1] != v.applied) {
            if (values[0] == v.stockVal && values[1] == v.stockVal && canReapplyStartup) {
                WriteTcvInt(values, targetVal);
                v.applied = targetVal;
                Log("[ram-io] %s re-applied to %d after engine startup init", v.logName, targetVal);
            } else {
                v.ours = false;
                v.yielded = true;
                v.applied = 0;
                Log("[ram-io] %s changed externally to %d/%d: yielding",
                    v.logName, values[0], values[1]);
            }
        } else if (targetVal != v.applied) {
            WriteTcvInt(values, targetVal);
            v.applied = targetVal;
            Log("[ram-io] %s updated to %d", v.logName, targetVal);
        }
    }
}

}  // namespace

bool FindRamIoTweaks()
{
    int found = 0;
    for (auto& v : g_ramIoVars) {
        EnsureRamIoEntrySearched(v);
        if (v.addr) ++found;
    }
    Log("[ram-io] located %d/%zu RAM/I-O CVars", found, kRamIoVarCount);
    return found > 0;
}

void ApplyRamIoTweaks(
    int ioCacheMB, int ioBufferMB, int ioDecompWorkers,
    int sceneRtResizeMethod, bool d3d12UpdateTex3DCompute,
    bool slateGlobalInvalidation)
{
    int resolvedCacheMB = ioCacheMB;
    int resolvedBufMB = ioBufferMB;
    if (ioCacheMB < 0 || ioBufferMB < 0) {
        const uint64_t totalPhys = GetTotalPhysRam();
        if (ioCacheMB < 0) resolvedCacheMB = ResolveAutoIoCacheMB(totalPhys);
        if (ioBufferMB < 0) resolvedBufMB = ResolveAutoIoBufferMB(totalPhys);
        if (!g_loggedAutoTier) {
            g_loggedAutoTier = true;
            const double gib = static_cast<double>(totalPhys) / static_cast<double>(1ULL << 30);
            Log("[ram-io] auto memory tier (%.1f GiB RAM): IoDispatcherCache=%d MB, Buffer=%d MB",
                gib, resolvedCacheMB, resolvedBufMB);
        }
    }

    const bool enabled[kRamIoVarCount] = {
        resolvedCacheMB > 0,
        resolvedBufMB > 0 && resolvedBufMB != 8,
        ioDecompWorkers > 0 && ioDecompWorkers != 4,
        sceneRtResizeMethod > 0,
        d3d12UpdateTex3DCompute,
        slateGlobalInvalidation,
    };
    const int targets[kRamIoVarCount] = {
        std::clamp(resolvedCacheMB, 1, 512),
        std::clamp(resolvedBufMB, 8, 128),
        std::clamp(ioDecompWorkers, 1, 16),
        std::clamp(sceneRtResizeMethod, 1, 2),
        1,
        1,
    };

    for (size_t i = 0; i < kRamIoVarCount; ++i) {
        if (enabled[i] && !g_ramIoVars[i].searched) {
            EnsureRamIoEntrySearched(g_ramIoVars[i]);
        }
        ApplyOneRamIoVar(g_ramIoVars[i], enabled[i], targets[i]);
    }
}

#ifdef S2PF_SELFTEST
size_t RamIoTweaksFoundCountForTest()
{
    size_t n = 0;
    for (const auto& v : g_ramIoVars) {
        if (v.addr) ++n;
    }
    return n;
}

bool RamIoTweaksVerifyDynamicForTest(const GameModule& game)
{
    for (size_t i = 0; i < kRamIoVarCount; ++i) {
        const auto& v = g_ramIoVars[i];
        const size_t sz = (v.kind == RamIoKind::RefBool) ? sizeof(uint8_t)
                          : (v.kind == RamIoKind::RefInt) ? sizeof(LONG)
                                                          : sizeof(void*);
        if (!v.addr || !game.data.Contains(v.addr, sz)) return false;
        for (size_t j = 0; j < i; ++j) {
            if (g_ramIoVars[j].addr == v.addr) return false;
        }
        if (v.kind == RamIoKind::RefInt) {
            if (!v.ours || *static_cast<const volatile LONG*>(v.addr) != v.applied || v.applied == v.stockVal) return false;
        } else if (v.kind == RamIoKind::RefBool) {
            if (!v.ours ||
                *static_cast<const volatile uint8_t*>(v.addr) != static_cast<uint8_t>(v.applied) ||
                v.applied == v.stockVal) {
                return false;
            }
        }
    }
    return true;
}

bool RamIoTweaksVerifyRestoredForTest()
{
    for (const auto& v : g_ramIoVars) {
        if (v.ours) return false;
        if (v.kind == RamIoKind::RefInt) {
            if (*static_cast<const volatile LONG*>(v.addr) != v.stockVal) return false;
        } else if (v.kind == RamIoKind::RefBool) {
            if (*static_cast<const volatile uint8_t*>(v.addr) != static_cast<uint8_t>(v.stockVal != 0 ? 1 : 0)) {
                return false;
            }
        }
    }
    return true;
}

bool RamIoTweaksUnitTest()
{
    if (ResolveAutoIoCacheMB(8ULL << 30) != 0 || ResolveAutoIoBufferMB(8ULL << 30) != 8) return false;
    if (ResolveAutoIoCacheMB(16ULL << 30) != 64 || ResolveAutoIoBufferMB(16ULL << 30) != 16) return false;
    if (ResolveAutoIoCacheMB(32ULL << 30) != 128 || ResolveAutoIoBufferMB(32ULL << 30) != 32) return false;

    volatile LONG cacheVal = 0;
    volatile LONG bufVal = 8;
    volatile LONG workersVal = 4;
    int32_t rtVals[2] = {0, 0};
    int32_t* volatile rtSlot = rtVals;
    uint8_t slateBuf[4] = {0, 0xAA, 0xBB, 0xCC};

    RamIoVar saved[kRamIoVarCount]{};
    std::memcpy(saved, g_ramIoVars, sizeof(g_ramIoVars));
    const ULONGLONG savedInit = g_initTickMs;
    const uint64_t savedRam = g_totalPhysRam;
    const bool savedAuto = g_loggedAutoTier;

    auto restoreState = [&]() {
        std::memcpy(g_ramIoVars, saved, sizeof(g_ramIoVars));
        g_initTickMs = savedInit;
        g_totalPhysRam = savedRam;
        g_loggedAutoTier = savedAuto;
    };

    for (auto& v : g_ramIoVars) {
        v.addr = nullptr;
        v.searched = true;
        v.ours = false;
        v.applied = 0;
        v.reportedOther = false;
        v.yielded = false;
    }
    g_ramIoVars[0].addr = const_cast<void*>(static_cast<const volatile void*>(&cacheVal));
    g_ramIoVars[1].addr = const_cast<void*>(static_cast<const volatile void*>(&bufVal));
    g_ramIoVars[2].addr = const_cast<void*>(static_cast<const volatile void*>(&workersVal));
    g_ramIoVars[3].addr = const_cast<void*>(static_cast<const volatile void*>(&rtSlot));
    g_ramIoVars[5].addr = const_cast<void*>(static_cast<const volatile void*>(slateBuf));
    g_initTickMs = 0;

    ApplyRamIoTweaks(128, 32, 6, 2, false, true);
    if (cacheVal != 128 || bufVal != 32 || workersVal != 6 ||
        rtVals[0] != 2 || rtVals[1] != 2 ||
        slateBuf[0] != 1 || slateBuf[1] != 0xAA || slateBuf[2] != 0xBB || slateBuf[3] != 0xCC) {
        restoreState();
        return false;
    }

    // Live update cache 128 -> 256.
    ApplyRamIoTweaks(256, 32, 6, 2, false, true);
    if (cacheVal != 256) {
        restoreState();
        return false;
    }

    // External override on buffer must yield without disturbing other entries.
    bufVal = 64;
    ApplyRamIoTweaks(256, 16, 6, 2, false, true);
    if (bufVal != 64 || cacheVal != 256 || workersVal != 6 || rtVals[0] != 2 || slateBuf[0] != 1) {
        restoreState();
        return false;
    }

    // Disable must preserve externally overridden bufVal while restoring all others cleanly.
    ApplyRamIoTweaks(0, 0, 0, 0, false, false);
    if (bufVal != 64 || cacheVal != 0 || workersVal != 4 ||
        rtVals[0] != 0 || rtVals[1] != 0 ||
        slateBuf[0] != 0 || slateBuf[1] != 0xAA || slateBuf[2] != 0xBB || slateBuf[3] != 0xCC) {
        restoreState();
        return false;
    }

    restoreState();
    return true;
}
#endif

}  // namespace s2pf

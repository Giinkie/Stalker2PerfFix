// DLSS tweaks ([dlss], Pipeline.DlssAutoExposure):
// Opt-in control for r.NGX.DLSS.AutoExposure (0=stock untouched, 1=force 1 internal auto-exposure, 2=force 0 engine exposure).
// Verified in Stalker2-Win64-Shipping.exe (Steam 2.1.5, 0x8BC4E2C8 / 0x0B93C000):
//   r.NGX.DLSS.AutoExposure  TcvInt  reg exe+0x3B427AF -> slot data+0xA292010 (ctor exe+0xB61478, reader exe+0x6277D8)
#include "common.h"

#include <algorithm>
#include <cstring>

namespace s2pf {
namespace {

constexpr wchar_t kDlssAutoExposureName[] = L"r.NGX.DLSS.AutoExposure";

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

void* g_slotAddr = nullptr;
bool g_searched = false;
bool g_ours = false;
bool g_yielded = false;
bool g_hasOrig = false;
int32_t g_origVal0 = 0;
int32_t g_origVal1 = 0;
int32_t g_appliedVal = 0;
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

bool HasTcvReader(const GameModule& game, const uint8_t* slotAddr)
{
    return !FindRipRefs(game.text, kReadMovRax, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRsi, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovR13, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovR14, 3, 7, slotAddr, 1).empty();
}

void WriteTcvInt(int32_t* values, int32_t v0, int32_t v1)
{
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&values[0]), v0);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&values[1]), v1);
}

void EnsureSearched()
{
    if (g_searched) return;
    g_searched = true;
    if (g_initTickMs == 0) g_initTickMs = GetTickCount64();
    if (FindDlssTweaks()) {
        Log("[dlss] located r.NGX.DLSS.AutoExposure at data+0x%zX",
            static_cast<size_t>(static_cast<uint8_t*>(g_slotAddr) - Game().base));
    }
}

}  // namespace

bool FindDlssTweaks()
{
    const GameModule& game = Game();
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, kDlssAutoExposureName, sizeof(kDlssAutoExposureName));
    if (!namePtr) {
        Log("[dlss] r.NGX.DLSS.AutoExposure name not found uniquely: disabled");
        return false;
    }

    auto regHits = FindRipRefs(game.text, kRegTcv, 10, 14, namePtr, 8);
    size_t ctorCallOffset = 29;
    if (regHits.empty()) {
        regHits = FindRipRefs(game.text, kRegTcvDirectR8, 10, 14, namePtr, 8);
        ctorCallOffset = 26;
    }
    if (regHits.size() != 1) {
        Log("[dlss] r.NGX.DLSS.AutoExposure TCV reg matched %zu times: disabled", regHits.size());
        return false;
    }

    uint8_t* const site = regHits[0];
    uint8_t* const autoVar = RipTarget(site, 3, 7);
    uint8_t* const ctor = RipTarget(site + ctorCallOffset, 1, 5);
    uint8_t* const slotAddr = autoVar + 0x10;
    if ((reinterpret_cast<uintptr_t>(autoVar) & 7u) != 0 ||
        !game.data.Contains(slotAddr, sizeof(void*)) ||
        !game.text.Contains(ctor, 0x80)) {
        Log("[dlss] r.NGX.DLSS.AutoExposure pointers out of range: disabled");
        return false;
    }

    const Section ctorWindow{ctor, (std::min)(ctor + 0x80, game.text.end)};
    if (FindPatternAll(ctorWindow, kCtorAsIntStore, 4).size() != 1) {
        Log("[dlss] r.NGX.DLSS.AutoExposure ctor vtable store mismatch: disabled");
        return false;
    }

    if (!HasTcvReader(game, slotAddr)) {
        Log("[dlss] r.NGX.DLSS.AutoExposure has 0 .text readers at data+0x%zX: disabled",
            static_cast<size_t>(slotAddr - game.base));
        return false;
    }

    g_slotAddr = slotAddr;
    return true;
}

void ApplyDlssTweaks(int mode)
{
    mode = std::clamp(mode, 0, 2);
    if (mode == 0) {
        g_yielded = false;
        if (g_ours && g_slotAddr) {
            int32_t* const values = *static_cast<int32_t* volatile*>(g_slotAddr);
            g_ours = false;
            if (values && g_hasOrig && values[0] == g_appliedVal && values[1] == g_appliedVal) {
                WriteTcvInt(values, g_origVal0, g_origVal1);
                Log("[dlss] r.NGX.DLSS.AutoExposure restored to %d/%d", g_origVal0, g_origVal1);
            }
            g_hasOrig = false;
            g_appliedVal = 0;
        }
        return;
    }

    EnsureSearched();
    if (!g_slotAddr) return;

    int32_t* const values = *static_cast<int32_t* volatile*>(g_slotAddr);
    if (!values) return;

    const int32_t targetVal = (mode == 1) ? 1 : 0;
    const bool canReapplyStartup =
        (g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs);

    if (!g_ours && !g_yielded) {
        g_origVal0 = values[0];
        g_origVal1 = values[1];
        g_hasOrig = true;
        WriteTcvInt(values, targetVal, targetVal);
        g_ours = true;
        g_appliedVal = targetVal;
        Log("[dlss] r.NGX.DLSS.AutoExposure set to %d (was %d/%d)", targetVal, g_origVal0, g_origVal1);
    } else if (g_ours) {
        if (values[0] != g_appliedVal || values[1] != g_appliedVal) {
            if (canReapplyStartup) {
                // Record the engine's post-startup value as the true baseline to restore on disable.
                g_origVal0 = values[0];
                g_origVal1 = values[1];
                WriteTcvInt(values, targetVal, targetVal);
                g_appliedVal = targetVal;
                Log("[dlss] r.NGX.DLSS.AutoExposure re-applied to %d after engine startup init (baseline=%d/%d)",
                    targetVal, g_origVal0, g_origVal1);
            } else {
                g_ours = false;
                g_yielded = true;
                g_hasOrig = false;
                Log("[dlss] r.NGX.DLSS.AutoExposure changed externally to %d/%d: yielding",
                    values[0], values[1]);
            }
        } else if (g_appliedVal != targetVal) {
            WriteTcvInt(values, targetVal, targetVal);
            g_appliedVal = targetVal;
            Log("[dlss] r.NGX.DLSS.AutoExposure updated to %d", targetVal);
        }
    }
}

#ifdef S2PF_SELFTEST
bool DlssTweaksFoundForTest()
{
    return g_slotAddr != nullptr;
}

bool DlssTweaksVerifyDynamicForTest(const GameModule& game)
{
    if (!g_slotAddr || !game.data.Contains(g_slotAddr, sizeof(void*))) return false;
    int32_t* const values = *static_cast<int32_t* volatile*>(g_slotAddr);
    return !values || g_ours;
}

bool DlssTweaksVerifyRestoredForTest()
{
    return g_slotAddr != nullptr && !g_ours && !g_hasOrig;
}

bool DlssTweaksUnitTest()
{
    int32_t vals[2] = {0, 0};
    int32_t* volatile slot = vals;

    void* const savedSlot = g_slotAddr;
    const bool savedSearched = g_searched;
    const bool savedOurs = g_ours;
    const bool savedYielded = g_yielded;
    const bool savedHasOrig = g_hasOrig;
    const int32_t savedO0 = g_origVal0;
    const int32_t savedO1 = g_origVal1;
    const int32_t savedApplied = g_appliedVal;
    const ULONGLONG savedInit = g_initTickMs;

    auto restore = [&]() {
        g_slotAddr = savedSlot;
        g_searched = savedSearched;
        g_ours = savedOurs;
        g_yielded = savedYielded;
        g_hasOrig = savedHasOrig;
        g_origVal0 = savedO0;
        g_origVal1 = savedO1;
        g_appliedVal = savedApplied;
        g_initTickMs = savedInit;
    };

    g_slotAddr = const_cast<void*>(static_cast<const volatile void*>(&slot));
    g_searched = true;
    g_ours = false;
    g_yielded = false;
    g_hasOrig = false;
    g_origVal0 = 0;
    g_origVal1 = 0;
    g_appliedVal = 0;
    g_initTickMs = 0;

    // Mode 0 leaves stock untouched.
    ApplyDlssTweaks(0);
    if (vals[0] != 0 || vals[1] != 0) {
        restore();
        return false;
    }

    // Mode 1 forces 1 while recording original 0/0.
    ApplyDlssTweaks(1);
    if (vals[0] != 1 || vals[1] != 1) {
        restore();
        return false;
    }

    // Mode 2 live-updates to 0.
    ApplyDlssTweaks(2);
    if (vals[0] != 0 || vals[1] != 0) {
        restore();
        return false;
    }

    // External override after startup window yields cleanly.
    vals[0] = 5;
    vals[1] = 5;
    ApplyDlssTweaks(2);
    if (vals[0] != 5 || vals[1] != 5 || g_ours) {
        restore();
        return false;
    }

    // Re-apply after reset to 0 restores saved baseline (5/5) on mode 0.
    ApplyDlssTweaks(0);
    ApplyDlssTweaks(1);
    if (vals[0] != 1 || vals[1] != 1) {
        restore();
        return false;
    }
    ApplyDlssTweaks(0);
    if (vals[0] != 5 || vals[1] != 5) {
        restore();
        return false;
    }

    restore();
    return true;
}
#endif

}  // namespace s2pf

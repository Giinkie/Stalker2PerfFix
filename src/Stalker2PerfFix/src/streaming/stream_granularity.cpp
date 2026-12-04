// StreamGranularity ([stream], Streaming.StreamRegisterGranularity & Streaming.StreamAddPrimitiveGranularity):
// Lowers per-slice component/primitive registration batch sizes during level streaming so streamed-in areas
// yield more frequently to the AddToWorld frame time budget instead of overshooting with large bursts.
//
// Verified disassembly in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
//   L"s.LevelStreamingComponentsRegistrationGranularity" @ exe+0x950D54C -> reg xref exe+0x3D61377 -> data+0x9ED3578 (stock = 10)
//   L"s.LevelStreamingAddPrimitiveGranularity"           @ exe+0x950D65A -> reg xref exe+0x3D613A9 -> data+0x9ED3574 (stock = 120)
//   Readers in .text:
//     exe+0x0056B35: 44 39 3D 38 CA E7 09  cmp dword ptr [data+0x9ED3574], r15d
//     exe+0x0056B56: 8B 05 1C CA E7 09     mov eax, dword ptr [data+0x9ED3578]
//     exe+0x0056B7F: 3B 05 EF C9 E7 09     cmp eax, dword ptr [data+0x9ED3574]
//     exe+0x011DEE1: 8B 05 8D 56 DB 09     mov eax, dword ptr [data+0x9ED3574]
#include "common.h"

#include <cstring>

namespace s2pf {
namespace {

constexpr wchar_t kRegName[] = L"s.LevelStreamingComponentsRegistrationGranularity";
constexpr wchar_t kAddPrimName[] = L"s.LevelStreamingAddPrimitiveGranularity";

// lea rdx,[name]; lea r8,[&var]; lea r9,[help]; call FAutoConsoleVariableRef::ctor
constexpr char kRegCvarRef[] =
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 05 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "E8 ?? ?? ?? ??";

constexpr char kReadMovEax[] = "8B 05 ?? ?? ?? ??";
constexpr char kReadCmpEax[] = "3B 05 ?? ?? ?? ??";
constexpr char kReadCmpR15[] = "44 39 3D ?? ?? ?? ??";

struct GranularityVar {
    const char* label;
    const wchar_t* cvarName;
    size_t nameBytes;
    int32_t stockVal;
    volatile LONG* slot = nullptr;
    bool ours = false;
    bool yielded = false;
    bool reportedOther = false;
    int32_t writtenVal = 0;
};

GranularityVar g_regVar{"StreamRegisterGranularity", kRegName, sizeof(kRegName), 10};
GranularityVar g_addPrimVar{"StreamAddPrimitiveGranularity", kAddPrimName, sizeof(kAddPrimName), 120};
bool g_searched = false;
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

int CountReaders(const GameModule& game, const uint8_t* target)
{
    size_t count = 0;
    count += FindRipRefs(game.text, kReadMovEax, 2, 6, target, 64).size();
    count += FindRipRefs(game.text, kReadCmpEax, 2, 6, target, 64).size();
    count += FindRipRefs(game.text, kReadCmpR15, 3, 7, target, 64).size();
    return static_cast<int>(count);
}

bool FindOneVar(const GameModule& game, GranularityVar& v)
{
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, v.cvarName, v.nameBytes);
    if (!namePtr) {
        Log("[stream] %s name not found uniquely: disabled", v.label);
        return false;
    }

    const auto regHits = FindRipRefs(game.text, kRegCvarRef, 3, 7, namePtr, 8);
    if (regHits.size() != 1) {
        Log("[stream] %s registration matched %zu times (expected 1): disabled", v.label, regHits.size());
        return false;
    }
    uint8_t* const site = regHits[0];

    uint8_t* const varAddr = RipTarget(site + 7, 3, 7);
    if ((reinterpret_cast<uintptr_t>(varAddr) & 3u) != 0 || !game.data.Contains(varAddr, sizeof(int32_t))) {
        Log("[stream] %s variable address out of .data range: disabled", v.label);
        return false;
    }

    const int readers = CountReaders(game, varAddr);
    if (readers < 1) {
        Log("[stream] %s has 0 .text readers at data+0x%zX: disabled",
            v.label, static_cast<size_t>(varAddr - game.base));
        return false;
    }

    v.slot = reinterpret_cast<volatile LONG*>(varAddr);
    Log("[stream] %s located at data+0x%zX (current=%ld, stock=%d, %d readers)",
        v.label, static_cast<size_t>(varAddr - game.base), *v.slot, v.stockVal, readers);
    return true;
}

void ApplyOneVar(GranularityVar& v, int target)
{
    if (!v.slot) return;
    const LONG cur = *v.slot;

    if (target <= 0) {
        v.yielded = false;
        if (v.ours) {
            v.ours = false;
            if (cur == v.writtenVal) {
                InterlockedExchange(v.slot, v.stockVal);
                Log("[stream] %s restored to %d", v.label, v.stockVal);
            }
        }
        return;
    }

    if (!v.ours && !v.yielded) {
        if (cur == v.stockVal) {
            InterlockedExchange(v.slot, target);
            v.writtenVal = target;
            v.ours = true;
            Log("[stream] %s set to %d (was %d)", v.label, target, v.stockVal);
        } else if (!v.reportedOther) {
            v.reportedOther = true;
            Log("[stream] %s is %ld (external config, expected stock %d): left untouched",
                v.label, cur, v.stockVal);
        }
    } else if (v.ours) {
        if (cur != v.writtenVal) {
            if (cur == v.stockVal && g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs) {
                InterlockedExchange(v.slot, target);
                v.writtenVal = target;
                Log("[stream] %s re-applied to %d after engine startup init", v.label, target);
            } else {
                v.ours = false;
                v.yielded = true;
                Log("[stream] %s changed externally to %ld: yielding", v.label, cur);
            }
        } else if (target != v.writtenVal) {
            InterlockedExchange(v.slot, target);
            v.writtenVal = target;
            Log("[stream] %s updated live to %d", v.label, target);
        }
    }
}

}  // namespace

bool FindStreamGranularity()
{
    if (g_searched) return g_regVar.slot != nullptr || g_addPrimVar.slot != nullptr;
    g_searched = true;
    g_initTickMs = GetTickCount64();

    const GameModule& game = Game();
    const bool a = FindOneVar(game, g_regVar);
    const bool b = FindOneVar(game, g_addPrimVar);
    return a || b;
}

void ApplyStreamGranularity(int regGran, int addPrimGran)
{
    if (!g_searched && (regGran > 0 || addPrimGran > 0)) {
        FindStreamGranularity();
    }
    ApplyOneVar(g_regVar, regGran);
    ApplyOneVar(g_addPrimVar, addPrimGran);
}

#ifdef S2PF_SELFTEST
void StreamGranularityResetForTest(volatile LONG* regSlot, volatile LONG* addPrimSlot)
{
    g_regVar.slot = regSlot;
    g_regVar.ours = false;
    g_regVar.yielded = false;
    g_regVar.reportedOther = false;
    g_regVar.writtenVal = 0;

    g_addPrimVar.slot = addPrimSlot;
    g_addPrimVar.ours = false;
    g_addPrimVar.yielded = false;
    g_addPrimVar.reportedOther = false;
    g_addPrimVar.writtenVal = 0;

    g_searched = (regSlot != nullptr || addPrimSlot != nullptr);
    g_initTickMs = 0;
}

void StreamGranularitySlotsForTest(volatile LONG*& regSlot, volatile LONG*& addPrimSlot)
{
    regSlot = g_regVar.slot;
    addPrimSlot = g_addPrimVar.slot;
}
#endif

}  // namespace s2pf

// UploadMemoryKeep ([upload-keep], Render.UploadMemoryKeepFrames & Render.UploadFastAllocatorMinPages):
// Keeps D3D12 upload heap pools and fast allocator pages warm in system RAM across frames instead
// of releasing and re-allocating them every 10-20 frames during streaming or heavy UI/scene activity.
// Reduces ID3D12Device::CreateCommittedResource + lock stalls at zero VRAM cost.
//
// Verified disassembly in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
//   L"d3d12.FastAllocator.MinPagesToRetain" @ exe+0x97298BE -> reg xref exe+0x3CB8F95 -> data+0x9ED2BBC (stock = 5)
//   Reader in FD3D12FastAllocatorPagePool::Cleanup (exe+0x00196376):
//     exe+0x00196382: 3B 05 34 C8 D3 09  cmp eax, dword ptr [data+0x9ED2BBC]
//   FD3D12Adapter::EndFrame cleanup sequence @ exe+0x00035CBA:
//     +8  (exe+0x00035CC2): BA 14 00 00 00  mov edx, 20  (UploadHeapAllocator::CleanUpAllocations FrameLag)
//     +42 (exe+0x00035CE4): BA 14 00 00 00  mov edx, 20  (FD3D12FastAllocator::CleanupPages FrameLag)
//     +79 (exe+0x00035D09): BA 0A 00 00 00  mov edx, 10  (FD3D12FastAllocatorPagePool::Cleanup FrameLag -> exe+0x00196376)
#include "common.h"

#include <cstring>

namespace s2pf {
namespace {

constexpr wchar_t kMinPagesName[] = L"d3d12.FastAllocator.MinPagesToRetain";
constexpr int32_t kStockMinPages = 5;
constexpr uint32_t kStockLag1 = 20;
constexpr uint32_t kStockLag2 = 20;
constexpr uint32_t kStockLag3 = 10;

// lea rdx,[name]; lea r8,[&var]; lea r9,[help]; call FAutoConsoleVariableRef::ctor
constexpr char kRegCvarRef[] =
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 05 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "E8 ?? ?? ?? ??";

constexpr char kReadMinPagesCmp[] = "3B 05 ?? ?? ?? ??";

// Unique cleanup sequence inside FD3D12Adapter::EndFrame (92 bytes up through the final CALL).
constexpr char kEndFrameCleanup[] =
    "48 8B 8C DF ?? ?? 00 00 "  // +0:  mov rcx, [rdi + rbx*8 + 0x14C0]
    "BA 14 00 00 00 "           // +8:  mov edx, 20  (imm32 @ +9)
    "45 31 C0 "                 // +13: xor r8d, r8d
    "E8 ?? ?? ?? ?? "           // +16: call FD3D12DynamicHeapAllocator::CleanUpAllocations
    "48 FF C3 "                 // +21: inc rbx
    "48 83 FB 04 "              // +24: cmp rbx, 4
    "75 E2 "                    // +28: jne -30
    "49 8B 0C 24 "              // +30: mov rcx, [r12]
    "B8 ?? ?? 00 00 "           // +34: mov eax, 0x13E8
    "48 01 C1 "                 // +39: add rcx, rax
    "BA 14 00 00 00 "           // +42: mov edx, 20  (imm32 @ +43)
    "E8 ?? ?? ?? ?? "           // +47: call FD3D12FastAllocator::CleanupPages
    "49 8B 3C 24 "              // +52: mov rdi, [r12]
    "48 8D 9F ?? ?? 00 00 "     // +56: lea rbx, [rdi + 0x1488]
    "48 89 D9 "                 // +63: mov rcx, rbx
    "FF 15 ?? ?? ?? ?? "        // +66: call [EnterCriticalSection]
    "48 81 C7 ?? ?? 00 00 "     // +72: add rdi, 0x1448
    "BA 0A 00 00 00 "           // +79: mov edx, 10  (imm32 @ +80)
    "48 89 F9 "                 // +84: mov rcx, rdi
    "E8 ?? ?? ?? ??";           // +87: call FD3D12FastAllocatorPagePool::Cleanup

constexpr size_t kLag1Off = 9;
constexpr size_t kLag2Off = 43;
constexpr size_t kLag3Off = 80;

volatile LONG* g_minPagesSlot = nullptr;
bool g_minPagesOurs = false;
bool g_minPagesYielded = false;
bool g_minPagesReportedOther = false;
int32_t g_writtenMinPages = 0;

uint8_t* g_endFrameSite = nullptr;
bool g_framesPatched = false;
int32_t g_writtenFrames = 0;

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

uint8_t* FindMinPagesVar(const GameModule& game, uint8_t*& outReader)
{
    outReader = nullptr;
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, kMinPagesName, sizeof(kMinPagesName));
    if (!namePtr) {
        Log("[upload-keep] d3d12.FastAllocator.MinPagesToRetain name not found uniquely: disabled");
        return nullptr;
    }

    const auto regHits = FindRipRefs(game.text, kRegCvarRef, 3, 7, namePtr, 8);
    if (regHits.size() != 1) {
        Log("[upload-keep] MinPagesToRetain registration matched %zu times (expected 1): disabled", regHits.size());
        return nullptr;
    }
    uint8_t* const site = regHits[0];

    uint8_t* const varAddr = RipTarget(site + 7, 3, 7);
    if ((reinterpret_cast<uintptr_t>(varAddr) & 3u) != 0 || !game.data.Contains(varAddr, sizeof(int32_t))) {
        Log("[upload-keep] MinPagesToRetain variable address out of .data range: disabled");
        return nullptr;
    }

    const auto readers = FindRipRefs(game.text, kReadMinPagesCmp, 2, 6, varAddr, 8);
    if (readers.empty()) {
        Log("[upload-keep] MinPagesToRetain has 0 .text readers at data+0x%zX: disabled",
            static_cast<size_t>(varAddr - game.base));
        return nullptr;
    }
    if (readers.size() == 1) {
        outReader = readers[0];
    }

    g_minPagesSlot = reinterpret_cast<volatile LONG*>(varAddr);
    Log("[upload-keep] MinPagesToRetain located at data+0x%zX (current=%ld, stock=%d, %zu reader(s))",
        static_cast<size_t>(varAddr - game.base), *g_minPagesSlot, kStockMinPages, readers.size());
    return varAddr;
}

uint8_t* FindEndFrameCleanupSite(const GameModule& game, const uint8_t* minPagesReader)
{
    uint8_t* const ef = FindPattern(game.text, kEndFrameCleanup);
    if (!ef) {
        Log("[upload-keep] EndFrame cleanup pattern not found uniquely: FrameLag disabled");
        return nullptr;
    }

    if (ef[8] != 0xBA || ef[42] != 0xBA || ef[79] != 0xBA) {
        Log("[upload-keep] EndFrame mov edx opcode check failed: FrameLag disabled");
        return nullptr;
    }

    const uint8_t* const call1 = RipTarget(ef + 16, 1, 5);
    const uint8_t* const call2 = RipTarget(ef + 47, 1, 5);
    const uint8_t* const call3 = RipTarget(ef + 87, 1, 5);
    if (!game.text.Contains(call1, 16) || !game.text.Contains(call2, 16) || !game.text.Contains(call3, 16)) {
        Log("[upload-keep] EndFrame cleanup call targets outside .text: FrameLag disabled");
        return nullptr;
    }

    if (minPagesReader) {
        if (call3 > minPagesReader || static_cast<size_t>(minPagesReader - call3) > 0x20) {
            Log("[upload-keep] EndFrame Cleanup target mismatch: disabled");
            return nullptr;
        }
    }

    g_endFrameSite = ef;
    Log("[upload-keep] EndFrame cleanup located at exe+0x%zX (PagePoolCleanup=exe+0x%zX)",
        static_cast<size_t>(ef - game.base), static_cast<size_t>(call3 - game.base));
    return ef;
}

void ApplyMinPages(int minPages)
{
    if (!g_minPagesSlot) return;
    const LONG cur = *g_minPagesSlot;

    if (minPages <= 0) {
        g_minPagesYielded = false;
        if (g_minPagesOurs) {
            g_minPagesOurs = false;
            if (cur == g_writtenMinPages) {
                InterlockedExchange(g_minPagesSlot, kStockMinPages);
                Log("[upload-keep] MinPagesToRetain restored to %d", kStockMinPages);
            }
        }
        return;
    }

    if (!g_minPagesOurs && !g_minPagesYielded) {
        if (cur == kStockMinPages) {
            InterlockedExchange(g_minPagesSlot, minPages);
            g_writtenMinPages = minPages;
            g_minPagesOurs = true;
            Log("[upload-keep] MinPagesToRetain set to %d (was %d)", minPages, kStockMinPages);
        } else if (!g_minPagesReportedOther) {
            g_minPagesReportedOther = true;
            Log("[upload-keep] MinPagesToRetain is %ld (external config, expected stock %d): left untouched",
                cur, kStockMinPages);
        }
    } else if (g_minPagesOurs) {
        if (cur != g_writtenMinPages) {
            if (cur == kStockMinPages && g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs) {
                InterlockedExchange(g_minPagesSlot, minPages);
                g_writtenMinPages = minPages;
                Log("[upload-keep] MinPagesToRetain re-applied to %d after engine startup init", minPages);
            } else {
                g_minPagesOurs = false;
                g_minPagesYielded = true;
                Log("[upload-keep] MinPagesToRetain changed externally to %ld: yielding", cur);
            }
        } else if (minPages != g_writtenMinPages) {
            InterlockedExchange(g_minPagesSlot, minPages);
            g_writtenMinPages = minPages;
            Log("[upload-keep] MinPagesToRetain updated live to %d", minPages);
        }
    }
}

bool PatchLagImmediates(uint32_t lag1, uint32_t lag2, uint32_t lag3)
{
    uint32_t prev1 = 0;
    uint32_t prev2 = 0;
    std::memcpy(&prev1, g_endFrameSite + kLag1Off, sizeof(prev1));
    std::memcpy(&prev2, g_endFrameSite + kLag2Off, sizeof(prev2));

    if (!PatchBytes(g_endFrameSite + kLag1Off, &lag1, sizeof(lag1))) {
        return false;
    }
    if (!PatchBytes(g_endFrameSite + kLag2Off, &lag2, sizeof(lag2))) {
        PatchBytes(g_endFrameSite + kLag1Off, &prev1, sizeof(prev1));
        return false;
    }
    if (!PatchBytes(g_endFrameSite + kLag3Off, &lag3, sizeof(lag3))) {
        PatchBytes(g_endFrameSite + kLag2Off, &prev2, sizeof(prev2));
        PatchBytes(g_endFrameSite + kLag1Off, &prev1, sizeof(prev1));
        return false;
    }
    return true;
}

void ApplyKeepFrames(int keepFrames)
{
    if (!g_endFrameSite) return;

    if (keepFrames <= 0) {
        if (g_framesPatched) {
            if (PatchLagImmediates(kStockLag1, kStockLag2, kStockLag3)) {
                g_framesPatched = false;
                g_writtenFrames = 0;
                Log("[upload-keep] EndFrame FrameLag restored to 20/20/10");
            }
        }
        return;
    }

    if (!g_framesPatched || g_writtenFrames != keepFrames) {
        const uint32_t val = static_cast<uint32_t>(keepFrames);
        const bool wasPatched = g_framesPatched;
        if (PatchLagImmediates(val, val, val)) {
            g_framesPatched = true;
            g_writtenFrames = keepFrames;
            if (wasPatched) {
                Log("[upload-keep] EndFrame FrameLag updated live to %d", keepFrames);
            } else {
                Log("[upload-keep] EndFrame FrameLag set to %d (was 20/20/10)", keepFrames);
            }
        } else {
            Log("[upload-keep] EndFrame FrameLag patch failed");
        }
    }
}

}  // namespace

bool FindUploadMemoryKeep()
{
    if (g_searched) return g_minPagesSlot != nullptr || g_endFrameSite != nullptr;
    g_searched = true;
    g_initTickMs = GetTickCount64();

    const GameModule& game = Game();
    uint8_t* minPagesReader = nullptr;
    const uint8_t* const minPagesVar = FindMinPagesVar(game, minPagesReader);
    const uint8_t* const efSite = FindEndFrameCleanupSite(game, minPagesReader);
    return minPagesVar != nullptr || efSite != nullptr;
}

void ApplyUploadMemoryKeep(int keepFrames, int minPages)
{
    if (!g_searched && (keepFrames > 0 || minPages > 0)) {
        FindUploadMemoryKeep();
    }
    ApplyMinPages(minPages);
    ApplyKeepFrames(keepFrames);
}

#ifdef S2PF_SELFTEST
void UploadMemoryKeepResetForTest(volatile LONG* minPagesSlot, uint8_t* endFrameSite)
{
    g_minPagesSlot = minPagesSlot;
    g_minPagesOurs = false;
    g_minPagesYielded = false;
    g_minPagesReportedOther = false;
    g_writtenMinPages = 0;

    g_endFrameSite = endFrameSite;
    g_framesPatched = false;
    g_writtenFrames = 0;

    g_searched = (minPagesSlot != nullptr || endFrameSite != nullptr);
    g_initTickMs = 0;
}

void UploadMemoryKeepAddrsForTest(volatile LONG*& minPagesSlot, uint8_t*& endFrameSite)
{
    minPagesSlot = g_minPagesSlot;
    endFrameSite = g_endFrameSite;
}
#endif

}  // namespace s2pf

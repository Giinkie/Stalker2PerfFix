// WorkerSpin ([worker-spin], CPU.WorkerSpinIterations):
// Reduces LowLevelTasks::FScheduler::TrySleep idle busy-wait loop count from stock 53 (0x35)
// iterations of `rdtsc + pause` down to WorkerSpinIterations (default 8, 0 = stock 53),
// freeing CPU time, L3 cache bandwidth, and turbo power headroom for main/render/FSR threads.
//
// In ETW traces, TrySleep (`exe+0x2611E3C`) is the #1 self CPU hotspot across the entire
// process (~5.6-5.8% process-wide CPU across 2 FG + 18 BG TaskGraph workers).
//
// Wrap-around safety: stock code uses `83 FE 35` (`cmp esi, 35h`) + `75 BC` (`jne -0x44`).
// If imm8 were lowered in isolation while a thread already had esi >= newCount, equality (!=)
// would miss and esi would wrap through 2^32 iterations. We therefore atomically update both
// imm8 and Jcc (`0x72` = `jb`, unsigned <) inside the same 8-byte aligned qword (`0x2611F18`),
// restoring `{0x35, 0x75}` symmetrically when disabled or set to 0 / 53.
//
// Verified address in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
//   exe+0x02611F07: F3 90 0F 31 48 C1 E2 20 48 09 C2 48 29 CA 4C 39 CA 72 ED  (pause + rdtsc wait)
//   exe+0x02611F1A: FF C6                                                        inc esi
//   exe+0x02611F1C: 83 FE 35                                                     cmp esi, 35h
//   exe+0x02611F1F: 75 BC                                                        jne exe+0x02611EDD
#include "common.h"

#include <algorithm>

namespace s2pf {
namespace {

constexpr uint8_t kStockSpinCount = 53;  // 0x35
constexpr uint8_t kStockJne = 0x75;
constexpr uint8_t kSafeJb = 0x72;

constexpr char kTrySleepSpin[] =
    "F3 90 0F 31 48 C1 E2 20 48 09 C2 48 29 CA 4C 39 CA 72 ED "
    "FF C6 "
    "83 FE 35 "
    "75 BC";

uint8_t* g_immAddr = nullptr;
uint8_t* g_jccAddr = nullptr;
bool g_searched = false;
uint8_t g_currentIters = kStockSpinCount;

}  // namespace

bool FindWorkerSpin()
{
    if (g_searched) return g_immAddr != nullptr;
    g_searched = true;

    const GameModule& game = Game();
    uint8_t* const match = FindPattern(game.text, kTrySleepSpin);
    if (!match) {
        Log("[worker-spin] TrySleep spin loop pattern not found uniquely: disabled");
        return false;
    }

    if (match[21] != 0x83 || match[22] != 0xFE || match[23] != kStockSpinCount || match[24] != kStockJne) {
        Log("[worker-spin] TrySleep loop opcode invariant mismatch: disabled");
        return false;
    }

    g_immAddr = match + 23;
    g_jccAddr = match + 24;
    g_currentIters = kStockSpinCount;
    Log("[worker-spin] located TrySleep spin count at exe+0x%zX (stock=%u)",
        static_cast<size_t>(g_immAddr - game.base), static_cast<unsigned>(kStockSpinCount));
    return true;
}

void ApplyWorkerSpin(int iterations)
{
    if (!g_immAddr || !g_jccAddr) return;

    const int clamped = (iterations <= 0 || iterations >= static_cast<int>(kStockSpinCount))
                            ? static_cast<int>(kStockSpinCount)
                            : iterations;
    const uint8_t wantCount = static_cast<uint8_t>(clamped);
    const uint8_t wantJcc = (wantCount < kStockSpinCount) ? kSafeJb : kStockJne;

    if (wantCount == g_currentIters && *g_immAddr == wantCount && *g_jccAddr == wantJcc) {
        return;
    }

    const uintptr_t immAddr = reinterpret_cast<uintptr_t>(g_immAddr);
    const uintptr_t jccAddr = reinterpret_cast<uintptr_t>(g_jccAddr);
    bool ok = false;
    if ((immAddr & ~uintptr_t{7}) == (jccAddr & ~uintptr_t{7}) && jccAddr == immAddr + 1) {
        const uint8_t pair[2] = {wantCount, wantJcc};
        ok = PatchBytesAtomicInAlignedQword(g_immAddr, pair, sizeof(pair));
    } else if (wantCount < kStockSpinCount) {
        // Fallback if a future build splits the 8-byte boundary: set `jb` first, then lower imm8.
        ok = PatchBytes(g_jccAddr, &wantJcc, 1) && PatchBytes(g_immAddr, &wantCount, 1);
    } else {
        ok = PatchBytes(g_immAddr, &wantCount, 1) && PatchBytes(g_jccAddr, &wantJcc, 1);
    }

    if (!ok) {
        Log("[worker-spin] failed to patch TrySleep spin count at exe+0x%zX",
            static_cast<size_t>(g_immAddr - Game().base));
        return;
    }

    const uint8_t prev = g_currentIters;
    g_currentIters = wantCount;
    if (wantCount == kStockSpinCount) {
        Log("[worker-spin] TrySleep spin count restored to %u (stock)", static_cast<unsigned>(kStockSpinCount));
    } else {
        Log("[worker-spin] TrySleep spin count set to %u (was %u)",
            static_cast<unsigned>(wantCount), static_cast<unsigned>(prev));
    }
}

#ifdef S2PF_SELFTEST
uint8_t* WorkerSpinSiteForTest()
{
    return g_immAddr;
}
#endif

}  // namespace s2pf

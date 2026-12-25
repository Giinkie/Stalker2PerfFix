#include "common.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace s2pf {
namespace {

GameModule g_game{};

int HexVal(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

struct PatternByte {
    uint8_t value = 0;
    bool wildcard = false;
};

bool ParsePattern(const char* pattern, std::vector<PatternByte>& out)
{
    out.clear();
    if (!pattern) return false;

    const char* p = pattern;
    while (*p) {
        while (*p && std::isspace(static_cast<unsigned char>(*p))) ++p;
        if (!*p) break;

        if (p[0] == '?' && p[1] == '?') {
            out.push_back({0, true});
            p += 2;
        } else if (p[0] == '?' && (!p[1] || std::isspace(static_cast<unsigned char>(p[1])))) {
            out.push_back({0, true});
            p += 1;
        } else {
            const int hi = HexVal(p[0]);
            const int lo = p[1] ? HexVal(p[1]) : -1;
            if (hi < 0 || lo < 0) return false;
            out.push_back({static_cast<uint8_t>((hi << 4) | lo), false});
            p += 2;
        }
    }
    return !out.empty();
}

}  // namespace

const GameModule& Game()
{
    return g_game;
}

void SetGameModule(const GameModule& mod)
{
    g_game = mod;
}

bool ParseMappedImage(GameModule& out, uint8_t* base)
{
    if (!base) return false;

    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;

    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64) {
        return false;
    }

    out = GameModule{};
    out.base = base;
    out.timeDateStamp = nt->FileHeader.TimeDateStamp;
    out.sizeOfImage = nt->OptionalHeader.SizeOfImage;

    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        char name[9] = {};
        std::memcpy(name, sec->Name, 8);
        const size_t span = sec->Misc.VirtualSize ? sec->Misc.VirtualSize : sec->SizeOfRawData;
        Section s{base + sec->VirtualAddress, base + sec->VirtualAddress + span};
        if (std::strcmp(name, ".text") == 0) out.text = s;
        else if (std::strcmp(name, ".rdata") == 0) out.rdata = s;
        else if (std::strcmp(name, ".data") == 0) out.data = s;
    }

    return out.text.begin != nullptr && out.rdata.begin != nullptr;
}

bool ParseModule(GameModule& out, HMODULE module)
{
    HMODULE target = module ? module : GetModuleHandleW(nullptr);
    if (!target) return false;
    return ParseMappedImage(out, reinterpret_cast<uint8_t*>(target));
}

bool NoteGameBuild(const GameModule& game)
{
    constexpr uint32_t kKnownSteam215Timestamp = 0x8BC4E2C8u;
    constexpr uint32_t kKnownSteam215SizeOfImage = 0x0B93C000u;
    constexpr uint32_t kKnownSteamLatestTimestamp = 0xB3C6C8B4u;
    constexpr uint32_t kKnownSteamLatestSizeOfImage = 0x0B95C000u;
    constexpr uint32_t kKnownSteamPrevTimestamp = 0x2B1AEEBFu;
    constexpr uint32_t kKnownSteamPrevSizeOfImage = 0x0B954000u;
    constexpr uint32_t kKnownWinGdkTimestamp = 0xBCFCD877u;
    constexpr uint32_t kKnownWinGdkSizeOfImage = 0x0AD8C000u;

    const bool knownSteam =
        (game.timeDateStamp == kKnownSteam215Timestamp && game.sizeOfImage == kKnownSteam215SizeOfImage) ||
        (game.timeDateStamp == kKnownSteamLatestTimestamp && game.sizeOfImage == kKnownSteamLatestSizeOfImage) ||
        (game.timeDateStamp == kKnownSteamPrevTimestamp && game.sizeOfImage == kKnownSteamPrevSizeOfImage);
    const bool knownWinGdk =
        (game.timeDateStamp == kKnownWinGdkTimestamp && game.sizeOfImage == kKnownWinGdkSizeOfImage);
    if (knownSteam) {
        Log("[core] game build verified: Steam (TimeDateStamp 0x%08X, SizeOfImage 0x%X)",
            game.timeDateStamp, game.sizeOfImage);
    } else if (knownWinGdk) {
        Log("[core] game build verified: Xbox/MS Store WinGDK (TimeDateStamp 0x%08X, SizeOfImage 0x%X)",
            game.timeDateStamp, game.sizeOfImage);
    } else {
        Log("[core] game build fingerprint: TimeDateStamp 0x%08X, SizeOfImage 0x%X "
            "(dynamic pattern scan active; each fix verifies its own signatures and skips mismatches)",
            game.timeDateStamp, game.sizeOfImage);
    }
    return knownSteam || knownWinGdk;
}

std::vector<uint8_t*> FindPatternAll(const Section& sec, const char* pattern, size_t maxHits)
{
    std::vector<uint8_t*> hits;
    std::vector<PatternByte> pat;
    if (!sec.begin || !sec.end || !ParsePattern(pattern, pat)) return hits;

    const size_t secSize = sec.Size();
    const size_t patLen = pat.size();
    if (secSize < patLen || maxHits == 0) return hits;

    size_t anchorIdx = 0;
    bool hasAnchor = false;
    for (size_t i = 0; i < patLen; ++i) {
        if (!pat[i].wildcard) {
            anchorIdx = i;
            hasAnchor = true;
            break;
        }
    }

    const size_t lastStart = secSize - patLen;
    for (size_t i = 0; i <= lastStart;) {
        if (hasAnchor) {
            const uint8_t* found = static_cast<const uint8_t*>(
                std::memchr(sec.begin + i + anchorIdx, pat[anchorIdx].value, lastStart - i + 1));
            if (!found) break;
            i = static_cast<size_t>(found - sec.begin) - anchorIdx;
        }

        bool match = true;
        for (size_t j = 0; j < patLen; ++j) {
            if (!pat[j].wildcard && sec.begin[i + j] != pat[j].value) {
                match = false;
                break;
            }
        }
        if (match) {
            hits.push_back(sec.begin + i);
            if (hits.size() >= maxHits) break;
        }
        ++i;
    }

    return hits;
}

std::vector<uint8_t*> FindRipRefs(
    const Section& sec, const char* pattern, size_t dispOffset, size_t instrLen,
    const uint8_t* target, size_t maxHits)
{
    std::vector<uint8_t*> hits;
    std::vector<PatternByte> pat;
    if (!sec.begin || !sec.end || !target || !ParsePattern(pattern, pat)) return hits;

    const size_t secSize = sec.Size();
    const size_t patLen = pat.size();
    if (secSize < patLen || maxHits == 0 || dispOffset + 4 > instrLen || instrLen > patLen) return hits;

    size_t anchorIdx = 0;
    bool hasAnchor = false;
    for (size_t i = 0; i < patLen; ++i) {
        if (!pat[i].wildcard) {
            anchorIdx = i;
            hasAnchor = true;
            break;
        }
    }

    const size_t lastStart = secSize - patLen;
    for (size_t i = 0; i <= lastStart;) {
        if (hasAnchor) {
            const uint8_t* found = static_cast<const uint8_t*>(
                std::memchr(sec.begin + i + anchorIdx, pat[anchorIdx].value, lastStart - i + 1));
            if (!found) break;
            i = static_cast<size_t>(found - sec.begin) - anchorIdx;
        }

        bool match = true;
        for (size_t j = 0; j < patLen; ++j) {
            if (!pat[j].wildcard && sec.begin[i + j] != pat[j].value) {
                match = false;
                break;
            }
        }
        if (match) {
            uint8_t* const addr = sec.begin + i;
            if (RipTarget(addr, dispOffset, instrLen) == target) {
                hits.push_back(addr);
                if (hits.size() >= maxHits) break;
            }
        }
        ++i;
    }

    return hits;
}

uint8_t* FindPattern(const Section& sec, const char* pattern)
{
    const auto hits = FindPatternAll(sec, pattern, 2);
    return hits.size() == 1 ? hits[0] : nullptr;
}

uint8_t* RipTarget(const uint8_t* instr, size_t dispOffset, size_t instrLen)
{
    if (!instr) return nullptr;
    int32_t disp = 0;
    std::memcpy(&disp, instr + dispOffset, sizeof(disp));
    return const_cast<uint8_t*>(instr + instrLen + static_cast<intptr_t>(disp));
}

bool PatchBytes(void* dst, const void* src, size_t len)
{
    if (!dst || !src || len == 0) return false;
    DWORD oldProtect = 0;
    if (!VirtualProtect(dst, len, PAGE_EXECUTE_READWRITE, &oldProtect)) return false;
    std::memcpy(dst, src, len);
    DWORD dummy = 0;
    VirtualProtect(dst, len, oldProtect, &dummy);
    FlushInstructionCache(GetCurrentProcess(), dst, len);
    return true;
}

bool PatchBytesAtomicInAlignedQword(void* dst, const void* src, size_t len)
{
    if (!dst || !src || len == 0 || len > sizeof(uint64_t)) return false;

    const uintptr_t addr = reinterpret_cast<uintptr_t>(dst);
    const uintptr_t alignedAddr = addr & ~uintptr_t{7};
    const uintptr_t endAddr = addr + len - 1;
    if ((endAddr & ~uintptr_t{7}) != alignedAddr) {
        return PatchBytes(dst, src, len);
    }

    const size_t offsetInQword = static_cast<size_t>(addr - alignedAddr);
    auto* const targetQword = reinterpret_cast<volatile LONG64*>(alignedAddr);

    DWORD oldProtect = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(alignedAddr), sizeof(uint64_t), PAGE_EXECUTE_READWRITE, &oldProtect)) {
        return false;
    }

    for (;;) {
        const LONG64 cur = *targetQword;
        uint64_t desired = static_cast<uint64_t>(cur);
        std::memcpy(reinterpret_cast<uint8_t*>(&desired) + offsetInQword, src, len);
        const LONG64 next = static_cast<LONG64>(desired);
        if (InterlockedCompareExchange64(targetQword, next, cur) == cur) {
            break;
        }
    }

    DWORD dummy = 0;
    VirtualProtect(reinterpret_cast<void*>(alignedAddr), sizeof(uint64_t), oldProtect, &dummy);
    FlushInstructionCache(GetCurrentProcess(), dst, len);
    return true;
}

bool PatchPointer(void* dst, void* value)
{
    if (!dst) return false;
    DWORD oldProtect = 0;
    if (!VirtualProtect(dst, sizeof(void*), PAGE_READWRITE, &oldProtect)) return false;
    InterlockedExchangePointer(reinterpret_cast<PVOID volatile*>(dst), value);
    DWORD dummy = 0;
    VirtualProtect(dst, sizeof(void*), oldProtect, &dummy);
    return true;
}

void* AllocNearCode(const GameModule& game, size_t size)
{
    if (!game.base || size == 0) return nullptr;

    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    const uintptr_t gran = si.dwAllocationGranularity ? si.dwAllocationGranularity : 0x10000;
    const uintptr_t baseAddr = reinterpret_cast<uintptr_t>(game.base);
    constexpr uintptr_t kMaxDist = 0x70000000ull;  // safely inside +/- 2 GB rel32 reach

    const uintptr_t minAddr = std::max<uintptr_t>(
        reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress),
        baseAddr > kMaxDist ? baseAddr - kMaxDist : 0);
    const uintptr_t maxAddr = std::min<uintptr_t>(
        reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress),
        baseAddr + kMaxDist);

    const uintptr_t endImage = baseAddr + game.sizeOfImage;
    uintptr_t probe = (endImage + gran - 1) & ~(gran - 1);

    auto tryRange = [&](uintptr_t lo, uintptr_t hi) -> void* {
        MEMORY_BASIC_INFORMATION mbi{};
        uintptr_t cur = lo;
        while (cur < hi && VirtualQuery(reinterpret_cast<LPCVOID>(cur), &mbi, sizeof(mbi)) == sizeof(mbi)) {
            const uintptr_t regBase = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
            const uintptr_t aligned = (regBase + gran - 1) & ~(gran - 1);
            if (mbi.State == MEM_FREE && aligned >= regBase) {
                const uintptr_t regEnd = regBase + mbi.RegionSize;
                if (regEnd > aligned && (regEnd - aligned) >= size) {
                    void* p = VirtualAlloc(reinterpret_cast<LPVOID>(aligned), size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
                    if (p) return p;
                }
            }
            const uintptr_t next = regBase + mbi.RegionSize;
            if (next <= cur) break;
            cur = next;
        }
        return nullptr;
    };

    if (void* p = tryRange(probe, maxAddr)) return p;
    return tryRange(minAddr, baseAddr);
}

unsigned UsableLogicalProcessors()
{
    DWORD_PTR processMask = 0, systemMask = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &processMask, &systemMask) && processMask) {
        unsigned count = 0;
        for (; processMask; processMask &= processMask - 1) ++count;
        return count;
    }
    return GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
}

void DescribeThread(HANDLE thread, const wchar_t* name)
{
    using Fn = HRESULT(WINAPI*)(HANDLE, PCWSTR);
    static const auto fn = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription"));
    if (fn && thread && name) fn(thread, name);
}

}  // namespace s2pf

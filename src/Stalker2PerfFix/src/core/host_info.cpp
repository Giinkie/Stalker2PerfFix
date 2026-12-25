// Host environment identification ([host]) logged once at startup (OS / Wine / Proton / CrossOver).
// Uses KERNEL32.dll and runtime GetModuleHandleW(L"ntdll.dll") lookups only; never logs paths or usernames.
#include "common.h"

#include <cstdio>
#include <cstring>

namespace s2pf {

// Extracts the final path component (either slash; trailing slashes ignored) containing only safe
// name characters ([a-zA-Z0-9 ._+-()]) and length < size; otherwise clears out.
void HostNameTail(const char* text, char* out, size_t size)
{
    if (!out || size == 0) return;
    out[0] = '\0';
    if (!text) return;

    size_t end = std::strlen(text);
    while (end > 0 && (text[end - 1] == '/' || text[end - 1] == '\\')) --end;
    size_t begin = end;
    while (begin > 0 && text[begin - 1] != '/' && text[begin - 1] != '\\') --begin;
    if (begin == end || (end - begin) >= size) return;

    for (size_t i = begin; i < end; ++i) {
        const char c = text[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == ' ' || c == '.' ||
                        c == '_' || c == '-' || c == '+' || c == '(' || c == ')';
        if (!ok) return;
    }

    std::memcpy(out, text + begin, end - begin);
    out[end - begin] = '\0';
}

// Copies printable ASCII (0x20..0x7E) into out, replacing any other byte with '?'.
void HostPlainText(const char* text, char* out, size_t size)
{
    if (!out || size == 0) return;
    size_t n = 0;
    if (text) {
        for (; text[n] != '\0' && n + 1 < size; ++n) {
            const unsigned char c = static_cast<unsigned char>(text[n]);
            out[n] = (c >= 0x20 && c <= 0x7E) ? static_cast<char>(c) : '?';
        }
    }
    out[n] = '\0';
}

struct HostInfoData {
    DWORD winMajor = 0;
    DWORD winMinor = 0;
    DWORD winBuild = 0;
    bool hasWinVer = false;
    bool isWine = false;
    char wineVer[64] = {};
    char hostSys[64] = {};
    char hostRel[64] = {};
    bool hasProtonEnv = false;
    char protonName[64] = {};
    bool steamDeck = false;
    bool crossOver = false;
    bool hasSteamCompat = false;
    double ramGiB = 0.0;
    unsigned logicalCpus = 0;
};

namespace {

bool EnvCopy(const char* name, char* out, size_t size)
{
    out[0] = '\0';
    const DWORD n = GetEnvironmentVariableA(name, out, static_cast<DWORD>(size));
    if (n == 0) return false;
    if (n >= size) out[0] = '\0';
    return true;
}

void PopulateHostInfo(HostInfoData& info)
{
    info = HostInfoData{};

    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (ntdll) {
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        if (const auto rtlGetVersion =
                reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"))) {
            OSVERSIONINFOW vi{};
            vi.dwOSVersionInfoSize = sizeof(vi);
            if (rtlGetVersion(&vi) == 0) {
                info.winMajor = vi.dwMajorVersion;
                info.winMinor = vi.dwMinorVersion;
                info.winBuild = vi.dwBuildNumber;
                info.hasWinVer = true;
            }
        }

        using WineGetVersionFn = const char*(__cdecl*)();
        if (const auto wineGetVersion =
                reinterpret_cast<WineGetVersionFn>(GetProcAddress(ntdll, "wine_get_version"))) {
            info.isWine = true;
            HostPlainText(wineGetVersion(), info.wineVer, sizeof(info.wineVer));
        }

        using WineGetHostVersionFn = void(__cdecl*)(const char**, const char**);
        if (const auto wineGetHostVersion =
                reinterpret_cast<WineGetHostVersionFn>(GetProcAddress(ntdll, "wine_get_host_version"))) {
            info.isWine = true;
            const char* sys = nullptr;
            const char* rel = nullptr;
            wineGetHostVersion(&sys, &rel);
            HostPlainText(sys, info.hostSys, sizeof(info.hostSys));
            HostPlainText(rel, info.hostRel, sizeof(info.hostRel));
        }
    }

    char buf[1024] = {};
    if (EnvCopy("STEAM_COMPAT_TOOL_PATHS", buf, sizeof(buf))) {
        info.hasProtonEnv = true;
        if (buf[0] != '\0') {
            char* from = buf;
            if (((buf[0] >= 'A' && buf[0] <= 'Z') || (buf[0] >= 'a' && buf[0] <= 'z')) &&
                buf[1] == ':' && (buf[2] == '\\' || buf[2] == '/')) {
                from = buf + 2;
            }
            if (char* colon = std::strchr(from, ':')) *colon = '\0';
            HostNameTail(buf, info.protonName, sizeof(info.protonName));
        }
    }
    if (EnvCopy("SteamDeck", buf, sizeof(buf)) && std::strcmp(buf, "1") == 0) {
        info.steamDeck = true;
    }
    if (EnvCopy("CX_BOTTLE", buf, sizeof(buf)) || EnvCopy("CX_ROOT", buf, sizeof(buf))) {
        info.crossOver = true;
    }
    if (EnvCopy("STEAM_COMPAT_DATA_PATH", buf, sizeof(buf)) ||
        EnvCopy("SteamGameId", buf, sizeof(buf))) {
        info.hasSteamCompat = true;
    }

    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        info.ramGiB = static_cast<double>(ms.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0);
    }
    info.logicalCpus = UsableLogicalProcessors();
}

void AppendWinLabel(const HostInfoData& info, char* out, size_t size, bool includeBuildWord)
{
    if (!info.hasWinVer) {
        std::snprintf(out, size, "Windows unknown");
        return;
    }
    if (info.winMajor == 10 && info.winBuild >= 22000) {
        std::snprintf(out, size, includeBuildWord ? "Windows 11 (build %lu" : "Windows 11 build %lu",
                      static_cast<unsigned long>(info.winBuild));
    } else if (info.winMajor == 10) {
        std::snprintf(out, size, includeBuildWord ? "Windows 10 (build %lu" : "Windows 10 build %lu",
                      static_cast<unsigned long>(info.winBuild));
    } else {
        std::snprintf(out, size, includeBuildWord ? "Windows %lu.%lu (build %lu" : "Windows %lu.%lu build %lu",
                      static_cast<unsigned long>(info.winMajor),
                      static_cast<unsigned long>(info.winMinor),
                      static_cast<unsigned long>(info.winBuild));
    }
}

void FormatHostInfo(const HostInfoData& info, char* out, size_t size)
{
    if (!out || size == 0) return;
    out[0] = '\0';

    if (!info.isWine) {
        char winBuf[64] = {};
        AppendWinLabel(info, winBuf, sizeof(winBuf), true);
        std::snprintf(out, size, "%s, %.1f GiB RAM, %u logical CPUs)",
                      winBuf, info.ramGiB, info.logicalCpus);
        return;
    }

    size_t pos = 0;
    auto append = [&](const char* s) {
        if (pos >= size) return;
        const int n = std::snprintf(out + pos, size - pos, "%s", s);
        if (n > 0) pos = (pos + static_cast<size_t>(n) < size) ? pos + static_cast<size_t>(n) : size - 1;
    };

    append("Wine");
    if (info.wineVer[0] != '\0') {
        append(" ");
        append(info.wineVer);
    }
    if (info.hostSys[0] != '\0') {
        append(" on ");
        append(info.hostSys);
        if (info.hostRel[0] != '\0') {
            append(" ");
            append(info.hostRel);
        }
    }

    append(" (");
    bool needComma = false;
    auto appendTag = [&](const char* tag) {
        if (needComma) append(", ");
        append(tag);
        needComma = true;
    };

    if (info.protonName[0] != '\0') {
        appendTag(info.protonName);
    } else if (info.hasProtonEnv) {
        appendTag("Proton");
    } else if (info.crossOver) {
        appendTag("CrossOver");
    } else if (info.hasSteamCompat) {
        appendTag("Steam");
    } else {
        appendTag("plain Wine");
    }
    if (info.steamDeck) {
        appendTag("Steam Deck");
    }

    char winBuf[64] = {};
    AppendWinLabel(info, winBuf, sizeof(winBuf), false);
    char tail[128] = {};
    std::snprintf(tail, sizeof(tail), "; %s, %.1f GiB RAM, %u logical CPUs)",
                  winBuf, info.ramGiB, info.logicalCpus);
    append(tail);
}

}  // namespace

void LogHostInfo()
{
    HostInfoData info{};
    PopulateHostInfo(info);
    char buf[384] = {};
    FormatHostInfo(info, buf, sizeof(buf));
    Log("[host] %s", buf);
}

#ifdef S2PF_SELFTEST
bool HostInfoUnitTest()
{
    char out[32] = {};

    // Unix path tail.
    HostNameTail("/home/user/.steam/root/compatibilitytools.d/GE-Proton9-18/", out, sizeof(out));
    if (std::strcmp(out, "GE-Proton9-18") != 0) return false;

    // Windows drive path tail with trailing backslashes.
    HostNameTail("Z:\\home\\bob\\Proton 9.0\\\\", out, sizeof(out));
    if (std::strcmp(out, "Proton 9.0") != 0) return false;

    // Unsafe characters rejected.
    HostNameTail("/tmp/bad$name!", out, sizeof(out));
    if (out[0] != '\0') return false;

    // Over-long tail rejected.
    HostNameTail("/tmp/0123456789012345678901234567890123456789", out, sizeof(out));
    if (out[0] != '\0') return false;

    // Plain ASCII sanitization.
    HostPlainText("Linux\t6.11\x01\xFF", out, sizeof(out));
    if (std::strcmp(out, "Linux?6.11??") != 0) return false;

    char line[384] = {};

    // Native Windows 10.
    HostInfoData win10{};
    win10.hasWinVer = true;
    win10.winMajor = 10;
    win10.winBuild = 19045;
    win10.ramGiB = 16.0;
    win10.logicalCpus = 12;
    FormatHostInfo(win10, line, sizeof(line));
    if (std::strcmp(line, "Windows 10 (build 19045, 16.0 GiB RAM, 12 logical CPUs)") != 0) return false;

    // Native Windows 11.
    HostInfoData win11{};
    win11.hasWinVer = true;
    win11.winMajor = 10;
    win11.winBuild = 26100;
    win11.ramGiB = 31.9;
    win11.logicalCpus = 24;
    FormatHostInfo(win11, line, sizeof(line));
    if (std::strcmp(line, "Windows 11 (build 26100, 31.9 GiB RAM, 24 logical CPUs)") != 0) return false;

    // Wine + Proton + Steam Deck.
    HostInfoData proton{};
    proton.hasWinVer = true;
    proton.winMajor = 10;
    proton.winBuild = 19045;
    proton.isWine = true;
    strcpy_s(proton.wineVer, "9.0");
    strcpy_s(proton.hostSys, "Linux");
    strcpy_s(proton.hostRel, "6.11");
    proton.hasProtonEnv = true;
    strcpy_s(proton.protonName, "Proton 9.0");
    proton.steamDeck = true;
    proton.ramGiB = 15.6;
    proton.logicalCpus = 8;
    FormatHostInfo(proton, line, sizeof(line));
    if (std::strcmp(line, "Wine 9.0 on Linux 6.11 (Proton 9.0, Steam Deck; Windows 10 build 19045, 15.6 GiB RAM, 8 logical CPUs)") != 0) {
        return false;
    }

    // CrossOver on macOS.
    HostInfoData xo{};
    xo.hasWinVer = true;
    xo.winMajor = 10;
    xo.winBuild = 19045;
    xo.isWine = true;
    strcpy_s(xo.wineVer, "9.0");
    strcpy_s(xo.hostSys, "Darwin");
    strcpy_s(xo.hostRel, "24.1");
    xo.crossOver = true;
    xo.ramGiB = 32.0;
    xo.logicalCpus = 16;
    FormatHostInfo(xo, line, sizeof(line));
    if (std::strcmp(line, "Wine 9.0 on Darwin 24.1 (CrossOver; Windows 10 build 19045, 32.0 GiB RAM, 16 logical CPUs)") != 0) {
        return false;
    }

    return true;
}
#endif

}  // namespace s2pf

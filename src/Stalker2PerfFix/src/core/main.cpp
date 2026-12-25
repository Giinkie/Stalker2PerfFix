#include "common.h"

#include <atomic>
#include <cwchar>
#include <string>

namespace s2pf {
namespace {

HANDLE g_instanceEvent = nullptr;
HANDLE g_stopEvent = nullptr;
HANDLE g_monitorThread = nullptr;
std::wstring g_iniPath;
std::atomic<bool> g_initialized{false};

std::wstring ModulePath(HMODULE mod)
{
    wchar_t buf[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(mod, buf, MAX_PATH);
    return (n > 0 && n < MAX_PATH) ? std::wstring(buf, n) : std::wstring();
}

std::wstring BaseName(const std::wstring& path)
{
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring DirName(const std::wstring& path)
{
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : path.substr(0, slash);
}

bool FileExists(const std::wstring& path)
{
    const DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

void LogSiblingMods(const std::wstring& binDir)
{
    const struct {
        const wchar_t* dll;
        const char* modName;
    } siblings[] = {
#ifdef S2PF_ASI_BUILD
        {L"version.dll", "version.dll"},
        {L"dsound.dll", "ASI Loader (dsound.dll)"},
        {L"winhttp.dll", "ASI Loader (winhttp.dll)"},
#endif
        {L"dxgi.dll", "OptiScaler (dxgi.dll)"},
        {L"winmm.dll", "S2AE (winmm.dll)"},
        {L"dwmapi.dll", "UE4SS (dwmapi.dll)"},
    };

    for (const auto& s : siblings) {
        const bool onDisk = FileExists(binDir + L"\\" + s.dll);
        const bool loaded = GetModuleHandleW(s.dll) != nullptr;
        if (onDisk || loaded) {
            Log("[core] sibling detected: %s [on_disk=%d loaded=%d]", s.modName, onDisk ? 1 : 0, loaded ? 1 : 0);
        }
    }
}

DWORD WINAPI ConfigMonitorProc(LPVOID)
{
    DescribeThread(GetCurrentThread(), L"S2PF_ConfigMonitor");
    while (g_stopEvent && WaitForSingleObject(g_stopEvent, 1000) == WAIT_TIMEOUT) {
        Config reloaded{};
        if (ReloadConfigIfChanged(g_iniPath, reloaded)) {
            OnConfigReloaded(reloaded);
        } else {
            TickAllFixes(ActiveConfig());
        }
    }
    return 0;
}

void InitForGame(HMODULE selfModule)
{
    if (g_initialized.exchange(true)) return;

    const std::wstring selfDir = DirName(ModulePath(selfModule));
    const std::wstring exeDir = DirName(ModulePath(nullptr));
    const DWORD pid = GetCurrentProcessId();

    wchar_t eventName[64] = {};
    swprintf_s(eventName, L"Local\\Stalker2PerfFix_Active_%lu", pid);
    SetLastError(ERROR_SUCCESS);
    g_instanceEvent = CreateEventW(nullptr, TRUE, FALSE, eventName);
    if (g_instanceEvent && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(g_instanceEvent);
        g_instanceEvent = nullptr;
        if (_wcsicmp(selfDir.c_str(), exeDir.c_str()) != 0) {
            OpenLog(selfDir + L"\\Stalker2PerfFix.log");
            Log("[core] Stalker2PerfFix is already active in this process (PID %lu); skipping duplicate initialization (remove either version.dll or Stalker2PerfFix.asi)",
                pid);
            CloseLog();
        }
        g_initialized.store(false);
        return;
    }

#ifdef S2PF_ASI_BUILD
    std::wstring workDir = selfDir;
    bool usedExeFallback = false;
    if (!FileExists(selfDir + L"\\Stalker2PerfFix.ini") &&
        _wcsicmp(selfDir.c_str(), exeDir.c_str()) != 0 &&
        FileExists(exeDir + L"\\Stalker2PerfFix.ini")) {
        workDir = exeDir;
        usedExeFallback = true;
    }
    g_iniPath = workDir + L"\\Stalker2PerfFix.ini";
    OpenLog(workDir + L"\\Stalker2PerfFix.log");
    Log("[core] Stalker2PerfFix v%s%s initialized (mode: asi)", S2PF_VERSION, S2PF_RELEASE_SUFFIX);
    LogHostInfo();
    if (usedExeFallback) {
        Log("[core] using Stalker2PerfFix.ini from game binary directory");
    }
#else
    g_iniPath = selfDir + L"\\Stalker2PerfFix.ini";
    OpenLog(selfDir + L"\\Stalker2PerfFix.log");
    Log("[core] Stalker2PerfFix v%s%s initialized (proxy: version.dll)", S2PF_VERSION, S2PF_RELEASE_SUFFIX);
    LogHostInfo();
#endif

    GameModule mod{};
    if (!ParseModule(mod, nullptr)) {
        Log("[core] failed to parse host PE headers");
        return;
    }
    SetGameModule(mod);
    NoteGameBuild(mod);
    LogDebug("[core] sections: .text=0x%zX .rdata=0x%zX .data=0x%zX",
             mod.text.Size(), mod.rdata.Size(), mod.data.Size());

    LogSiblingMods(exeDir);

    Config cfg{};
    if (LoadConfig(g_iniPath, cfg)) {
        Log("[core] loaded Stalker2PerfFix.ini (Enabled=%d, LogLevel=%d)", cfg.enabled ? 1 : 0, cfg.logLevel);
    } else {
        SetActiveConfig(cfg);
        Log("[core] Stalker2PerfFix.ini not found, using defaults (Enabled=%d, LogLevel=%d)",
            cfg.enabled ? 1 : 0, cfg.logLevel);
    }

    InstallAllFixes(Game(), cfg);

    g_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (g_stopEvent) {
        g_monitorThread = CreateThread(nullptr, 0, ConfigMonitorProc, nullptr, 0, nullptr);
    }
}

void ShutdownForGame(bool processTerminating)
{
    if (!g_initialized.exchange(false)) return;

    if (g_stopEvent) SetEvent(g_stopEvent);
    if (!processTerminating && g_monitorThread) {
        WaitForSingleObject(g_monitorThread, 500);
    }
    if (g_monitorThread) {
        CloseHandle(g_monitorThread);
        g_monitorThread = nullptr;
    }
    if (g_stopEvent) {
        CloseHandle(g_stopEvent);
        g_stopEvent = nullptr;
    }

    ShutdownAllFixes(processTerminating);
    CloseLog();

    if (g_instanceEvent) {
        CloseHandle(g_instanceEvent);
        g_instanceEvent = nullptr;
    }
}

}  // namespace
}  // namespace s2pf

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
    switch (ul_reason_for_call) {
    case DLL_PROCESS_ATTACH: {
        DisableThreadLibraryCalls(hModule);
#ifndef S2PF_ASI_BUILD
        if (!s2pf::ResolveVersionProxy()) return FALSE;
#endif

        const std::wstring hostName = s2pf::BaseName(s2pf::ModulePath(nullptr));
        if (_wcsicmp(hostName.c_str(), L"Stalker2-Win64-Shipping.exe") == 0 ||
            _wcsicmp(hostName.c_str(), L"Stalker2-WinGDK-Shipping.exe") == 0) {
            s2pf::InitForGame(hModule);
        }
        break;
    }
    case DLL_PROCESS_DETACH:
        s2pf::ShutdownForGame(lpReserved != nullptr);
        break;
    default:
        break;
    }
    return TRUE;
}

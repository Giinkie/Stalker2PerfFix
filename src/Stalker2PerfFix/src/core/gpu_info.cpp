// Shared DXGI GPU adapter detection & local VRAM budget query ([gpu]):
// Zero static dxgi.lib import so the ASI edition stays KERNEL32.dll-only.
// Never calls LoadLibraryW and never touches OptiScaler's local Win64\dxgi.dll proxy:
// inspects already-loaded System32\dxgi.dll only, retrying cleanly on future ticks.
// NEVER call PollGpuAdapterInfo() inside DllMain (Loader Lock).
#include "common.h"

#include <dxgi1_4.h>

#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>

namespace s2pf {
namespace {

constexpr uint64_t kMiB = 1024ull * 1024ull;

SRWLOCK g_gpuLock = SRWLOCK_INIT;
GpuAdapterInfo g_gpuInfo{};
IDXGIAdapter3* g_adapter3 = nullptr;
bool g_initAttempted = false;
bool g_loggedAdapter = false;
#ifdef S2PF_SELFTEST
bool g_testOverride = false;
#endif

GpuVendor VendorFromId(uint32_t vendorId)
{
    switch (vendorId) {
    case 0x1002u:
        return GpuVendor::Amd;
    case 0x10DEu:
        return GpuVendor::Nvidia;
    case 0x8086u:
        return GpuVendor::Intel;
    default:
        return GpuVendor::Other;
    }
}

const char* VendorName(GpuVendor vendor)
{
    switch (vendor) {
    case GpuVendor::Amd:
        return "AMD";
    case GpuVendor::Nvidia:
        return "NVIDIA";
    case GpuVendor::Intel:
        return "Intel";
    case GpuVendor::Other:
        return "Other";
    case GpuVendor::Unknown:
    default:
        return "Unknown";
    }
}

void CopyDescriptionUtf8(const wchar_t (&src)[128], char (&dst)[128])
{
    std::memset(dst, 0, sizeof(dst));
    const size_t wideLen = wcsnlen(src, 128);
    if (wideLen == 0) {
        std::snprintf(dst, sizeof(dst), "Unknown");
        return;
    }

    int written = WideCharToMultiByte(
        CP_UTF8, 0, src, static_cast<int>(wideLen),
        dst, static_cast<int>(sizeof(dst) - 1), nullptr, nullptr);
    if (written <= 0) {
        // Fallback ASCII copy if UTF-8 conversion failed (e.g. buffer overflow on multi-byte glyphs).
        size_t j = 0;
        for (size_t i = 0; i < wideLen && j + 1 < sizeof(dst); ++i) {
            const wchar_t ch = src[i];
            dst[j++] = (ch >= 0x20 && ch <= 0x7E) ? static_cast<char>(ch) : '?';
        }
        dst[j] = '\0';
        if (j == 0) {
            std::snprintf(dst, sizeof(dst), "Unknown");
        }
        return;
    }
    dst[written] = '\0';
}

bool IsInGameExeDirectory(HMODULE mod)
{
    if (!mod) return true;
    wchar_t modPath[MAX_PATH] = {};
    wchar_t exePath[MAX_PATH] = {};
    const DWORD modLen = GetModuleFileNameW(mod, modPath, MAX_PATH);
    const DWORD exeLen = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    if (modLen == 0 || modLen >= MAX_PATH || exeLen == 0 || exeLen >= MAX_PATH) {
        return true;
    }
    const wchar_t* const modSlash = std::wcsrchr(modPath, L'\\');
    const wchar_t* const exeSlash = std::wcsrchr(exePath, L'\\');
    if (!modSlash || !exeSlash) {
        return true;
    }
    const size_t modDirLen = static_cast<size_t>(modSlash - modPath);
    const size_t exeDirLen = static_cast<size_t>(exeSlash - exePath);
    return modDirLen == exeDirLen && _wcsnicmp(modPath, exePath, modDirLen) == 0;
}

HMODULE FindSystemDxgiModule()
{
    // Never call LoadLibraryW and never touch OptiScaler's local Win64\dxgi.dll proxy:
    // inspect already-loaded System32\dxgi.dll only.
    wchar_t sysDir[MAX_PATH] = {};
    const UINT n = GetSystemDirectoryW(sysDir, MAX_PATH);
    if (n > 0 && n < MAX_PATH - 16) {
        std::wstring sysDxgi(sysDir, n);
        sysDxgi += L"\\dxgi.dll";
        HMODULE const mod = GetModuleHandleW(sysDxgi.c_str());
        if (mod) return mod;
    }

    // Fallback for Wine/Proton where module path may differ, strictly excluding game directory proxies.
    HMODULE const cand = GetModuleHandleW(L"dxgi.dll");
    if (cand && !IsInGameExeDirectory(cand)) {
        return cand;
    }
    return nullptr;
}

}  // namespace

bool PollGpuAdapterInfo()
{
    AcquireSRWLockShared(&g_gpuLock);
#ifdef S2PF_SELFTEST
    if (g_testOverride) {
        const bool det = g_gpuInfo.detected;
        ReleaseSRWLockShared(&g_gpuLock);
        return det;
    }
#endif
    if (g_gpuInfo.detected) {
        ReleaseSRWLockShared(&g_gpuLock);
        return true;
    }
    if (g_initAttempted) {
        ReleaseSRWLockShared(&g_gpuLock);
        return false;
    }
    ReleaseSRWLockShared(&g_gpuLock);

    HMODULE const dxgiMod = FindSystemDxgiModule();
    if (!dxgiMod) {
        // Real System32\dxgi.dll is not loaded yet; retry cleanly on future ticks.
        return false;
    }

    AcquireSRWLockExclusive(&g_gpuLock);
#ifdef S2PF_SELFTEST
    if (g_testOverride) {
        const bool det = g_gpuInfo.detected;
        ReleaseSRWLockExclusive(&g_gpuLock);
        return det;
    }
#endif
    if (g_gpuInfo.detected) {
        ReleaseSRWLockExclusive(&g_gpuLock);
        return true;
    }
    if (g_initAttempted) {
        ReleaseSRWLockExclusive(&g_gpuLock);
        return false;
    }
    g_initAttempted = true;
    ReleaseSRWLockExclusive(&g_gpuLock);

    using CreateFactoryFn = HRESULT(WINAPI*)(REFIID, void**);
    const auto createFactory = reinterpret_cast<CreateFactoryFn>(GetProcAddress(dxgiMod, "CreateDXGIFactory1"));
    if (!createFactory) {
        Log("[gpu] CreateDXGIFactory1 not exported by dxgi.dll: GPU detection unavailable");
        return false;
    }

    IDXGIFactory1* factory = nullptr;
    if (FAILED(createFactory(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))) || !factory) {
        Log("[gpu] CreateDXGIFactory1 failed: GPU detection unavailable");
        return false;
    }

    IDXGIAdapter1* bestAdapter = nullptr;
    DXGI_ADAPTER_DESC1 bestDesc{};
    uint64_t bestVram = 0;
    for (UINT i = 0;; ++i) {
        IDXGIAdapter1* adapter = nullptr;
        if (factory->EnumAdapters1(i, &adapter) != S_OK || !adapter) break;

        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(adapter->GetDesc1(&desc)) && (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0) {
            const uint64_t vram = static_cast<uint64_t>(desc.DedicatedVideoMemory);
            if (!bestAdapter || vram > bestVram) {
                if (bestAdapter) bestAdapter->Release();
                bestAdapter = adapter;
                bestDesc = desc;
                bestVram = vram;
                continue;
            }
        }
        adapter->Release();
    }
    factory->Release();

    if (!bestAdapter) {
        Log("[gpu] no hardware DXGI adapter found: GPU detection unavailable");
        return false;
    }

    IDXGIAdapter3* adapter3 = nullptr;
    const HRESULT hr = bestAdapter->QueryInterface(__uuidof(IDXGIAdapter3), reinterpret_cast<void**>(&adapter3));
    bestAdapter->Release();
    if (FAILED(hr) || !adapter3) {
        adapter3 = nullptr;
        Log("[gpu] IDXGIAdapter3 unavailable (hr=0x%08lX): local VRAM budget queries unavailable", hr);
    }

    GpuAdapterInfo localInfo{};
    localInfo.detected = true;
    localInfo.vendorId = static_cast<uint32_t>(bestDesc.VendorId);
    localInfo.vendor = VendorFromId(localInfo.vendorId);
    localInfo.dedicatedVramBytes = bestVram;
    CopyDescriptionUtf8(bestDesc.Description, localInfo.description);

    bool shouldLog = false;
    IDXGIAdapter3* discardedAdapter = nullptr;
    AcquireSRWLockExclusive(&g_gpuLock);
#ifdef S2PF_SELFTEST
    if (g_testOverride) {
        discardedAdapter = adapter3;
    } else
#endif
    {
        g_gpuInfo = localInfo;
        discardedAdapter = g_adapter3;
        g_adapter3 = adapter3;
        if (!g_loggedAdapter) {
            g_loggedAdapter = true;
            shouldLog = true;
        }
    }
    ReleaseSRWLockExclusive(&g_gpuLock);

    if (discardedAdapter) {
        discardedAdapter->Release();
    }

    if (shouldLog) {
        const char* const profileDesc = (localInfo.vendor == GpuVendor::Amd)
                                            ? "AMD (4 AMD-tuned tweaks ON)"
                                            : "non-AMD (4 AMD-tuned tweaks OFF)";
        Log("[gpu] adapter: %s (vendor=%s 0x%04X, dedicated=%llu MiB) -> auto vendor profile: %s",
            localInfo.description,
            VendorName(localInfo.vendor),
            static_cast<unsigned>(localInfo.vendorId),
            static_cast<unsigned long long>(localInfo.dedicatedVramBytes / kMiB),
            profileDesc);
    }
    return true;
}

const GpuAdapterInfo& ActiveGpuInfo()
{
    return g_gpuInfo;
}

bool QueryLocalVramBudget(uint64_t& outUsageBytes, uint64_t& outBudgetBytes)
{
    outUsageBytes = 0;
    outBudgetBytes = 0;

    if (!PollGpuAdapterInfo()) {
        return false;
    }

    IDXGIAdapter3* adapter = nullptr;
    AcquireSRWLockShared(&g_gpuLock);
    adapter = g_adapter3;
    if (adapter) {
        adapter->AddRef();
    }
    ReleaseSRWLockShared(&g_gpuLock);

    if (!adapter) {
        return false;
    }

    DXGI_QUERY_VIDEO_MEMORY_INFO vmi{};
    const HRESULT hr = adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &vmi);
    adapter->Release();
    if (FAILED(hr)) {
        return false;
    }

    outUsageBytes = vmi.CurrentUsage;
    outBudgetBytes = vmi.Budget;
    return true;
}

void ShutdownGpuInfo(bool processTerminating)
{
    if (processTerminating) {
        // Process is exiting (DLL_PROCESS_DETACH with lpReserved != nullptr):
        // other threads may already be terminated and COM/DXGI DLLs may be unloaded.
        // Never block on locks or call COM Release() here.
        g_adapter3 = nullptr;
        return;
    }

    IDXGIAdapter3* toRelease = nullptr;
    AcquireSRWLockExclusive(&g_gpuLock);
    toRelease = g_adapter3;
    g_adapter3 = nullptr;
    g_initAttempted = false;
    g_loggedAdapter = false;
    g_gpuInfo = GpuAdapterInfo{};
#ifdef S2PF_SELFTEST
    g_testOverride = false;
#endif
    ReleaseSRWLockExclusive(&g_gpuLock);

    if (toRelease) {
        toRelease->Release();
    }
}

bool ResolveVendorAutoBool(int configured, const GpuAdapterInfo& info)
{
    if (configured == 0) return false;
    if (configured > 0) return true;
    return info.detected && info.vendor == GpuVendor::Amd;
}

int ResolveVendorAutoInt(int configured, int amdDefault, const GpuAdapterInfo& info)
{
    if (configured >= 0) return configured;
    return (info.detected && info.vendor == GpuVendor::Amd) ? amdDefault : 0;
}

#ifdef S2PF_SELFTEST
void GpuInfoSetForTest(const GpuAdapterInfo& info)
{
    AcquireSRWLockExclusive(&g_gpuLock);
    g_gpuInfo = info;
    g_testOverride = true;
    ReleaseSRWLockExclusive(&g_gpuLock);
}

void GpuInfoResetForTest()
{
    AcquireSRWLockExclusive(&g_gpuLock);
    g_gpuInfo = GpuAdapterInfo{};
    g_testOverride = false;
    g_initAttempted = false;
    g_loggedAdapter = false;
    ReleaseSRWLockExclusive(&g_gpuLock);
}

bool GpuInfoUnitTest()
{
    // Vendor ID mapping.
    if (VendorFromId(0x1002u) != GpuVendor::Amd ||
        VendorFromId(0x10DEu) != GpuVendor::Nvidia ||
        VendorFromId(0x8086u) != GpuVendor::Intel ||
        VendorFromId(0x1414u) != GpuVendor::Other ||
        VendorFromId(0x0000u) != GpuVendor::Other) {
        return false;
    }

    GpuAdapterInfo amd{};
    amd.detected = true;
    amd.vendor = GpuVendor::Amd;
    amd.vendorId = 0x1002u;
    amd.dedicatedVramBytes = 12288ull * kMiB;

    GpuAdapterInfo nvidia{};
    nvidia.detected = true;
    nvidia.vendor = GpuVendor::Nvidia;
    nvidia.vendorId = 0x10DEu;
    nvidia.dedicatedVramBytes = 6144ull * kMiB;

    GpuAdapterInfo intel{};
    intel.detected = true;
    intel.vendor = GpuVendor::Intel;
    intel.vendorId = 0x8086u;
    intel.dedicatedVramBytes = 8192ull * kMiB;

    GpuAdapterInfo other{};
    other.detected = true;
    other.vendor = GpuVendor::Other;
    other.vendorId = 0x1234u;

    GpuAdapterInfo unknown{};  // detected = false, vendor = Unknown, vendorId = 0

    // Auto (-1): ON only on AMD, OFF on NVIDIA / Intel / Other / Unknown.
    if (!ResolveVendorAutoBool(-1, amd) || ResolveVendorAutoInt(-1, 1, amd) != 1 || ResolveVendorAutoInt(-1, 2, amd) != 2) {
        return false;
    }
    if (ResolveVendorAutoBool(-1, nvidia) || ResolveVendorAutoInt(-1, 1, nvidia) != 0) {
        return false;
    }
    if (ResolveVendorAutoBool(-1, intel) || ResolveVendorAutoInt(-1, 1, intel) != 0) {
        return false;
    }
    if (ResolveVendorAutoBool(-1, other) || ResolveVendorAutoInt(-1, 1, other) != 0) {
        return false;
    }
    if (ResolveVendorAutoBool(-1, unknown) || ResolveVendorAutoInt(-1, 1, unknown) != 0) {
        return false;
    }

    // Explicit overrides (0 / 1 / 2) override auto regardless of detected vendor.
    const GpuAdapterInfo* allVendors[] = {&amd, &nvidia, &intel, &other, &unknown};
    for (const GpuAdapterInfo* info : allVendors) {
        if (ResolveVendorAutoBool(0, *info) != false) return false;
        if (ResolveVendorAutoBool(1, *info) != true) return false;
        if (ResolveVendorAutoBool(2, *info) != true) return false;
        if (ResolveVendorAutoInt(0, 1, *info) != 0) return false;
        if (ResolveVendorAutoInt(1, 1, *info) != 1) return false;
        if (ResolveVendorAutoInt(2, 1, *info) != 2) return false;
    }

    // UTF-16 description conversion check.
    wchar_t wideDesc[128] = L"AMD Radeon RX 7900 XTX";
    char utf8Desc[128] = {};
    CopyDescriptionUtf8(wideDesc, utf8Desc);
    if (std::strcmp(utf8Desc, "AMD Radeon RX 7900 XTX") != 0) {
        return false;
    }

    // Test override / reset helpers.
    GpuInfoSetForTest(amd);
    const bool setOk = PollGpuAdapterInfo() && ActiveGpuInfo().detected && ActiveGpuInfo().vendor == GpuVendor::Amd;
    GpuInfoResetForTest();
    const bool resetOk = !ActiveGpuInfo().detected && ActiveGpuInfo().vendor == GpuVendor::Unknown;
    return setOk && resetOk;
}
#endif

}  // namespace s2pf

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#define S2PF_VERSION "1.2.0"
#define S2PF_RELEASE_SUFFIX ""

namespace s2pf {

// Grace window after first DLL initialization where UE5's delayed DefaultEngine.ini / startup CVar pass resets can be re-applied cleanly.
constexpr ULONGLONG kStartupReapplyWindowMs = 240000;

struct Section {
    uint8_t* begin = nullptr;
    uint8_t* end = nullptr;

    size_t Size() const { return end > begin ? static_cast<size_t>(end - begin) : 0; }
    bool Contains(const volatile void* p, size_t len = 1) const
    {
        if (!begin || !end || !p || len == 0) return false;
        const auto addr = reinterpret_cast<uintptr_t>(p);
        const auto lo = reinterpret_cast<uintptr_t>(begin);
        const auto hi = reinterpret_cast<uintptr_t>(end);
        return addr >= lo && addr <= hi && (hi - addr) >= len;
    }
};

struct GameModule {
    uint8_t* base = nullptr;
    uint32_t timeDateStamp = 0;
    uint32_t sizeOfImage = 0;
    Section text;
    Section rdata;
    Section data;
};

struct Config {
    bool enabled = true;
    int logLevel = 1;
    bool gpuSceneParallelUpload = true;
    int uploadMemoryKeepFrames = 600;
    int uploadFastAllocatorMinPages = 32;
    bool parallelNonWholeSceneShadows = true;
    bool downsampledOcclusionQueries = true;
    bool occlusionCullLights = true;
    bool instanceOcclusionCull = true;
    bool frustumSphereTestFirst = true;
    int lightCullingWorkloadMode = 1;
    bool gpuAsyncCompute = false;
    bool customDepthFastClear = true;
    bool hzbOcclusion = false;
    bool naniteReservedResources = true;
    bool transientIndirectArgs = true;
    bool keepUsedPsos = false;
    bool keepPrecachedPsos = false;
    bool disableD3D12ResourceLabels = true;
    bool parallelStreamingAssets = true;
    bool parallelVtFeedback = true;
    bool adjustTexturePoolToBudget = false;
    int transientHeapKeepMB = 0;
    bool lumenSortTraceTiles = false;
    int skinCacheParallelDispatch = -1;
    bool distanceFieldMergeUpdateBounds = true;
    bool sortGeneratedNaniteInstances = false;
    bool naniteTileVisBufferClear = false;
    bool vsmLightExtentShadowMask = true;
    bool vsmDynamicHzb = false;
    bool cloudExecutionFlowEarlyOut = true;
    bool hairComputeRasterCulling = true;
    bool hairVisibilityTileCompaction = true;
    int gameThreadSyncType = -1;
    bool fidelityFxFiAsyncWorkloads = false;
    int dlssAutoExposure = 0;
    int streamRegisterGranularity = 2;
    int streamAddPrimitiveGranularity = 30;
    bool asyncTickDispatch = true;
    bool asyncTickCleanup = true;
    bool concurrentTickQueue = false;
    bool projDataCache = false;
    bool taskStealFastEmpty = false;
    int workerSpinIterations = 0;
    bool allowBatchedTicks = true;
    int d3d12MaxCommandsPerList = 20000;
    bool d3d12OuterOcclusionQuery = true;
    bool adaptiveAddToWorld = false;
    int wpAsyncStreamingUpdate = -1;
    bool limitTexturePoolToVram = false;
    int ioDispatcherCacheSizeMB = -1;
    int ioDispatcherBufferMemoryMB = -1;
    int ioDispatcherDecompWorkers = 0;
    int sceneRenderTargetResizeMethod = 2;
    bool d3d12UpdateTex3DCompute = true;
    bool slateGlobalInvalidation = false;
    bool shadingModelSortBatchedLights = true;
    bool cloudEmptySpaceSkipping = true;
    bool cloudDefaultFastClear = true;
    bool approximateOcclusionQueries = true;
    bool waterMeshOcclusionCulling = true;
    bool skipMorphTargetEmptyLODs = true;
    bool distanceFieldParallelUpdate = true;
    bool audioParallelSourceProcessing = true;
    bool gscParticlePoolingForce = true;
    bool emitterFastPool = true;
    bool chaosCacheOverlappingLeaves = true;
    bool chaosSkipEmptyBodySetup = true;
    bool chaosDisableCulledContacts = true;
    bool grassMapAsyncFetch = true;
    bool slateDeferRetainedRender = true;
    bool slateIgnoreInvisibleWorldWidgets = true;
    bool frustumCullUseOctree = false;
    bool asyncRegisterLevelContext = false;
    bool chaosAsyncInitBody = false;
    bool gcIncrementalReachability = false;
    bool asyncEndOfFrameTasks = false;
    bool d3d12DriverOptimizedPsoCache = false;
    bool fxBatchAsync = true;
    int fxBatchAsyncSize = 64;
    bool fxEarlyScheduleAsync = true;
    int niagaraTickBatchSize = 16;
    int particleManagerAsyncBatchSize = 16;
    int frustumCullPrimitivesPerTask = 2048;
    int lumenScenePrimitivesPerTask = 256;
    int lumenSceneMeshCardsPerTask = 256;
    int postProcessingPreferCompute = -1;
    bool streamingAmortizeCpuToGpuCopy = true;
    bool shaderLibraryAsyncIoDontCache = true;
    bool pakCacheNewTrim = true;
    bool streamingPrestreamingRequests = true;
    int maxPrecacheRequestsInFlight = 8;
    bool shadowCsmCaching = false;
    // v1.1.0 verified optimizations (active by default)
    bool navQueryPriority = true;
    bool chaosOptimizedAabb = true;
    bool halfResDepthFastClear = true;
    bool wpAsyncStreamingPriority = true;
    // v1.2.0 verified active winners (ioDispatcherTaskPriority, naniteBinningTechnique) + rejected opt-in keys (0)
    bool ioDispatcherTaskPriority = true;
    bool asyncIoCpuWorkPriority = false;
    bool chaosDeferNarrowPhase = false;
    bool naniteBinningTechnique = true;
    bool forceParallelAnimUpdate = false;
    int rhiMinDrawsPerParallelCmdList = 0;
    int d3d12ZeroBufferSizeMB = 0;
    int gcDeferMaxSeconds = 15;
    bool hitchLedger = true;
    int hitchLedgerMs = 100;
};

// version.dll proxy forwarder resolution (called in DllMain before any host code runs).
bool ResolveVersionProxy();

// Thread-safe UTF-8 file logger.
void OpenLog(const std::wstring& path);
void CloseLog();
void SetLogDirectory(const std::wstring& dir);
const std::wstring& LogDirectory();
void Log(const char* fmt, ...);
void LogDebug(const char* fmt, ...);

#ifdef S2PF_SELFTEST
const std::vector<std::string>& GetSelfTestLog();
void ClearSelfTestLog();
#endif

// INI configuration and hot-reload tracking.
bool LoadConfig(const std::wstring& path, Config& out);
bool ReloadConfigIfChanged(const std::wstring& path, Config& out);
const Config& ActiveConfig();
void SetActiveConfig(const Config& cfg);

// PE parsing, pattern scanning, and safe memory patching.
const GameModule& Game();
void SetGameModule(const GameModule& mod);
bool ParseModule(GameModule& out, HMODULE module = nullptr);
bool ParseMappedImage(GameModule& out, uint8_t* base);
bool NoteGameBuild(const GameModule& game);

std::vector<uint8_t*> FindPatternAll(const Section& sec, const char* pattern, size_t maxHits = 64);
std::vector<uint8_t*> FindRipRefs(
    const Section& sec, const char* pattern, size_t dispOffset, size_t instrLen,
    const uint8_t* target, size_t maxHits = 64);
uint8_t* FindPattern(const Section& sec, const char* pattern);
uint8_t* RipTarget(const uint8_t* instr, size_t dispOffset, size_t instrLen);

bool PatchBytes(void* dst, const void* src, size_t len);
bool PatchBytesAtomicInAlignedQword(void* dst, const void* src, size_t len);
bool PatchPointer(void* dst, void* value);
void* AllocNearCode(const GameModule& game, size_t size);

unsigned UsableLogicalProcessors();
void DescribeThread(HANDLE thread, const wchar_t* name);
void LogHostInfo();

// Shared Loader-Lock-safe & OptiScaler-safe DXGI GPU vendor/VRAM helper (zero static dxgi.lib import).
enum class GpuVendor { Unknown, Amd, Nvidia, Intel, Other };

struct GpuAdapterInfo {
    bool detected = false;
    GpuVendor vendor = GpuVendor::Unknown;
    uint32_t vendorId = 0;
    uint64_t dedicatedVramBytes = 0;
    char description[128] = {};
};

bool PollGpuAdapterInfo();
const GpuAdapterInfo& ActiveGpuInfo();
bool QueryLocalVramBudget(uint64_t& outUsageBytes, uint64_t& outBudgetBytes);
void ShutdownGpuInfo(bool processTerminating = false);
bool ResolveVendorAutoBool(int configured, const GpuAdapterInfo& info);
int ResolveVendorAutoInt(int configured, int amdDefault, const GpuAdapterInfo& info);

// Fix lifecycle (shared between main.cpp and selftest.cpp).
void InstallAllFixes(const GameModule& game, const Config& cfg);
void TickAllFixes(const Config& cfg);
void OnConfigReloaded(const Config& cfg);
void ShutdownAllFixes(bool processTerminating = false);

// Render fixes.
bool FindGpuSceneParallelUpload();
void SetGpuSceneParallelUpload(bool enabled);
bool FindUploadMemoryKeep();
void ApplyUploadMemoryKeep(int keepFrames, int minPages);
bool FindParallelShadows();
void SetParallelShadows(bool enabled);
bool FindGpuAsyncCompute();
void ApplyGpuAsyncCompute(bool asyncCompute, bool customDepthFastClear, bool hzbOcclusion);
bool FindGpuCulling();
void ApplyGpuCulling(
    bool downsampledOcclusion, bool occlusionCullLights, bool instanceOcclusionCull,
    bool frustumSphereFirst, int lightCullingWorkloadMode);
bool FindGpuVram();
void ApplyGpuVram(
    bool naniteReservedResources, bool transientIndirectArgs,
    bool keepUsedPsos, bool keepPrecachedPsos,
    bool disableD3D12ResourceLabels, bool parallelStreamingAssets,
    bool parallelVtFeedback, bool adjustTexPoolToBudget);
bool FindGpuPipeline();
void ApplyGpuPipeline(
    bool lumenSortTraceTiles, bool skinCacheParallelDispatch,
    bool distanceFieldMergeUpdateBounds, bool sortGeneratedNaniteInstances,
    bool naniteTileVisBufferClear, bool vsmLightExtentShadowMask,
    bool vsmDynamicHzb, bool cloudExecutionFlowEarlyOut,
    bool hairComputeRasterCulling, bool hairVisibilityTileCompaction,
    int gameThreadSyncType, bool fidelityFxFiAsyncWorkloads);

// Streaming fixes.
bool FindStreamGranularity();
void ApplyStreamGranularity(int regGran, int addPrimGran);

// CPU tick fixes.
bool FindParallelTick();
void ApplyParallelTick(bool asyncDispatch, bool asyncCleanup, bool concurrentQueue);

// Stage 5 deep binary CPU fixes.
bool InstallProjDataCache();
void TickProjDataCache(const Config& cfg);
void ShutdownProjDataCache();

bool InstallTaskStealFast();
void TickTaskStealFast(const Config& cfg);
void ShutdownTaskStealFast();

bool FindWorkerSpin();
void ApplyWorkerSpin(int iterations);

// Engine tweaks (Stage 4).
bool FindEngineTweaks();
void ApplyEngineTweaks(
    bool allowBatchedTicks, int d3d12MaxCommandsPerList,
    bool d3d12OuterOcclusionQuery, bool adaptiveAddToWorld,
    bool wpAsyncStreamingUpdate, bool limitTexturePoolToVram);

// RAM / IoStore & misc tweaks (Stage 6).
bool FindRamIoTweaks();
void ApplyRamIoTweaks(
    int ioCacheMB, int ioBufferMB, int ioDecompWorkers,
    int sceneRtResizeMethod, bool d3d12UpdateTex3DCompute,
    bool slateGlobalInvalidation);

// Subsystem tweaks (Stage 7).
bool FindSubsystemTweaks();
void ApplySubsystemTweaks(const Config& cfg, bool active);

// Batching & I/O tweaks (Stage 8).
bool FindBatchStreamingTweaks();
void ApplyBatchStreamingTweaks(const Config& cfg, bool active);

// v1.1.0 verified tweaks.
bool FindV110Tweaks();
void ApplyV110Tweaks(const Config& cfg, bool active);

// v1.2.0 screening candidates.
bool FindV120Tweaks();
void ApplyV120Tweaks(const Config& cfg, bool active);

// GC fixes.
bool InstallGcPassAfterBusy();
void TickGcPassAfterBusy(const Config& cfg);
void ShutdownGcPassAfterBusy();

// Diagnostics.
bool InstallHitchLedger();
void TickHitchLedger(const Config& cfg);
void ShutdownHitchLedger();

// Transient heap cache retention (DXGI VRAM-budget guarded, lazy install).
bool InstallTransientHeapKeep();
void TickTransientHeapKeep(const Config& cfg);
void ShutdownTransientHeapKeep(bool processTerminating = false);

// DLSS tweaks (opt-in lazy scan).
bool FindDlssTweaks();
void ApplyDlssTweaks(int mode);

#ifdef S2PF_SELFTEST
void GpuSceneParallelUploadResetForTest(int32_t* volatile* slot);
int32_t* volatile* GpuSceneParallelUploadSlotForTest();
void UploadMemoryKeepResetForTest(volatile LONG* minPagesSlot, uint8_t* endFrameSite);
void UploadMemoryKeepAddrsForTest(volatile LONG*& minPagesSlot, uint8_t*& endFrameSite);
void ParallelShadowsResetForTest(int32_t* volatile* slot);
int32_t* volatile* ParallelShadowsSlotForTest();
size_t GpuAsyncComputeFoundCountForTest();
bool GpuAsyncComputeVerifyDynamicForTest(const GameModule& game);
bool GpuAsyncComputeVerifyRestoredForTest();
bool GpuAsyncComputeUnitTest();
size_t GpuCullingFoundCountForTest();
bool GpuCullingVerifyDynamicForTest(const GameModule& game);
bool GpuCullingVerifyRestoredForTest();
bool GpuCullingUnitTest();
size_t GpuVramFoundCountForTest();
bool GpuVramVerifyDynamicForTest(const GameModule& game);
bool GpuVramVerifyRestoredForTest();
bool GpuVramUnitTest();
size_t GpuPipelineFoundCountForTest();
bool GpuPipelineVerifyDynamicForTest(const GameModule& game);
bool GpuPipelineVerifyRestoredForTest();
bool GpuPipelineUnitTest();
size_t EngineTweaksFoundCountForTest();
bool EngineTweaksVerifyDynamicForTest(const GameModule& game);
bool EngineTweaksVerifyRestoredForTest();
bool EngineTweaksUnitTest();
size_t RamIoTweaksFoundCountForTest();
bool RamIoTweaksVerifyDynamicForTest(const GameModule& game);
bool RamIoTweaksVerifyRestoredForTest();
bool RamIoTweaksUnitTest();
size_t SubsystemTweaksFoundCountForTest();
bool SubsystemTweaksVerifyDynamicForTest(const GameModule& game);
bool SubsystemTweaksVerifyRestoredForTest();
bool SubsystemTweaksUnitTest();
size_t BatchStreamingTweaksFoundCountForTest();
bool BatchStreamingTweaksVerifyDynamicForTest(const GameModule& game);
bool BatchStreamingTweaksVerifyRestoredForTest();
bool BatchStreamingTweaksUnitTest();
size_t V110TweaksFoundCountForTest();
void V110TweaksSeedTaskPrioForTest();
bool V110TweaksVerifyDynamicForTest(const GameModule& game);
bool V110TweaksVerifyRestoredForTest();
bool V110TweaksUnitTest();
size_t V120TweaksFoundCountForTest();
void V120TweaksSeedTaskPrioForTest();
bool V120TweaksVerifyDynamicForTest(const GameModule& game);
bool V120TweaksVerifyRestoredForTest();
bool V120TweaksUnitTest();
void ParallelTickResetForTest(
    int32_t* volatile* dispatchSlot, int32_t* volatile* cleanupSlot, int32_t* volatile* concurrentSlot);
void ParallelTickSlotsForTest(
    int32_t* volatile*& dispatchSlot, int32_t* volatile*& cleanupSlot, int32_t* volatile*& concurrentSlot);
void StreamGranularityResetForTest(volatile LONG* regSlot, volatile LONG* addPrimSlot);
void StreamGranularitySlotsForTest(volatile LONG*& regSlot, volatile LONG*& addPrimSlot);
uint8_t* GcPassAfterBusyCallSiteForTest();
void GcPassAfterBusyOffsetsForTest(
    uint32_t& offTime, uint32_t& offFull, uint32_t& offDelay, const volatile float*& intervalPtr);
bool GcPassAfterBusyUnitTest();
uint8_t* HitchLedgerCallSiteForTest();
bool HitchLedgerRecordForTest(uint64_t totalUs, uint64_t worldUs, uint64_t outsideUs, bool loading);
uint8_t* ProjDataCacheCallSiteForTest();
bool ProjDataCacheVerifyDynamicForTest(const GameModule& game);
bool ProjDataCacheUnitTest();
uint8_t* TaskStealFastCallSiteForTest();
bool TaskStealFastVerifyDynamicForTest(const GameModule& game);
bool TaskStealFastUnitTest();
uint8_t* WorkerSpinSiteForTest();
bool HostInfoUnitTest();
bool GpuInfoUnitTest();
void GpuInfoSetForTest(const GpuAdapterInfo& info);
void GpuInfoResetForTest();
bool TransientHeapKeepVerifyDynamicForTest(const GameModule& game);
bool TransientHeapKeepVerifyRestoredForTest();
bool TransientHeapKeepUnitTest();
bool DlssTweaksFoundForTest();
bool DlssTweaksVerifyDynamicForTest(const GameModule& game);
bool DlssTweaksVerifyRestoredForTest();
bool DlssTweaksUnitTest();
#endif

}  // namespace s2pf

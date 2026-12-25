#include "common.h"

namespace s2pf {
namespace {

bool g_fixesInstalled = false;

bool AnySubsysEnabled(const Config& cfg)
{
    return cfg.shadingModelSortBatchedLights || cfg.cloudEmptySpaceSkipping ||
           cfg.cloudDefaultFastClear || cfg.approximateOcclusionQueries ||
           cfg.waterMeshOcclusionCulling || cfg.skipMorphTargetEmptyLODs ||
           cfg.distanceFieldParallelUpdate || cfg.audioParallelSourceProcessing ||
           cfg.gscParticlePoolingForce || cfg.emitterFastPool ||
           cfg.chaosCacheOverlappingLeaves || cfg.chaosSkipEmptyBodySetup ||
           cfg.chaosDisableCulledContacts || cfg.grassMapAsyncFetch ||
           cfg.slateDeferRetainedRender || cfg.slateIgnoreInvisibleWorldWidgets ||
           cfg.frustumCullUseOctree || cfg.asyncRegisterLevelContext ||
           cfg.chaosAsyncInitBody || cfg.gcIncrementalReachability ||
           cfg.asyncEndOfFrameTasks || cfg.d3d12DriverOptimizedPsoCache;
}

int CountSubsysEnabled(const Config& cfg)
{
    return (cfg.shadingModelSortBatchedLights ? 1 : 0) + (cfg.cloudEmptySpaceSkipping ? 1 : 0) +
           (cfg.cloudDefaultFastClear ? 1 : 0) + (cfg.approximateOcclusionQueries ? 1 : 0) +
           (cfg.waterMeshOcclusionCulling ? 1 : 0) + (cfg.skipMorphTargetEmptyLODs ? 1 : 0) +
           (cfg.distanceFieldParallelUpdate ? 1 : 0) + (cfg.audioParallelSourceProcessing ? 1 : 0) +
           (cfg.gscParticlePoolingForce ? 1 : 0) + (cfg.emitterFastPool ? 1 : 0) +
           (cfg.chaosCacheOverlappingLeaves ? 1 : 0) + (cfg.chaosSkipEmptyBodySetup ? 1 : 0) +
           (cfg.chaosDisableCulledContacts ? 1 : 0) + (cfg.grassMapAsyncFetch ? 1 : 0) +
           (cfg.slateDeferRetainedRender ? 1 : 0) + (cfg.slateIgnoreInvisibleWorldWidgets ? 1 : 0) +
           (cfg.frustumCullUseOctree ? 1 : 0) + (cfg.asyncRegisterLevelContext ? 1 : 0) +
           (cfg.chaosAsyncInitBody ? 1 : 0) + (cfg.gcIncrementalReachability ? 1 : 0) +
           (cfg.asyncEndOfFrameTasks ? 1 : 0) + (cfg.d3d12DriverOptimizedPsoCache ? 1 : 0);
}

bool AnyBatchStreamEnabled(const Config& cfg)
{
    const bool ppPreferCompute = ResolveVendorAutoBool(cfg.postProcessingPreferCompute, ActiveGpuInfo());
    return cfg.fxBatchAsync || (cfg.fxBatchAsyncSize > 0 && cfg.fxBatchAsyncSize != 32) ||
           cfg.fxEarlyScheduleAsync ||
           (cfg.niagaraTickBatchSize > 0 && cfg.niagaraTickBatchSize != 4) ||
           (cfg.particleManagerAsyncBatchSize > 0 && cfg.particleManagerAsyncBatchSize != 8) ||
           cfg.frustumCullPrimitivesPerTask > 0 ||
           (cfg.lumenScenePrimitivesPerTask > 0 && cfg.lumenScenePrimitivesPerTask != 128) ||
           (cfg.lumenSceneMeshCardsPerTask > 0 && cfg.lumenSceneMeshCardsPerTask != 128) ||
           ppPreferCompute || cfg.streamingAmortizeCpuToGpuCopy ||
           cfg.shaderLibraryAsyncIoDontCache || cfg.pakCacheNewTrim ||
           cfg.streamingPrestreamingRequests ||
           (cfg.maxPrecacheRequestsInFlight > 0 && cfg.maxPrecacheRequestsInFlight != 2) ||
           cfg.shadowCsmCaching;
}

int CountBatchStreamEnabled(const Config& cfg)
{
    const bool ppPreferCompute = ResolveVendorAutoBool(cfg.postProcessingPreferCompute, ActiveGpuInfo());
    return (cfg.fxBatchAsync ? 1 : 0) +
           ((cfg.fxBatchAsyncSize > 0 && cfg.fxBatchAsyncSize != 32) ? 1 : 0) +
           (cfg.fxEarlyScheduleAsync ? 1 : 0) +
           ((cfg.niagaraTickBatchSize > 0 && cfg.niagaraTickBatchSize != 4) ? 1 : 0) +
           ((cfg.particleManagerAsyncBatchSize > 0 && cfg.particleManagerAsyncBatchSize != 8) ? 1 : 0) +
           (cfg.frustumCullPrimitivesPerTask > 0 ? 1 : 0) +
           ((cfg.lumenScenePrimitivesPerTask > 0 && cfg.lumenScenePrimitivesPerTask != 128) ? 1 : 0) +
           ((cfg.lumenSceneMeshCardsPerTask > 0 && cfg.lumenSceneMeshCardsPerTask != 128) ? 1 : 0) +
           (ppPreferCompute ? 1 : 0) +
           (cfg.streamingAmortizeCpuToGpuCopy ? 1 : 0) +
           (cfg.shaderLibraryAsyncIoDontCache ? 1 : 0) +
           (cfg.pakCacheNewTrim ? 1 : 0) +
           (cfg.streamingPrestreamingRequests ? 1 : 0) +
           ((cfg.maxPrecacheRequestsInFlight > 0 && cfg.maxPrecacheRequestsInFlight != 2) ? 1 : 0) +
           (cfg.shadowCsmCaching ? 1 : 0);
}

bool AnyV110Enabled(const Config& cfg)
{
    return cfg.navQueryPriority || cfg.chaosOptimizedAabb ||
           cfg.halfResDepthFastClear || cfg.wpAsyncStreamingPriority;
}

int CountV110Enabled(const Config& cfg)
{
    return (cfg.navQueryPriority ? 1 : 0) +
           (cfg.chaosOptimizedAabb ? 1 : 0) +
           (cfg.halfResDepthFastClear ? 1 : 0) +
           (cfg.wpAsyncStreamingPriority ? 1 : 0);
}

bool AnyV120Enabled(const Config& cfg)
{
    return cfg.ioDispatcherTaskPriority || cfg.asyncIoCpuWorkPriority ||
           cfg.chaosDeferNarrowPhase || cfg.naniteBinningTechnique ||
           cfg.forceParallelAnimUpdate ||
           (cfg.rhiMinDrawsPerParallelCmdList > 0 && cfg.rhiMinDrawsPerParallelCmdList != 64) ||
           (cfg.d3d12ZeroBufferSizeMB > 0 && cfg.d3d12ZeroBufferSizeMB != 4);
}

int CountV120Enabled(const Config& cfg)
{
    return (cfg.ioDispatcherTaskPriority ? 1 : 0) +
           (cfg.asyncIoCpuWorkPriority ? 1 : 0) +
           (cfg.chaosDeferNarrowPhase ? 1 : 0) +
           (cfg.naniteBinningTechnique ? 1 : 0) +
           (cfg.forceParallelAnimUpdate ? 1 : 0) +
           ((cfg.rhiMinDrawsPerParallelCmdList > 0 && cfg.rhiMinDrawsPerParallelCmdList != 64) ? 1 : 0) +
           ((cfg.d3d12ZeroBufferSizeMB > 0 && cfg.d3d12ZeroBufferSizeMB != 4) ? 1 : 0);
}

}  // namespace

void InstallAllFixes(const GameModule& game, const Config& cfg)
{
    if (!game.base || !game.text.begin) {
        Log("[core] cannot install fixes: invalid game module");
        return;
    }

    if (!cfg.enabled) {
        Log("[core] fixes disabled by Stalker2PerfFix.ini ([General] Enabled=0)");
        return;
    }

    g_fixesInstalled = true;
    Log("[core] installing fixes (%u logical processors)", UsableLogicalProcessors());

    if (cfg.gpuSceneParallelUpload) {
        FindGpuSceneParallelUpload();
        SetGpuSceneParallelUpload(true);
    }

    if (cfg.uploadMemoryKeepFrames > 0 || cfg.uploadFastAllocatorMinPages > 0) {
        FindUploadMemoryKeep();
        ApplyUploadMemoryKeep(cfg.uploadMemoryKeepFrames, cfg.uploadFastAllocatorMinPages);
    }

    if (cfg.parallelNonWholeSceneShadows) {
        FindParallelShadows();
        SetParallelShadows(true);
    }

    if (cfg.downsampledOcclusionQueries || cfg.occlusionCullLights ||
        cfg.instanceOcclusionCull || cfg.frustumSphereTestFirst || cfg.lightCullingWorkloadMode > 0) {
        ApplyGpuCulling(
            cfg.downsampledOcclusionQueries,
            cfg.occlusionCullLights,
            cfg.instanceOcclusionCull,
            cfg.frustumSphereTestFirst,
            cfg.lightCullingWorkloadMode);
    }

    if (cfg.naniteReservedResources || cfg.transientIndirectArgs || cfg.keepUsedPsos ||
        cfg.keepPrecachedPsos || cfg.disableD3D12ResourceLabels ||
        cfg.parallelStreamingAssets || cfg.parallelVtFeedback || cfg.adjustTexturePoolToBudget) {
        ApplyGpuVram(
            cfg.naniteReservedResources,
            cfg.transientIndirectArgs,
            cfg.keepUsedPsos,
            cfg.keepPrecachedPsos,
            cfg.disableD3D12ResourceLabels,
            cfg.parallelStreamingAssets,
            cfg.parallelVtFeedback,
            cfg.adjustTexturePoolToBudget);
    }

    // Never call PollGpuAdapterInfo() inside InstallAllFixes() (runs under DllMain Loader Lock).
    // ActiveGpuInfo().detected is false here so -1 auto resolves safely to stock (0), while explicit 1/2 applies.
    const GpuAdapterInfo& gpu = ActiveGpuInfo();
    const bool skinCachePar = ResolveVendorAutoBool(cfg.skinCacheParallelDispatch, gpu);
    const int gtSyncType = ResolveVendorAutoInt(cfg.gameThreadSyncType, 1, gpu);
    const bool wpAsyncStream = ResolveVendorAutoBool(cfg.wpAsyncStreamingUpdate, gpu);

    if (cfg.lumenSortTraceTiles || skinCachePar ||
        cfg.distanceFieldMergeUpdateBounds || cfg.sortGeneratedNaniteInstances ||
        cfg.naniteTileVisBufferClear || cfg.vsmLightExtentShadowMask ||
        cfg.vsmDynamicHzb || cfg.cloudExecutionFlowEarlyOut ||
        cfg.hairComputeRasterCulling || cfg.hairVisibilityTileCompaction ||
        gtSyncType > 0 || cfg.fidelityFxFiAsyncWorkloads) {
        ApplyGpuPipeline(
            cfg.lumenSortTraceTiles,
            skinCachePar,
            cfg.distanceFieldMergeUpdateBounds,
            cfg.sortGeneratedNaniteInstances,
            cfg.naniteTileVisBufferClear,
            cfg.vsmLightExtentShadowMask,
            cfg.vsmDynamicHzb,
            cfg.cloudExecutionFlowEarlyOut,
            cfg.hairComputeRasterCulling,
            cfg.hairVisibilityTileCompaction,
            gtSyncType,
            cfg.fidelityFxFiAsyncWorkloads);
    }

    if (cfg.allowBatchedTicks || cfg.d3d12MaxCommandsPerList > 0 ||
        cfg.d3d12OuterOcclusionQuery || cfg.adaptiveAddToWorld ||
        wpAsyncStream || cfg.limitTexturePoolToVram) {
        ApplyEngineTweaks(
            cfg.allowBatchedTicks,
            cfg.d3d12MaxCommandsPerList,
            cfg.d3d12OuterOcclusionQuery,
            cfg.adaptiveAddToWorld,
            wpAsyncStream,
            cfg.limitTexturePoolToVram);
    }

    if (cfg.ioDispatcherCacheSizeMB != 0 || cfg.ioDispatcherBufferMemoryMB != 0 ||
        cfg.ioDispatcherDecompWorkers > 0 || cfg.sceneRenderTargetResizeMethod > 0 ||
        cfg.d3d12UpdateTex3DCompute || cfg.slateGlobalInvalidation) {
        ApplyRamIoTweaks(
            cfg.ioDispatcherCacheSizeMB,
            cfg.ioDispatcherBufferMemoryMB,
            cfg.ioDispatcherDecompWorkers,
            cfg.sceneRenderTargetResizeMethod,
            cfg.d3d12UpdateTex3DCompute,
            cfg.slateGlobalInvalidation);
    }

    if (AnySubsysEnabled(cfg)) {
        ApplySubsystemTweaks(cfg, true);
    }

    if (AnyBatchStreamEnabled(cfg)) {
        ApplyBatchStreamingTweaks(cfg, true);
    }

    if (AnyV110Enabled(cfg)) {
        ApplyV110Tweaks(cfg, true);
    }

    if (AnyV120Enabled(cfg)) {
        ApplyV120Tweaks(cfg, true);
    }

    if (cfg.gpuAsyncCompute || cfg.customDepthFastClear || cfg.hzbOcclusion) {
        ApplyGpuAsyncCompute(cfg.gpuAsyncCompute, cfg.customDepthFastClear, cfg.hzbOcclusion);
    }

    if (cfg.streamRegisterGranularity > 0 || cfg.streamAddPrimitiveGranularity > 0) {
        FindStreamGranularity();
        ApplyStreamGranularity(cfg.streamRegisterGranularity, cfg.streamAddPrimitiveGranularity);
    }

    if (cfg.asyncTickDispatch || cfg.asyncTickCleanup || cfg.concurrentTickQueue) {
        FindParallelTick();
        ApplyParallelTick(cfg.asyncTickDispatch, cfg.asyncTickCleanup, cfg.concurrentTickQueue);
    }

    if (cfg.projDataCache) {
        InstallProjDataCache();
    }
    TickProjDataCache(cfg);

    if (cfg.taskStealFastEmpty) {
        InstallTaskStealFast();
    }
    TickTaskStealFast(cfg);

    if (cfg.workerSpinIterations > 0 && cfg.workerSpinIterations < 53) {
        FindWorkerSpin();
        ApplyWorkerSpin(cfg.workerSpinIterations);
    }

    if (cfg.gcDeferMaxSeconds > 0) {
        InstallGcPassAfterBusy();
    }
    TickGcPassAfterBusy(cfg);

    if (cfg.hitchLedger) {
        InstallHitchLedger();
    }
    TickHitchLedger(cfg);

    if (cfg.transientHeapKeepMB != 0) {
        InstallTransientHeapKeep();
    }
    // Defer TickTransientHeapKeep() until ConfigMonitorProc runs outside DllMain Loader Lock.

    if (cfg.dlssAutoExposure != 0) {
        ApplyDlssTweaks(cfg.dlssAutoExposure);
    }
}

void TickAllFixes(const Config& cfg)
{
    const bool active = cfg.enabled;
    if (active) {
        PollGpuAdapterInfo();
    }
    const GpuAdapterInfo& gpu = ActiveGpuInfo();
    const bool skinCachePar = active && ResolveVendorAutoBool(cfg.skinCacheParallelDispatch, gpu);
    const int gtSyncType = active ? ResolveVendorAutoInt(cfg.gameThreadSyncType, 1, gpu) : 0;
    const bool wpAsyncStream = active && ResolveVendorAutoBool(cfg.wpAsyncStreamingUpdate, gpu);

    SetGpuSceneParallelUpload(active && cfg.gpuSceneParallelUpload);
    ApplyUploadMemoryKeep(
        active ? cfg.uploadMemoryKeepFrames : 0,
        active ? cfg.uploadFastAllocatorMinPages : 0);
    SetParallelShadows(active && cfg.parallelNonWholeSceneShadows);
    ApplyGpuCulling(
        active && cfg.downsampledOcclusionQueries,
        active && cfg.occlusionCullLights,
        active && cfg.instanceOcclusionCull,
        active && cfg.frustumSphereTestFirst,
        active ? cfg.lightCullingWorkloadMode : 0);
    ApplyGpuVram(
        active && cfg.naniteReservedResources,
        active && cfg.transientIndirectArgs,
        active && cfg.keepUsedPsos,
        active && cfg.keepPrecachedPsos,
        active && cfg.disableD3D12ResourceLabels,
        active && cfg.parallelStreamingAssets,
        active && cfg.parallelVtFeedback,
        active && cfg.adjustTexturePoolToBudget);
    ApplyGpuPipeline(
        active && cfg.lumenSortTraceTiles,
        skinCachePar,
        active && cfg.distanceFieldMergeUpdateBounds,
        active && cfg.sortGeneratedNaniteInstances,
        active && cfg.naniteTileVisBufferClear,
        active && cfg.vsmLightExtentShadowMask,
        active && cfg.vsmDynamicHzb,
        active && cfg.cloudExecutionFlowEarlyOut,
        active && cfg.hairComputeRasterCulling,
        active && cfg.hairVisibilityTileCompaction,
        gtSyncType,
        active && cfg.fidelityFxFiAsyncWorkloads);
    ApplyEngineTweaks(
        active && cfg.allowBatchedTicks,
        active ? cfg.d3d12MaxCommandsPerList : 0,
        active && cfg.d3d12OuterOcclusionQuery,
        active && cfg.adaptiveAddToWorld,
        wpAsyncStream,
        active && cfg.limitTexturePoolToVram);
    ApplyRamIoTweaks(
        active ? cfg.ioDispatcherCacheSizeMB : 0,
        active ? cfg.ioDispatcherBufferMemoryMB : 0,
        active ? cfg.ioDispatcherDecompWorkers : 0,
        active ? cfg.sceneRenderTargetResizeMethod : 0,
        active && cfg.d3d12UpdateTex3DCompute,
        active && cfg.slateGlobalInvalidation);
    ApplySubsystemTweaks(cfg, active);
    ApplyBatchStreamingTweaks(cfg, active);
    ApplyV110Tweaks(cfg, active);
    ApplyV120Tweaks(cfg, active);
    ApplyGpuAsyncCompute(
        active && cfg.gpuAsyncCompute,
        active && cfg.customDepthFastClear,
        active && cfg.hzbOcclusion);
    ApplyStreamGranularity(
        active ? cfg.streamRegisterGranularity : 0,
        active ? cfg.streamAddPrimitiveGranularity : 0);
    ApplyParallelTick(
        active && cfg.asyncTickDispatch,
        active && cfg.asyncTickCleanup,
        active && cfg.concurrentTickQueue);
    if (active && cfg.projDataCache) {
        InstallProjDataCache();
    }
    TickProjDataCache(cfg);
    if (active && cfg.taskStealFastEmpty) {
        InstallTaskStealFast();
    }
    TickTaskStealFast(cfg);
    if (active && cfg.workerSpinIterations > 0 && cfg.workerSpinIterations < 53) {
        FindWorkerSpin();
    }
    ApplyWorkerSpin(active ? cfg.workerSpinIterations : 0);
    if (active && cfg.gcDeferMaxSeconds > 0) {
        InstallGcPassAfterBusy();
    }
    TickGcPassAfterBusy(cfg);
    if (active && cfg.hitchLedger) {
        InstallHitchLedger();
    }
    TickHitchLedger(cfg);
    if (active && cfg.transientHeapKeepMB != 0) {
        InstallTransientHeapKeep();
    }
    TickTransientHeapKeep(cfg);
    ApplyDlssTweaks(active ? cfg.dlssAutoExposure : 0);
}

void OnConfigReloaded(const Config& cfg)
{
    LogDebug("[core] config reloaded: Enabled=%d LogLevel=%d GpuSceneParallelUpload=%d UploadKeep=%d/%d ParShadows=%d GpuCull=%d/%d/%d/%d/%d GpuVram=%d/%d/%d/%d/%d/%d/%d/%d GpuPipe=%d/%d/%d/%d/%d/%d/%d/%d/%d/%d/%d/%d EngineTw=%d/%d/%d/%d/%d/%d RamIo=%d/%d/%d/%d/%d/%d Subsys=%d/22 BatchIo=%d/15 V110=%d/4 V120=%d/7 GpuAsync=%d/%d/%d StreamReg=%d StreamAddPrim=%d AsyncTick=%d/%d/%d Stage5=%d/%d/%d TransientKeep=%d DlssAE=%d GcDefer=%ds HitchLedger=%d",
             cfg.enabled ? 1 : 0, cfg.logLevel, cfg.gpuSceneParallelUpload ? 1 : 0,
             cfg.uploadMemoryKeepFrames, cfg.uploadFastAllocatorMinPages,
             cfg.parallelNonWholeSceneShadows ? 1 : 0,
             cfg.downsampledOcclusionQueries ? 1 : 0, cfg.occlusionCullLights ? 1 : 0,
             cfg.instanceOcclusionCull ? 1 : 0, cfg.frustumSphereTestFirst ? 1 : 0,
             cfg.lightCullingWorkloadMode,
             cfg.naniteReservedResources ? 1 : 0, cfg.transientIndirectArgs ? 1 : 0,
             cfg.keepUsedPsos ? 1 : 0, cfg.keepPrecachedPsos ? 1 : 0,
             cfg.disableD3D12ResourceLabels ? 1 : 0, cfg.parallelStreamingAssets ? 1 : 0,
             cfg.parallelVtFeedback ? 1 : 0, cfg.adjustTexturePoolToBudget ? 1 : 0,
             cfg.lumenSortTraceTiles ? 1 : 0, cfg.skinCacheParallelDispatch,
             cfg.distanceFieldMergeUpdateBounds ? 1 : 0, cfg.sortGeneratedNaniteInstances ? 1 : 0,
             cfg.naniteTileVisBufferClear ? 1 : 0, cfg.vsmLightExtentShadowMask ? 1 : 0,
             cfg.vsmDynamicHzb ? 1 : 0, cfg.cloudExecutionFlowEarlyOut ? 1 : 0,
             cfg.hairComputeRasterCulling ? 1 : 0, cfg.hairVisibilityTileCompaction ? 1 : 0,
             cfg.gameThreadSyncType, cfg.fidelityFxFiAsyncWorkloads ? 1 : 0,
             cfg.allowBatchedTicks ? 1 : 0, cfg.d3d12MaxCommandsPerList,
             cfg.d3d12OuterOcclusionQuery ? 1 : 0, cfg.adaptiveAddToWorld ? 1 : 0,
             cfg.wpAsyncStreamingUpdate, cfg.limitTexturePoolToVram ? 1 : 0,
             cfg.ioDispatcherCacheSizeMB, cfg.ioDispatcherBufferMemoryMB, cfg.ioDispatcherDecompWorkers,
             cfg.sceneRenderTargetResizeMethod, cfg.d3d12UpdateTex3DCompute ? 1 : 0, cfg.slateGlobalInvalidation ? 1 : 0,
             CountSubsysEnabled(cfg),
             CountBatchStreamEnabled(cfg),
             CountV110Enabled(cfg),
             CountV120Enabled(cfg),
             cfg.gpuAsyncCompute ? 1 : 0, cfg.customDepthFastClear ? 1 : 0, cfg.hzbOcclusion ? 1 : 0,
             cfg.streamRegisterGranularity, cfg.streamAddPrimitiveGranularity,
             cfg.asyncTickDispatch ? 1 : 0, cfg.asyncTickCleanup ? 1 : 0, cfg.concurrentTickQueue ? 1 : 0,
             cfg.projDataCache ? 1 : 0, cfg.taskStealFastEmpty ? 1 : 0, cfg.workerSpinIterations,
             cfg.transientHeapKeepMB, cfg.dlssAutoExposure,
             cfg.gcDeferMaxSeconds, cfg.hitchLedger ? 1 : 0);
    if (cfg.enabled && !g_fixesInstalled) {
        InstallAllFixes(Game(), cfg);
        return;
    }
    TickAllFixes(cfg);
}

void ShutdownAllFixes(bool processTerminating)
{
    SetGpuSceneParallelUpload(false);
    ApplyUploadMemoryKeep(0, 0);
    SetParallelShadows(false);
    ApplyGpuCulling(false, false, false, false, 0);
    ApplyGpuVram(false, false, false, false, false, false, false, false);
    ApplyGpuPipeline(false, false, false, false, false, false, false, false, false, false, 0, false);
    ApplyGpuAsyncCompute(false, false, false);
    ApplyEngineTweaks(false, 0, false, false, false, false);
    ApplyRamIoTweaks(0, 0, 0, 0, false, false);
    ApplySubsystemTweaks(ActiveConfig(), false);
    ApplyBatchStreamingTweaks(ActiveConfig(), false);
    ApplyV110Tweaks(ActiveConfig(), false);
    ApplyV120Tweaks(ActiveConfig(), false);
    ApplyStreamGranularity(0, 0);
    ApplyParallelTick(false, false, false);
    ShutdownProjDataCache();
    ShutdownTaskStealFast();
    ApplyWorkerSpin(0);
    ShutdownGcPassAfterBusy();
    ShutdownHitchLedger();
    ShutdownTransientHeapKeep(processTerminating);
    ShutdownGpuInfo(processTerminating);
    ApplyDlssTweaks(0);
    if (g_fixesInstalled) {
        g_fixesInstalled = false;
        Log("[core] fixes shut down cleanly");
    }
}

}  // namespace s2pf

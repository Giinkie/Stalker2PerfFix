#include "common.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

int g_total = 0;
int g_failed = 0;

void Check(const char* name, bool ok, const char* detail = nullptr)
{
    ++g_total;
    if (ok) {
        std::printf("PASS %s\n", name);
    } else {
        ++g_failed;
        std::printf("FAIL %s%s%s\n", name, detail ? ": " : "", detail ? detail : "");
    }
}

uint8_t* MapPeFile(const wchar_t* path, size_t& mappedSize)
{
    mappedSize = 0;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return nullptr;

    LARGE_INTEGER fileSize{};
    if (!GetFileSizeEx(h, &fileSize) || fileSize.QuadPart < static_cast<LONGLONG>(sizeof(IMAGE_DOS_HEADER))) {
        CloseHandle(h);
        return nullptr;
    }

    std::vector<uint8_t> raw(static_cast<size_t>(fileSize.QuadPart));
    size_t offset = 0;
    while (offset < raw.size()) {
        const DWORD chunk = static_cast<DWORD>((std::min<size_t>)(raw.size() - offset, 64u * 1024u * 1024u));
        DWORD readBytes = 0;
        if (!ReadFile(h, raw.data() + offset, chunk, &readBytes, nullptr) || readBytes == 0) {
            CloseHandle(h);
            return nullptr;
        }
        offset += readBytes;
    }
    CloseHandle(h);

    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(raw.data());
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
    if (static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS64) > raw.size()) return nullptr;

    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(raw.data() + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64) return nullptr;

    mappedSize = nt->OptionalHeader.SizeOfImage;
    auto* image = static_cast<uint8_t*>(VirtualAlloc(nullptr, mappedSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!image) return nullptr;

    const size_t hdrCopy = (std::min<size_t>)(nt->OptionalHeader.SizeOfHeaders, raw.size());
    std::memcpy(image, raw.data(), hdrCopy);

    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        if (sec->SizeOfRawData == 0) continue;
        if (sec->PointerToRawData >= raw.size() || sec->VirtualAddress >= mappedSize) continue;
        const size_t copyLen = (std::min<size_t>)(
            sec->SizeOfRawData,
            (std::min<size_t>)(raw.size() - sec->PointerToRawData, mappedSize - sec->VirtualAddress));
        std::memcpy(image + sec->VirtualAddress, raw.data() + sec->PointerToRawData, copyLen);
    }

    return image;
}

bool ReadPeFileAtRva(const wchar_t* path, uint32_t rva, void* out, size_t len)
{
    if (!path || !out || len == 0) return false;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;

    auto closeAndFail = [&]() {
        CloseHandle(h);
        return false;
    };

    IMAGE_DOS_HEADER dos{};
    DWORD readBytes = 0;
    if (!ReadFile(h, &dos, sizeof(dos), &readBytes, nullptr) || readBytes != sizeof(dos) ||
        dos.e_magic != IMAGE_DOS_SIGNATURE) {
        return closeAndFail();
    }

    LARGE_INTEGER pos{};
    pos.QuadPart = dos.e_lfanew;
    IMAGE_NT_HEADERS64 nt{};
    if (!SetFilePointerEx(h, pos, nullptr, FILE_BEGIN) ||
        !ReadFile(h, &nt, sizeof(nt), &readBytes, nullptr) || readBytes != sizeof(nt) ||
        nt.Signature != IMAGE_NT_SIGNATURE || nt.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64) {
        return closeAndFail();
    }

    pos.QuadPart = static_cast<LONGLONG>(dos.e_lfanew) + FIELD_OFFSET(IMAGE_NT_HEADERS64, OptionalHeader) +
                   nt.FileHeader.SizeOfOptionalHeader;
    if (!SetFilePointerEx(h, pos, nullptr, FILE_BEGIN)) return closeAndFail();

    for (unsigned i = 0; i < nt.FileHeader.NumberOfSections; ++i) {
        IMAGE_SECTION_HEADER sec{};
        if (!ReadFile(h, &sec, sizeof(sec), &readBytes, nullptr) || readBytes != sizeof(sec)) {
            return closeAndFail();
        }
        const uint32_t span = sec.SizeOfRawData;
        if (rva >= sec.VirtualAddress && rva - sec.VirtualAddress + len <= span) {
            pos.QuadPart = static_cast<LONGLONG>(sec.PointerToRawData) + (rva - sec.VirtualAddress);
            const bool ok = SetFilePointerEx(h, pos, nullptr, FILE_BEGIN) &&
                            ReadFile(h, out, static_cast<DWORD>(len), &readBytes, nullptr) &&
                            readBytes == len;
            CloseHandle(h);
            return ok;
        }
    }

    return closeAndFail();
}

std::wstring Utf8ToWide(const char* s)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w.data(), n);
    return w;
}

bool LoadConfigFromText(const char* iniText, s2pf::Config& out)
{
    wchar_t tmpDir[MAX_PATH] = {};
    wchar_t tmpFile[MAX_PATH] = {};
    if (!GetTempPathW(MAX_PATH, tmpDir)) return false;
    if (!GetTempFileNameW(tmpDir, L"s2p", 0, tmpFile)) return false;

    HANDLE h = CreateFileW(tmpFile, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        DeleteFileW(tmpFile);
        return false;
    }
    DWORD written = 0;
    WriteFile(h, iniText, static_cast<DWORD>(std::strlen(iniText)), &written, nullptr);
    CloseHandle(h);

    const bool loaded = s2pf::LoadConfig(tmpFile, out);
    DeleteFileW(tmpFile);
    return loaded;
}

bool TestConfigParse()
{
    // 1. Verify v1.2.0 default Config values.
    const s2pf::Config def{};
    if (!def.ioDispatcherTaskPriority || !def.naniteBinningTechnique ||
        def.asyncIoCpuWorkPriority || def.chaosDeferNarrowPhase ||
        def.forceParallelAnimUpdate || def.rhiMinDrawsPerParallelCmdList != 0 ||
        def.d3d12ZeroBufferSizeMB != 0 ||
        def.skinCacheParallelDispatch != -1 || def.gameThreadSyncType != -1 ||
        def.wpAsyncStreamingUpdate != -1 || def.postProcessingPreferCompute != -1 ||
        def.transientHeapKeepMB != 0 || def.dlssAutoExposure != 0) {
        return false;
    }

    // 2. Legacy sections backward compatibility (all keys in their original sections).
    const char* legacyIni =
        "; comment\r\n"
        "[General]\r\n"
        "Enabled=0 ; disabled\r\n"
        "LogLevel=2\r\n"
        "[Render]\r\n"
        "GpuSceneParallelUpload=0\r\n"
        "UploadMemoryKeepFrames=300\r\n"
        "UploadFastAllocatorMinPages=16\r\n"
        "ParallelNonWholeSceneShadows=0\r\n"
        "[GPU]\r\n"
        "DownsampledOcclusionQueries=0\r\n"
        "OcclusionCullLights=0\r\n"
        "InstanceOcclusionCull=0\r\n"
        "FrustumSphereTestFirst=0\r\n"
        "LightCullingWorkloadMode=2\r\n"
        "GpuAsyncCompute=1\r\n"
        "CustomDepthFastClear=0\r\n"
        "HzbOcclusion=1\r\n"
        "[VRAM]\r\n"
        "NaniteReservedResources=0\r\n"
        "TransientIndirectArgs=0\r\n"
        "KeepUsedPSOsInCache=1\r\n"
        "KeepPrecachedPSOsInCache=1\r\n"
        "DisableD3D12ResourceLabels=0\r\n"
        "ParallelStreamingAssets=0\r\n"
        "ParallelVtFeedback=0\r\n"
        "AdjustTexturePoolToBudget=1\r\n"
        "TransientHeapKeepMB=256\r\n"
        "[Pipeline]\r\n"
        "LumenSortTraceTiles=1\r\n"
        "SkinCacheParallelDispatch=0\r\n"
        "DistanceFieldMergeUpdateBounds=0\r\n"
        "SortGeneratedNaniteInstances=1\r\n"
        "NaniteTileVisBufferClear=1\r\n"
        "VsmLightExtentShadowMask=0\r\n"
        "VsmDynamicHzb=1\r\n"
        "CloudExecutionFlowEarlyOut=0\r\n"
        "HairComputeRasterCulling=0\r\n"
        "HairVisibilityTileCompaction=0\r\n"
        "GameThreadSyncType=2\r\n"
        "FidelityFxFiAsyncWorkloads=1\r\n"
        "DlssAutoExposure=1\r\n"
        "[Engine]\r\n"
        "AllowBatchedTicks=0\r\n"
        "D3D12MaxCommandsPerList=15000\r\n"
        "D3D12OuterOcclusionQuery=0\r\n"
        "AdaptiveAddToWorld=1\r\n"
        "WpAsyncStreamingUpdate=0\r\n"
        "LimitTexturePoolToVram=1\r\n"
        "[CPU]\r\n"
        "AsyncTickDispatch=0\r\n"
        "AsyncTickCleanup=0\r\n"
        "ConcurrentTickQueue=1\r\n"
        "ProjDataCache=1\r\n"
        "TaskStealFastEmpty=1\r\n"
        "WorkerSpinIterations=16\r\n"
        "[Streaming]\r\n"
        "StreamRegisterGranularity=3\r\n"
        "StreamAddPrimitiveGranularity=45\r\n"
        "[Memory]\r\n"
        "IoDispatcherCacheSizeMB=128\r\n"
        "IoDispatcherBufferMemoryMB=32\r\n"
        "IoDispatcherDecompWorkers=6\r\n"
        "SceneRenderTargetResizeMethod=1\r\n"
        "D3D12UpdateTex3DCompute=0\r\n"
        "SlateGlobalInvalidation=1\r\n"
        "[Subsystems]\r\n"
        "ShadingModelSortBatchedLights=0\r\n"
        "CloudEmptySpaceSkipping=0\r\n"
        "CloudDefaultFastClear=0\r\n"
        "ApproximateOcclusionQueries=0\r\n"
        "WaterMeshOcclusionCulling=0\r\n"
        "SkipMorphTargetEmptyLODs=0\r\n"
        "DistanceFieldParallelUpdate=0\r\n"
        "AudioParallelSourceProcessing=0\r\n"
        "GscParticlePoolingForce=0\r\n"
        "EmitterFastPool=0\r\n"
        "ChaosCacheOverlappingLeaves=0\r\n"
        "ChaosSkipEmptyBodySetup=0\r\n"
        "ChaosDisableCulledContacts=0\r\n"
        "GrassMapAsyncFetch=0\r\n"
        "SlateDeferRetainedRender=0\r\n"
        "SlateIgnoreInvisibleWorldWidgets=0\r\n"
        "FrustumCullUseOctree=1\r\n"
        "AsyncRegisterLevelContext=1\r\n"
        "ChaosAsyncInitBody=1\r\n"
        "GcIncrementalReachability=1\r\n"
        "AsyncEndOfFrameTasks=1\r\n"
        "D3D12DriverOptimizedPsoCache=1\r\n"
        "[BatchStream]\r\n"
        "FxBatchAsync=0\r\n"
        "FxBatchAsyncSize=48\r\n"
        "FxEarlyScheduleAsync=0\r\n"
        "NiagaraTickBatchSize=8\r\n"
        "ParticleManagerAsyncBatchSize=12\r\n"
        "FrustumCullPrimitivesPerTask=4096\r\n"
        "LumenScenePrimitivesPerTask=192\r\n"
        "LumenSceneMeshCardsPerTask=192\r\n"
        "PostProcessingPreferCompute=0\r\n"
        "StreamingAmortizeCpuToGpuCopy=0\r\n"
        "ShaderLibraryAsyncIoDontCache=0\r\n"
        "PakCacheNewTrim=0\r\n"
        "StreamingPrestreamingRequests=0\r\n"
        "MaxPrecacheRequestsInFlight=4\r\n"
        "ShadowCsmCaching=1\r\n"
        "[V110]\r\n"
        "NavQueryPriority=0\r\n"
        "ChaosOptimizedAabb=0\r\n"
        "HalfResDepthFastClear=0\r\n"
        "WpAsyncStreamingPriority=0\r\n"
        "[V120]\r\n"
        "IoDispatcherTaskPriority=0\r\n"
        "AsyncIoCpuWorkPriority=1\r\n"
        "ChaosDeferNarrowPhase=1\r\n"
        "NaniteBinningTechnique=0\r\n"
        "ForceParallelAnimUpdate=1\r\n"
        "RhiMinDrawsPerParallelCmdList=32\r\n"
        "D3D12ZeroBufferSizeMB=16\r\n"
        "[GC]\r\n"
        "GcDeferMaxSeconds=20\r\n"
        "[Diagnostics]\r\n"
        "HitchLedger=0\r\n"
        "HitchLedgerMs=75\r\n";

    s2pf::Config cfg{};
    const bool legacyOk = LoadConfigFromText(legacyIni, cfg) &&
                          !cfg.enabled && cfg.logLevel == 2 && !cfg.gpuSceneParallelUpload &&
                          cfg.uploadMemoryKeepFrames == 300 && cfg.uploadFastAllocatorMinPages == 16 &&
                          !cfg.parallelNonWholeSceneShadows && !cfg.downsampledOcclusionQueries &&
                          !cfg.occlusionCullLights && !cfg.instanceOcclusionCull && !cfg.frustumSphereTestFirst &&
                          cfg.lightCullingWorkloadMode == 2 && cfg.gpuAsyncCompute &&
                          !cfg.customDepthFastClear && cfg.hzbOcclusion &&
                          !cfg.naniteReservedResources && !cfg.transientIndirectArgs &&
                          cfg.keepUsedPsos && cfg.keepPrecachedPsos && !cfg.disableD3D12ResourceLabels &&
                          !cfg.parallelStreamingAssets && !cfg.parallelVtFeedback && cfg.adjustTexturePoolToBudget &&
                          cfg.transientHeapKeepMB == 256 &&
                          cfg.lumenSortTraceTiles && cfg.skinCacheParallelDispatch == 0 &&
                          !cfg.distanceFieldMergeUpdateBounds && cfg.sortGeneratedNaniteInstances &&
                          cfg.naniteTileVisBufferClear && !cfg.vsmLightExtentShadowMask &&
                          cfg.vsmDynamicHzb && !cfg.cloudExecutionFlowEarlyOut &&
                          !cfg.hairComputeRasterCulling && !cfg.hairVisibilityTileCompaction &&
                          cfg.gameThreadSyncType == 2 && cfg.fidelityFxFiAsyncWorkloads &&
                          cfg.dlssAutoExposure == 1 &&
                          !cfg.allowBatchedTicks && cfg.d3d12MaxCommandsPerList == 15000 &&
                          !cfg.d3d12OuterOcclusionQuery && cfg.adaptiveAddToWorld &&
                          cfg.wpAsyncStreamingUpdate == 0 && cfg.limitTexturePoolToVram &&
                          !cfg.asyncTickDispatch &&
                          !cfg.asyncTickCleanup && cfg.concurrentTickQueue &&
                          cfg.projDataCache && cfg.taskStealFastEmpty && cfg.workerSpinIterations == 16 &&
                          cfg.streamRegisterGranularity == 3 && cfg.streamAddPrimitiveGranularity == 45 &&
                          cfg.ioDispatcherCacheSizeMB == 128 && cfg.ioDispatcherBufferMemoryMB == 32 &&
                          cfg.ioDispatcherDecompWorkers == 6 && cfg.sceneRenderTargetResizeMethod == 1 &&
                          !cfg.d3d12UpdateTex3DCompute && cfg.slateGlobalInvalidation &&
                          !cfg.shadingModelSortBatchedLights && !cfg.cloudEmptySpaceSkipping &&
                          !cfg.cloudDefaultFastClear && !cfg.approximateOcclusionQueries &&
                          !cfg.waterMeshOcclusionCulling && !cfg.skipMorphTargetEmptyLODs &&
                          !cfg.distanceFieldParallelUpdate && !cfg.audioParallelSourceProcessing &&
                          !cfg.gscParticlePoolingForce && !cfg.emitterFastPool &&
                          !cfg.chaosCacheOverlappingLeaves && !cfg.chaosSkipEmptyBodySetup &&
                          !cfg.chaosDisableCulledContacts && !cfg.grassMapAsyncFetch &&
                          !cfg.slateDeferRetainedRender && !cfg.slateIgnoreInvisibleWorldWidgets &&
                          cfg.frustumCullUseOctree && cfg.asyncRegisterLevelContext &&
                          cfg.chaosAsyncInitBody && cfg.gcIncrementalReachability &&
                          cfg.asyncEndOfFrameTasks && cfg.d3d12DriverOptimizedPsoCache &&
                          !cfg.fxBatchAsync && cfg.fxBatchAsyncSize == 48 && !cfg.fxEarlyScheduleAsync &&
                          cfg.niagaraTickBatchSize == 8 && cfg.particleManagerAsyncBatchSize == 12 &&
                          cfg.frustumCullPrimitivesPerTask == 4096 && cfg.lumenScenePrimitivesPerTask == 192 &&
                          cfg.lumenSceneMeshCardsPerTask == 192 && cfg.postProcessingPreferCompute == 0 &&
                          !cfg.streamingAmortizeCpuToGpuCopy && !cfg.shaderLibraryAsyncIoDontCache &&
                          !cfg.pakCacheNewTrim && !cfg.streamingPrestreamingRequests &&
                          cfg.maxPrecacheRequestsInFlight == 4 && cfg.shadowCsmCaching &&
                          !cfg.navQueryPriority && !cfg.chaosOptimizedAabb &&
                          !cfg.halfResDepthFastClear && !cfg.wpAsyncStreamingPriority &&
                          !cfg.ioDispatcherTaskPriority && cfg.asyncIoCpuWorkPriority &&
                          cfg.chaosDeferNarrowPhase && !cfg.naniteBinningTechnique &&
                          cfg.forceParallelAnimUpdate &&
                          cfg.rhiMinDrawsPerParallelCmdList == 32 && cfg.d3d12ZeroBufferSizeMB == 16 &&
                          cfg.gcDeferMaxSeconds == 20 && !cfg.hitchLedger && cfg.hitchLedgerMs == 75;
    if (!legacyOk) return false;

    // 3. New [Optional] top section parsing with explicit 0/1/2 values.
    const char* optionalIni =
        "[General]\r\n"
        "Enabled=1\r\n"
        "[Optional]\r\n"
        "GameThreadSyncType=2\r\n"
        "SkinCacheParallelDispatch=1\r\n"
        "WpAsyncStreamingUpdate=0\r\n"
        "PostProcessingPreferCompute=1\r\n"
        "ProjDataCache=1\r\n"
        "AdjustTexturePoolToBudget=1\r\n"
        "LimitTexturePoolToVram=1\r\n"
        "TransientHeapKeepMB=256\r\n"
        "DlssAutoExposure=2\r\n"
        "HitchLedger=0\r\n"
        "HitchLedgerMs=85\r\n";

    s2pf::Config optCfg{};
    const bool optOk = LoadConfigFromText(optionalIni, optCfg) &&
                       optCfg.enabled &&
                       optCfg.gameThreadSyncType == 2 &&
                       optCfg.skinCacheParallelDispatch == 1 &&
                       optCfg.wpAsyncStreamingUpdate == 0 &&
                       optCfg.postProcessingPreferCompute == 1 &&
                       optCfg.projDataCache &&
                       optCfg.adjustTexturePoolToBudget &&
                       optCfg.limitTexturePoolToVram &&
                       optCfg.transientHeapKeepMB == 256 &&
                       optCfg.dlssAutoExposure == 2 &&
                       !optCfg.hitchLedger &&
                       optCfg.hitchLedgerMs == 85;
    if (!optOk) return false;

    // 4. "auto" and "-1" tri-state/vendor-int parsing overriding prior explicit values.
    const char* autoIni =
        "[Pipeline]\r\n"
        "GameThreadSyncType=1\r\n"
        "SkinCacheParallelDispatch=1\r\n"
        "[Engine]\r\n"
        "WpAsyncStreamingUpdate=1\r\n"
        "[BatchStream]\r\n"
        "PostProcessingPreferCompute=1\r\n"
        "[Optional]\r\n"
        "GameThreadSyncType=auto\r\n"
        "SkinCacheParallelDispatch=-1\r\n"
        "WpAsyncStreamingUpdate=auto\r\n"
        "PostProcessingPreferCompute=-1\r\n"
        "TransientHeapKeepMB=-1\r\n";

    s2pf::Config autoCfg{};
    return LoadConfigFromText(autoIni, autoCfg) &&
           autoCfg.gameThreadSyncType == -1 &&
           autoCfg.skinCacheParallelDispatch == -1 &&
           autoCfg.wpAsyncStreamingUpdate == -1 &&
           autoCfg.postProcessingPreferCompute == -1 &&
           autoCfg.transientHeapKeepMB == -1;
}

bool TestParallelTickAndShadowsStateMachine()
{
    int32_t shVals[2] = {0, 0};
    int32_t dVals[2] = {0, 0};
    int32_t cVals[2] = {0, 0};
    int32_t qVals[2] = {0, 0};
    int32_t* volatile shSlot = shVals;
    int32_t* volatile dSlot = dVals;
    int32_t* volatile cSlot = cVals;
    int32_t* volatile qSlot = qVals;

    s2pf::ParallelShadowsResetForTest(&shSlot);
    s2pf::ParallelTickResetForTest(&dSlot, &cSlot, &qSlot);

    s2pf::SetParallelShadows(true);
    s2pf::ApplyParallelTick(true, true, false);
    if (shVals[0] != 1 || shVals[1] != 1 || dVals[0] != 1 || cVals[0] != 1 || qVals[0] != 0) return false;

    // External override must yield until toggled off and back on.
    dVals[0] = 0;
    dVals[1] = 0;
    s2pf::ApplyParallelTick(true, true, true);
    if (dVals[0] != 0 || qVals[0] != 1 || qVals[1] != 1) return false;

    s2pf::SetParallelShadows(false);
    s2pf::ApplyParallelTick(false, false, false);
    if (shVals[0] != 0 || dVals[0] != 0 || cVals[0] != 0 || qVals[0] != 0) return false;

    s2pf::ParallelShadowsResetForTest(nullptr);
    s2pf::ParallelTickResetForTest(nullptr, nullptr, nullptr);
    return true;
}

bool TestUploadMemoryKeepStateMachine()
{
    volatile LONG minPages = 5;
    uint8_t synEf[92]{};
    // +8: mov edx, 20; +42: mov edx, 20; +79: mov edx, 10
    synEf[8] = 0xBA;
    synEf[9] = 20;
    synEf[42] = 0xBA;
    synEf[43] = 20;
    synEf[79] = 0xBA;
    synEf[80] = 10;

    auto readU32 = [&](size_t off) {
        uint32_t v = 0;
        std::memcpy(&v, synEf + off, sizeof(v));
        return v;
    };

    s2pf::UploadMemoryKeepResetForTest(&minPages, synEf);
    s2pf::ApplyUploadMemoryKeep(600, 32);
    if (minPages != 32 || readU32(9) != 600 || readU32(43) != 600 || readU32(80) != 600) return false;

    // Live update while ours.
    s2pf::ApplyUploadMemoryKeep(300, 24);
    if (minPages != 24 || readU32(9) != 300 || readU32(43) != 300 || readU32(80) != 300) return false;

    // External override of MinPages must cause yield, while EndFrame lags follow keepFrames.
    minPages = 12;
    s2pf::ApplyUploadMemoryKeep(300, 32);
    if (minPages != 12) return false;

    // Restore back to stock.
    s2pf::ApplyUploadMemoryKeep(0, 0);
    if (minPages != 12 || readU32(9) != 20 || readU32(43) != 20 || readU32(80) != 10) return false;

    s2pf::UploadMemoryKeepResetForTest(nullptr, nullptr);
    return true;
}

bool TestStreamGranularityStateMachine()
{
    volatile LONG regVal = 10;
    volatile LONG addVal = 120;

    s2pf::StreamGranularityResetForTest(&regVal, &addVal);
    s2pf::ApplyStreamGranularity(2, 30);
    if (regVal != 2 || addVal != 30) return false;

    // Live update while ours.
    s2pf::ApplyStreamGranularity(4, 60);
    if (regVal != 4 || addVal != 60) return false;

    // External override must cause yield.
    regVal = 7;
    s2pf::ApplyStreamGranularity(2, 60);
    if (regVal != 7 || addVal != 60) return false;

    // Restore back to stock.
    s2pf::ApplyStreamGranularity(0, 0);
    if (regVal != 7 || addVal != 120) return false;

    s2pf::StreamGranularityResetForTest(nullptr, nullptr);
    return true;
}

bool TestGpuSceneStateMachine()
{
    int32_t fakeVals[2] = {0, 0};
    int32_t* volatile fakeSlot = fakeVals;

    s2pf::GpuSceneParallelUploadResetForTest(&fakeSlot);
    s2pf::SetGpuSceneParallelUpload(true);
    if (fakeVals[0] != 1 || fakeVals[1] != 1) return false;

    s2pf::SetGpuSceneParallelUpload(false);
    if (fakeVals[0] != 0 || fakeVals[1] != 0) return false;

    // External non-zero value must be left untouched.
    fakeVals[0] = 2;
    fakeVals[1] = 2;
    s2pf::GpuSceneParallelUploadResetForTest(&fakeSlot);
    s2pf::SetGpuSceneParallelUpload(true);
    if (fakeVals[0] != 2 || fakeVals[1] != 2) return false;

    // External change after we enabled must trigger yield until toggled off and back on.
    fakeVals[0] = 0;
    fakeVals[1] = 0;
    s2pf::GpuSceneParallelUploadResetForTest(&fakeSlot);
    s2pf::SetGpuSceneParallelUpload(true);
    if (fakeVals[0] != 1 || fakeVals[1] != 1) return false;
    fakeVals[0] = 0;
    fakeVals[1] = 0;
    s2pf::SetGpuSceneParallelUpload(true);
    if (fakeVals[0] != 0 || fakeVals[1] != 0) return false;
    s2pf::SetGpuSceneParallelUpload(false);
    s2pf::SetGpuSceneParallelUpload(true);
    if (fakeVals[0] != 1 || fakeVals[1] != 1) return false;

    s2pf::GpuSceneParallelUploadResetForTest(nullptr);
    return true;
}

}  // namespace

int main(int argc, char** argv)
{
    using namespace s2pf;

    // 1. Unit checks that do not require the game binary.
    uint8_t synBuf[32] = {
        0x48, 0x8B, 0x05, 0x10, 0x00, 0x00, 0x00,  // mov rax, [rip+0x10] -> synBuf + 7 + 0x10 = synBuf + 0x17
        0x90, 0x90, 0x48, 0x8B, 0x05, 0x20, 0x00, 0x00, 0x00
    };
    const Section synSec{synBuf, synBuf + sizeof(synBuf)};
    Check("mem.find_pattern_multi", FindPatternAll(synSec, "48 8B 05 ?? 00 00 00").size() == 2);
    Check("mem.find_pattern_unique_rejects_dup", FindPattern(synSec, "48 8B 05 ?? 00 00 00") == nullptr);
    Check("mem.find_pattern_unique_ok", FindPattern(synSec, "90 90 48 8B 05") == synBuf + 7);
    Check("mem.rip_target", RipTarget(synBuf, 3, 7) == synBuf + 0x17);
    Check("config.parse", TestConfigParse());
    Check("gpuscene.state_machine", TestGpuSceneStateMachine());
    Check("upload_keep.state_machine", TestUploadMemoryKeepStateMachine());
    Check("par_tick_shadows.state_machine", TestParallelTickAndShadowsStateMachine());
    Check("gpu_cull.state_machine", GpuCullingUnitTest());
    Check("gpu_vram.state_machine", GpuVramUnitTest());
    Check("gpu_pipe.state_machine", GpuPipelineUnitTest());
    Check("engine_tw.state_machine", EngineTweaksUnitTest());
    Check("ram_io.state_machine", RamIoTweaksUnitTest());
    Check("subsys.state_machine", SubsystemTweaksUnitTest());
    Check("batch_io.state_machine", BatchStreamingTweaksUnitTest());
    Check("v110.state_machine", V110TweaksUnitTest());
    Check("v120.unit_test", V120TweaksUnitTest());
    Check("gpu_async.state_machine", GpuAsyncComputeUnitTest());
    Check("stream.state_machine", TestStreamGranularityStateMachine());
    Check("proj_cache.state_machine", ProjDataCacheUnitTest());
    Check("task_steal.state_machine", TaskStealFastUnitTest());
    Check("gc_defer.state_machine", GcPassAfterBusyUnitTest());
    Check("host_info.unit_test", HostInfoUnitTest());
    Check("gpu_info.unit_test", GpuInfoUnitTest());
    Check("transient_keep.unit_test", TransientHeapKeepUnitTest());
    Check("dlss.unit_test", DlssTweaksUnitTest());

    if (argc < 2 || !argv[1][0]) {
        Check("pe.exe_provided", false, "pass path to Stalker2-Win64-Shipping.exe");
        std::printf("SUMMARY: %d/%d checks passed (%d failed)\n", g_total - g_failed, g_total, g_failed);
        return 1;
    }

    const std::wstring exePath = Utf8ToWide(argv[1]);
    size_t mappedSize = 0;
    uint8_t* mapped = MapPeFile(exePath.c_str(), mappedSize);
    Check("pe.mapped", mapped != nullptr);

    if (mapped) {
        GameModule game{};
        const bool parsed = ParseMappedImage(game, mapped);
        Check("pe.parse", parsed && game.text.Size() > 0 && game.rdata.Size() > 0 && game.data.Size() > 0);
        if (parsed) {
            SetGameModule(game);
            NoteGameBuild(game);
            Check("pe.build_fingerprint", game.timeDateStamp != 0 && game.sizeOfImage > 0);

            // "Stalker2" in ASCII (53 74 61 6C 6B 65 72 32) appears in .rdata.
            const auto hits = FindPatternAll(game.rdata, "53 74 61 6C 6B 65 72 32", 4);
            Check("mem.rdata_search_real", !hits.empty());

            // Verify PatchBytes round-trip on the private mapped .text copy.
            uint8_t* probe = game.text.begin;
            const uint8_t orig[4] = {probe[0], probe[1], probe[2], probe[3]};
            const uint8_t nops[4] = {0x90, 0x90, 0x90, 0x90};
            const bool patched = PatchBytes(probe, nops, 4) && std::memcmp(probe, nops, 4) == 0;
            const bool restored = PatchBytes(probe, orig, 4) && std::memcmp(probe, orig, 4) == 0;
            Check("mem.patch_bytes_roundtrip", patched && restored);

            ClearSelfTestLog();
            GpuSceneParallelUploadResetForTest(nullptr);
            UploadMemoryKeepResetForTest(nullptr, nullptr);
            ParallelShadowsResetForTest(nullptr);
            ParallelTickResetForTest(nullptr, nullptr, nullptr);
            StreamGranularityResetForTest(nullptr, nullptr);

            wchar_t tmpLogDir[MAX_PATH] = {};
            GetTempPathW(MAX_PATH, tmpLogDir);
            SetLogDirectory(tmpLogDir);
            const std::wstring hitchCsv = std::wstring(tmpLogDir) + L"\\Stalker2PerfFix-hitches.csv";
            DeleteFileW(hitchCsv.c_str());

            Config cfg{};
            cfg.enabled = true;
            cfg.logLevel = 2;
            cfg.gpuSceneParallelUpload = true;
            cfg.uploadMemoryKeepFrames = 600;
            cfg.uploadFastAllocatorMinPages = 32;
            cfg.parallelNonWholeSceneShadows = true;
            cfg.downsampledOcclusionQueries = true;
            cfg.occlusionCullLights = true;
            cfg.instanceOcclusionCull = true;
            cfg.frustumSphereTestFirst = true;
            cfg.lightCullingWorkloadMode = 1;
            cfg.gpuAsyncCompute = true;
            cfg.customDepthFastClear = true;
            cfg.hzbOcclusion = true;
            cfg.naniteReservedResources = true;
            cfg.transientIndirectArgs = true;
            cfg.keepUsedPsos = true;
            cfg.keepPrecachedPsos = true;
            cfg.disableD3D12ResourceLabels = true;
            cfg.parallelStreamingAssets = true;
            cfg.parallelVtFeedback = true;
            cfg.adjustTexturePoolToBudget = true;
            cfg.transientHeapKeepMB = 128;
            cfg.lumenSortTraceTiles = true;
            cfg.skinCacheParallelDispatch = -1;
            cfg.distanceFieldMergeUpdateBounds = true;
            cfg.sortGeneratedNaniteInstances = true;
            cfg.naniteTileVisBufferClear = true;
            cfg.vsmLightExtentShadowMask = true;
            cfg.vsmDynamicHzb = true;
            cfg.cloudExecutionFlowEarlyOut = true;
            cfg.hairComputeRasterCulling = true;
            cfg.hairVisibilityTileCompaction = true;
            cfg.gameThreadSyncType = -1;
            cfg.fidelityFxFiAsyncWorkloads = true;
            cfg.dlssAutoExposure = 1;
            cfg.allowBatchedTicks = true;
            cfg.d3d12MaxCommandsPerList = 20000;
            cfg.d3d12OuterOcclusionQuery = true;
            cfg.adaptiveAddToWorld = true;
            cfg.wpAsyncStreamingUpdate = -1;
            cfg.limitTexturePoolToVram = true;
            cfg.ioDispatcherCacheSizeMB = 128;
            cfg.ioDispatcherBufferMemoryMB = 32;
            cfg.ioDispatcherDecompWorkers = 6;
            cfg.sceneRenderTargetResizeMethod = 2;
            cfg.d3d12UpdateTex3DCompute = true;
            cfg.slateGlobalInvalidation = true;
            cfg.shadingModelSortBatchedLights = true;
            cfg.cloudEmptySpaceSkipping = true;
            cfg.cloudDefaultFastClear = true;
            cfg.approximateOcclusionQueries = true;
            cfg.waterMeshOcclusionCulling = true;
            cfg.skipMorphTargetEmptyLODs = true;
            cfg.distanceFieldParallelUpdate = true;
            cfg.audioParallelSourceProcessing = true;
            cfg.gscParticlePoolingForce = true;
            cfg.emitterFastPool = true;
            cfg.chaosCacheOverlappingLeaves = true;
            cfg.chaosSkipEmptyBodySetup = true;
            cfg.chaosDisableCulledContacts = true;
            cfg.grassMapAsyncFetch = true;
            cfg.slateDeferRetainedRender = true;
            cfg.slateIgnoreInvisibleWorldWidgets = true;
            cfg.frustumCullUseOctree = true;
            cfg.asyncRegisterLevelContext = true;
            cfg.chaosAsyncInitBody = true;
            cfg.gcIncrementalReachability = true;
            cfg.asyncEndOfFrameTasks = true;
            cfg.d3d12DriverOptimizedPsoCache = true;
            cfg.fxBatchAsync = true;
            cfg.fxBatchAsyncSize = 64;
            cfg.fxEarlyScheduleAsync = true;
            cfg.niagaraTickBatchSize = 16;
            cfg.particleManagerAsyncBatchSize = 16;
            cfg.frustumCullPrimitivesPerTask = 2048;
            cfg.lumenScenePrimitivesPerTask = 256;
            cfg.lumenSceneMeshCardsPerTask = 256;
            cfg.postProcessingPreferCompute = -1;
            cfg.streamingAmortizeCpuToGpuCopy = true;
            cfg.shaderLibraryAsyncIoDontCache = true;
            cfg.pakCacheNewTrim = true;
            cfg.streamingPrestreamingRequests = true;
            cfg.maxPrecacheRequestsInFlight = 8;
            cfg.shadowCsmCaching = true;
            cfg.navQueryPriority = true;
            cfg.chaosOptimizedAabb = true;
            cfg.halfResDepthFastClear = true;
            cfg.wpAsyncStreamingPriority = true;
            cfg.ioDispatcherTaskPriority = true;
            cfg.asyncIoCpuWorkPriority = true;
            cfg.chaosDeferNarrowPhase = true;
            cfg.naniteBinningTechnique = true;
            cfg.forceParallelAnimUpdate = true;
            cfg.rhiMinDrawsPerParallelCmdList = 32;
            cfg.d3d12ZeroBufferSizeMB = 16;
            cfg.streamRegisterGranularity = 2;
            cfg.streamAddPrimitiveGranularity = 30;
            cfg.asyncTickDispatch = true;
            cfg.asyncTickCleanup = true;
            cfg.concurrentTickQueue = false;
            cfg.projDataCache = true;
            cfg.taskStealFastEmpty = true;
            cfg.workerSpinIterations = 8;
            cfg.gcDeferMaxSeconds = 15;
            cfg.hitchLedger = true;
            cfg.hitchLedgerMs = 100;
            SetActiveConfig(cfg);

            // Simulate CRT static initializers for TaskPrio slots ("bnn" = 0x800) before installing fixes.
            V110TweaksSeedTaskPrioForTest();
            V120TweaksSeedTaskPrioForTest();

            GpuInfoResetForTest();
            InstallAllFixes(game, cfg);
            Check("gpu_info.not_polled_in_install", !ActiveGpuInfo().detected);

            // Seed AMD GPU and run TickAllFixes so the 4 vendor-auto (-1) tweaks resolve ON and are verified dynamically.
            GpuAdapterInfo amdInfo{};
            amdInfo.detected = true;
            amdInfo.vendor = GpuVendor::Amd;
            amdInfo.vendorId = 0x1002u;
            amdInfo.dedicatedVramBytes = 12288ull * 1024ull * 1024ull;
            std::snprintf(amdInfo.description, sizeof(amdInfo.description), "AMD Radeon RX Test");
            GpuInfoSetForTest(amdInfo);
            TickAllFixes(cfg);

            auto* const gpuSceneSlot = GpuSceneParallelUploadSlotForTest();
            Check("gpuscene.found_slot", game.data.Contains(gpuSceneSlot, sizeof(void*)));

            volatile LONG* minPagesSlot = nullptr;
            uint8_t* endFrameSite = nullptr;
            UploadMemoryKeepAddrsForTest(minPagesSlot, endFrameSite);
            Check("upload_keep.found_addrs",
                  game.data.Contains(minPagesSlot, sizeof(LONG)) && game.text.Contains(endFrameSite, 92));
            auto readEfU32 = [&](size_t off) {
                uint32_t v = 0;
                if (endFrameSite) std::memcpy(&v, endFrameSite + off, sizeof(v));
                return v;
            };
            Check("upload_keep.applied_values",
                  minPagesSlot && *minPagesSlot == 32 &&
                  endFrameSite && readEfU32(9) == 600 && readEfU32(43) == 600 && readEfU32(80) == 600);

            auto* const parShadowsSlot = ParallelShadowsSlotForTest();
            Check("par_shadows.found_slot", game.data.Contains(parShadowsSlot, sizeof(void*)));

            Check("gpu_cull.found_all_5", GpuCullingFoundCountForTest() == 5);
            Check("gpu_cull.dynamic_verify", GpuCullingVerifyDynamicForTest(game));

            Check("gpu_vram.found_all_8", GpuVramFoundCountForTest() == 8);
            Check("gpu_vram.dynamic_verify", GpuVramVerifyDynamicForTest(game));

            Check("gpu_pipe.found_all_12", GpuPipelineFoundCountForTest() == 12);
            Check("gpu_pipe.dynamic_verify", GpuPipelineVerifyDynamicForTest(game));

            Check("engine_tw.found_all_6", EngineTweaksFoundCountForTest() == 6);
            Check("engine_tw.dynamic_verify", EngineTweaksVerifyDynamicForTest(game));

            Check("ram_io.found_all_6", RamIoTweaksFoundCountForTest() == 6);
            Check("ram_io.dynamic_verify", RamIoTweaksVerifyDynamicForTest(game));

            Check("subsys.found_all_22", SubsystemTweaksFoundCountForTest() == 22);
            Check("subsys.dynamic_verify", SubsystemTweaksVerifyDynamicForTest(game));

            Check("batch_io.found_all_15", BatchStreamingTweaksFoundCountForTest() == 15);
            Check("batch_io.dynamic_verify", BatchStreamingTweaksVerifyDynamicForTest(game));

            Check("v110.found_all_4", V110TweaksFoundCountForTest() == 4);
            Check("v110.dynamic_verify", V110TweaksVerifyDynamicForTest(game));

            Check("v120.found_all_7", V120TweaksFoundCountForTest() == 7);
            Check("v120.dynamic_verify", V120TweaksVerifyDynamicForTest(game));

            Check("gpu_async.found_all_12", GpuAsyncComputeFoundCountForTest() == 12);
            Check("gpu_async.dynamic_verify", GpuAsyncComputeVerifyDynamicForTest(game));

            int32_t* volatile* dispatchSlot = nullptr;
            int32_t* volatile* cleanupSlot = nullptr;
            int32_t* volatile* concurrentSlot = nullptr;
            ParallelTickSlotsForTest(dispatchSlot, cleanupSlot, concurrentSlot);
            Check("async_tick.found_slots",
                  game.data.Contains(dispatchSlot, sizeof(void*)) &&
                  game.data.Contains(cleanupSlot, sizeof(void*)) &&
                  game.data.Contains(concurrentSlot, sizeof(void*)) &&
                  dispatchSlot != cleanupSlot && dispatchSlot != concurrentSlot && cleanupSlot != concurrentSlot);

            uint8_t origProjBytes[6]{};
            uint8_t* const projSite = ProjDataCacheCallSiteForTest();
            const bool projInText = game.text.Contains(projSite, sizeof(origProjBytes)) &&
                                    ReadPeFileAtRva(exePath.c_str(), static_cast<uint32_t>(projSite - game.base), origProjBytes, sizeof(origProjBytes));
            Check("proj_cache.hooked_site",
                  projInText && projSite[0] == 0xE8 && projSite[5] == 0x90 &&
                  std::memcmp(projSite, origProjBytes, sizeof(origProjBytes)) != 0);
            Check("proj_cache.dynamic_verify", ProjDataCacheVerifyDynamicForTest(game));

            uint8_t origStealBytes[5]{};
            uint8_t* const stealSite = TaskStealFastCallSiteForTest();
            const bool stealInText = game.text.Contains(stealSite, sizeof(origStealBytes)) &&
                                     ReadPeFileAtRva(exePath.c_str(), static_cast<uint32_t>(stealSite - game.base), origStealBytes, sizeof(origStealBytes));
            Check("task_steal.hooked_site",
                  stealInText && stealSite[0] == 0xE8 &&
                  std::memcmp(stealSite, origStealBytes, sizeof(origStealBytes)) != 0);
            Check("task_steal.dynamic_verify", TaskStealFastVerifyDynamicForTest(game));

            uint8_t origSpinBytes[2]{};
            uint8_t* const spinSite = WorkerSpinSiteForTest();
            const bool spinInText = game.text.Contains(spinSite, sizeof(origSpinBytes)) &&
                                    ReadPeFileAtRva(exePath.c_str(), static_cast<uint32_t>(spinSite - game.base), origSpinBytes, sizeof(origSpinBytes));
            const bool spinInitOk = spinInText && spinSite[0] == 8 && spinSite[1] == 0x72 &&
                                    std::memcmp(spinSite, origSpinBytes, sizeof(origSpinBytes)) != 0;
            ApplyWorkerSpin(16);
            const bool spinLiveOk = spinInText && spinSite[0] == 16 && spinSite[1] == 0x72;
            ApplyWorkerSpin(8);
            const bool spinBackOk = spinInText && spinSite[0] == 8 && spinSite[1] == 0x72;
            Check("worker_spin.site_and_live_toggle", spinInitOk && spinLiveOk && spinBackOk);

            volatile LONG* regSlot = nullptr;
            volatile LONG* addSlot = nullptr;
            StreamGranularitySlotsForTest(regSlot, addSlot);
            Check("stream.found_slots",
                  game.data.Contains(const_cast<const LONG*>(regSlot), sizeof(LONG)) &&
                  game.data.Contains(const_cast<const LONG*>(addSlot), sizeof(LONG)) &&
                  regSlot != addSlot);
            Check("stream.applied_values", regSlot && addSlot && *regSlot == 2 && *addSlot == 30);

            uint8_t origGcBytes[5]{};
            uint8_t* const gcCallSite = GcPassAfterBusyCallSiteForTest();
            uint32_t offTime = 0, offFull = 0, offDelay = 0;
            const volatile float* gcIntervalPtr = nullptr;
            GcPassAfterBusyOffsetsForTest(offTime, offFull, offDelay, gcIntervalPtr);
            const bool gcInText = game.text.Contains(gcCallSite, sizeof(origGcBytes)) &&
                                  ReadPeFileAtRva(exePath.c_str(), static_cast<uint32_t>(gcCallSite - game.base), origGcBytes, sizeof(origGcBytes));
            Check("gc_defer.hooked_site",
                  gcInText && gcCallSite[0] == 0xE8 &&
                  std::memcmp(gcCallSite, origGcBytes, sizeof(origGcBytes)) != 0);
            Check("gc_defer.decoded_offsets",
                  offTime == 0x0ED0u && offFull == 0x0ED4u && offDelay == 0x0ED5u &&
                  game.data.Contains(const_cast<const float*>(gcIntervalPtr), sizeof(float)));

            uint8_t origTickBytes[5]{};
            uint8_t* const callSite = HitchLedgerCallSiteForTest();
            const bool tickInText = game.text.Contains(callSite, sizeof(origTickBytes)) &&
                                    ReadPeFileAtRva(exePath.c_str(), static_cast<uint32_t>(callSite - game.base), origTickBytes, sizeof(origTickBytes));
            Check("hitch.hooked_site",
                  tickInText && callSite[0] == 0xE8 &&
                  std::memcmp(callSite, origTickBytes, sizeof(origTickBytes)) != 0);
            Check("hitch.ring_record_and_csv",
                  HitchLedgerRecordForTest(65000, 42000, 23000, false) &&
                  GetFileAttributesW(hitchCsv.c_str()) != INVALID_FILE_ATTRIBUTES);

            Check("transient_keep.dynamic_verify", TransientHeapKeepVerifyDynamicForTest(game));
            Check("dlss.found_and_verify", DlssTweaksFoundForTest() && DlssTweaksVerifyDynamicForTest(game));

            bool sawCore = false;
            bool sawGpuScene = false;
            bool sawUploadKeep = false;
            bool sawParShadows = false;
            bool sawGpuCull = false;
            bool sawGpuVram = false;
            bool sawGpuPipe = false;
            bool sawEngineTw = false;
            bool sawRamIo = false;
            bool sawSubsys = false;
            bool sawBatchIo = false;
            bool sawV110 = false;
            bool sawV120 = false;
            bool sawGpuAsync = false;
            bool sawAsyncTick = false;
            bool sawProjCache = false;
            bool sawTaskSteal = false;
            bool sawWorkerSpin = false;
            bool sawStream = false;
            bool sawGcDefer = false;
            bool sawHitch = false;
            bool sawTransientKeep = false;
            bool sawDlss = false;
            for (const auto& line : GetSelfTestLog()) {
                if (line.find("[core]") != std::string::npos) sawCore = true;
                if (line.find("[gpuscene-par]") != std::string::npos) sawGpuScene = true;
                if (line.find("[upload-keep]") != std::string::npos) sawUploadKeep = true;
                if (line.find("[par-shadows]") != std::string::npos) sawParShadows = true;
                if (line.find("[gpu-cull]") != std::string::npos) sawGpuCull = true;
                if (line.find("[gpu-vram]") != std::string::npos) sawGpuVram = true;
                if (line.find("[gpu-pipe]") != std::string::npos) sawGpuPipe = true;
                if (line.find("[engine-tw]") != std::string::npos) sawEngineTw = true;
                if (line.find("[ram-io]") != std::string::npos) sawRamIo = true;
                if (line.find("[subsys]") != std::string::npos) sawSubsys = true;
                if (line.find("[batch-io]") != std::string::npos) sawBatchIo = true;
                if (line.find("[v110]") != std::string::npos) sawV110 = true;
                if (line.find("[v120]") != std::string::npos) sawV120 = true;
                if (line.find("[gpu-async]") != std::string::npos) sawGpuAsync = true;
                if (line.find("[async-tick]") != std::string::npos) sawAsyncTick = true;
                if (line.find("[proj-cache]") != std::string::npos) sawProjCache = true;
                if (line.find("[task-steal]") != std::string::npos) sawTaskSteal = true;
                if (line.find("[worker-spin]") != std::string::npos) sawWorkerSpin = true;
                if (line.find("[stream]") != std::string::npos) sawStream = true;
                if (line.find("[gc-defer]") != std::string::npos) sawGcDefer = true;
                if (line.find("[hitch]") != std::string::npos) sawHitch = true;
                if (line.find("[transient-keep]") != std::string::npos) sawTransientKeep = true;
                if (line.find("[dlss]") != std::string::npos) sawDlss = true;
            }
            Check("fixes.install_log", sawCore);
            Check("gpuscene.install_log", sawGpuScene);
            Check("upload_keep.install_log", sawUploadKeep);
            Check("par_shadows.install_log", sawParShadows);
            Check("gpu_cull.install_log", sawGpuCull);
            Check("gpu_vram.install_log", sawGpuVram);
            Check("gpu_pipe.install_log", sawGpuPipe);
            Check("engine_tw.install_log", sawEngineTw);
            Check("ram_io.install_log", sawRamIo);
            Check("subsys.install_log", sawSubsys);
            Check("batch_io.install_log", sawBatchIo);
            Check("v110.install_log", sawV110);
            Check("v120.install_log", sawV120);
            Check("gpu_async.install_log", sawGpuAsync);
            Check("async_tick.install_log", sawAsyncTick);
            Check("proj_cache.install_log", sawProjCache);
            Check("task_steal.install_log", sawTaskSteal);
            Check("worker_spin.install_log", sawWorkerSpin);
            Check("stream.install_log", sawStream);
            Check("gc_defer.install_log", sawGcDefer);
            Check("hitch.install_log", sawHitch);
            Check("transient_keep.install_log", sawTransientKeep);
            Check("dlss.install_log", sawDlss);

            ShutdownAllFixes();
            GpuInfoResetForTest();
            Check("transient_keep.restored_vtables", TransientHeapKeepVerifyRestoredForTest());
            Check("dlss.restored", DlssTweaksVerifyRestoredForTest());
            Check("gpu_cull.restored_ref_values", GpuCullingVerifyRestoredForTest());
            Check("gpu_vram.restored_ref_values", GpuVramVerifyRestoredForTest());
            Check("gpu_pipe.restored_ref_values", GpuPipelineVerifyRestoredForTest());
            Check("engine_tw.restored_ref_values", EngineTweaksVerifyRestoredForTest());
            Check("ram_io.restored_ref_values", RamIoTweaksVerifyRestoredForTest());
            Check("subsys.restored_ref_values", SubsystemTweaksVerifyRestoredForTest());
            Check("batch_io.restored_ref_values", BatchStreamingTweaksVerifyRestoredForTest());
            Check("v110.restored_ref_values", V110TweaksVerifyRestoredForTest());
            Check("v120.restored_ref_values", V120TweaksVerifyRestoredForTest());
            Check("gpu_async.restored_ref_values", GpuAsyncComputeVerifyRestoredForTest());
            Check("gc_defer.restored_bytes", gcInText && std::memcmp(gcCallSite, origGcBytes, sizeof(origGcBytes)) == 0);
            Check("proj_cache.restored_bytes", projInText && std::memcmp(projSite, origProjBytes, sizeof(origProjBytes)) == 0);
            Check("task_steal.restored_bytes", stealInText && std::memcmp(stealSite, origStealBytes, sizeof(origStealBytes)) == 0);
            Check("worker_spin.restored_bytes", spinInText && std::memcmp(spinSite, origSpinBytes, sizeof(origSpinBytes)) == 0);
            Check("hitch.restored_bytes", tickInText && std::memcmp(callSite, origTickBytes, sizeof(origTickBytes)) == 0);
            Check("upload_keep.restored_values",
                  minPagesSlot && *minPagesSlot == 5 &&
                  endFrameSite && readEfU32(9) == 20 && readEfU32(43) == 20 && readEfU32(80) == 10);
            Check("stream.restored_values", regSlot && addSlot && *regSlot == 10 && *addSlot == 120);
            DeleteFileW(hitchCsv.c_str());
        }
        VirtualFree(mapped, 0, MEM_RELEASE);
    }

    std::printf("\n--- Captured Log Lines ---\n");
    for (const auto& line : GetSelfTestLog()) {
        std::printf("  %s\n", line.c_str());
    }
    std::printf("SUMMARY: %d/%d checks passed (%d failed)\n", g_total - g_failed, g_total, g_failed);
    return g_failed == 0 ? 0 : 1;
}

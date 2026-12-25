#include "common.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace s2pf {
namespace {

Config g_activeConfig{};
FILETIME g_lastWriteTime{};
bool g_hasLastWriteTime = false;

std::string Trim(std::string s)
{
    auto notSpace = [](unsigned char c) { return !std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), notSpace));
    s.erase(std::find_if(s.rbegin(), s.rend(), notSpace).base(), s.end());
    return s;
}

std::string ToLower(std::string s)
{
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool ParseBool(const std::string& v, bool fallback)
{
    const std::string low = ToLower(Trim(v));
    if (low == "1" || low == "true" || low == "yes" || low == "on") return true;
    if (low == "0" || low == "false" || low == "no" || low == "off") return false;
    return fallback;
}

int ParseInt(const std::string& v, int fallback)
{
    const std::string t = Trim(v);
    if (t.empty()) return fallback;
    char* end = nullptr;
    const long val = std::strtol(t.c_str(), &end, 10);
    if (end == t.c_str() || *end != '\0') return fallback;
    return static_cast<int>(val);
}

int ParseTriState(const std::string& v, int fallback)
{
    const std::string low = ToLower(Trim(v));
    if (low == "auto" || low == "-1") return -1;
    if (low == "1" || low == "true" || low == "yes" || low == "on") return 1;
    if (low == "0" || low == "false" || low == "no" || low == "off") return 0;
    return fallback;
}

int ParseVendorInt(const std::string& v, int minVal, int maxVal, int fallback)
{
    if (ToLower(Trim(v)) == "auto") return -1;
    return std::clamp(ParseInt(v, fallback), minVal, maxVal);
}

bool ReadFileBytes(const std::wstring& path, std::string& out)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > 1024 * 1024) {
        CloseHandle(h);
        return false;
    }

    out.resize(static_cast<size_t>(sz.QuadPart));
    DWORD readBytes = 0;
    const BOOL ok = sz.QuadPart == 0 ? TRUE : ReadFile(h, out.data(), static_cast<DWORD>(sz.QuadPart), &readBytes, nullptr);
    CloseHandle(h);
    if (!ok) return false;
    out.resize(readBytes);
    return true;
}

bool GetWriteTime(const std::wstring& path, FILETIME& ft)
{
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return false;
    ft = data.ftLastWriteTime;
    return true;
}

bool ParsePipelineKey(const std::string& key, const std::string& val, Config& out)
{
    if (key == "lumensorttracetiles") {
        out.lumenSortTraceTiles = ParseBool(val, out.lumenSortTraceTiles);
    } else if (key == "skincacheparalleldispatch") {
        out.skinCacheParallelDispatch = ParseTriState(val, out.skinCacheParallelDispatch);
    } else if (key == "distancefieldmergeupdatebounds") {
        out.distanceFieldMergeUpdateBounds = ParseBool(val, out.distanceFieldMergeUpdateBounds);
    } else if (key == "sortgeneratednaniteinstances") {
        out.sortGeneratedNaniteInstances = ParseBool(val, out.sortGeneratedNaniteInstances);
    } else if (key == "nanitetilevisbufferclear") {
        out.naniteTileVisBufferClear = ParseBool(val, out.naniteTileVisBufferClear);
    } else if (key == "vsmlightextentshadowmask") {
        out.vsmLightExtentShadowMask = ParseBool(val, out.vsmLightExtentShadowMask);
    } else if (key == "vsmdynamichzb") {
        out.vsmDynamicHzb = ParseBool(val, out.vsmDynamicHzb);
    } else if (key == "cloudexecutionflowearlyout") {
        out.cloudExecutionFlowEarlyOut = ParseBool(val, out.cloudExecutionFlowEarlyOut);
    } else if (key == "haircomputerasterculling") {
        out.hairComputeRasterCulling = ParseBool(val, out.hairComputeRasterCulling);
    } else if (key == "hairvisibilitytilecompaction") {
        out.hairVisibilityTileCompaction = ParseBool(val, out.hairVisibilityTileCompaction);
    } else if (key == "gamethreadsynctype") {
        out.gameThreadSyncType = ParseVendorInt(val, -1, 2, out.gameThreadSyncType);
    } else if (key == "fidelityfxfiasyncworkloads") {
        out.fidelityFxFiAsyncWorkloads = ParseBool(val, out.fidelityFxFiAsyncWorkloads);
    } else if (key == "dlssautoexposure") {
        out.dlssAutoExposure = std::clamp(ParseInt(val, out.dlssAutoExposure), 0, 2);
    } else {
        return false;
    }
    return true;
}

bool ParseMemoryKey(const std::string& key, const std::string& val, Config& out)
{
    if (key == "iodispatchercachesizemb") {
        out.ioDispatcherCacheSizeMB = std::clamp(ParseInt(val, out.ioDispatcherCacheSizeMB), -1, 512);
    } else if (key == "iodispatcherbuffermemorymb") {
        out.ioDispatcherBufferMemoryMB = std::clamp(ParseInt(val, out.ioDispatcherBufferMemoryMB), -1, 128);
    } else if (key == "iodispatcherdecompworkers") {
        out.ioDispatcherDecompWorkers = std::clamp(ParseInt(val, out.ioDispatcherDecompWorkers), 0, 16);
    } else if (key == "scenerendertargetresizemethod") {
        out.sceneRenderTargetResizeMethod = std::clamp(ParseInt(val, out.sceneRenderTargetResizeMethod), 0, 2);
    } else if (key == "d3d12updatetex3dcompute") {
        out.d3d12UpdateTex3DCompute = ParseBool(val, out.d3d12UpdateTex3DCompute);
    } else if (key == "slateglobalinvalidation") {
        out.slateGlobalInvalidation = ParseBool(val, out.slateGlobalInvalidation);
    } else if (key == "transientheapkeepmb") {
        out.transientHeapKeepMB = ParseVendorInt(val, -1, 1024, out.transientHeapKeepMB);
    } else {
        return false;
    }
    return true;
}

bool ParseSubsystemsKey(const std::string& key, const std::string& val, Config& out)
{
    if (key == "shadingmodelsortbatchedlights") {
        out.shadingModelSortBatchedLights = ParseBool(val, out.shadingModelSortBatchedLights);
    } else if (key == "cloudemptyspaceskipping") {
        out.cloudEmptySpaceSkipping = ParseBool(val, out.cloudEmptySpaceSkipping);
    } else if (key == "clouddefaultfastclear") {
        out.cloudDefaultFastClear = ParseBool(val, out.cloudDefaultFastClear);
    } else if (key == "approximateocclusionqueries") {
        out.approximateOcclusionQueries = ParseBool(val, out.approximateOcclusionQueries);
    } else if (key == "watermeshocclusionculling") {
        out.waterMeshOcclusionCulling = ParseBool(val, out.waterMeshOcclusionCulling);
    } else if (key == "skipmorphtargetemptylods") {
        out.skipMorphTargetEmptyLODs = ParseBool(val, out.skipMorphTargetEmptyLODs);
    } else if (key == "distancefieldparallelupdate") {
        out.distanceFieldParallelUpdate = ParseBool(val, out.distanceFieldParallelUpdate);
    } else if (key == "audioparallelsourceprocessing") {
        out.audioParallelSourceProcessing = ParseBool(val, out.audioParallelSourceProcessing);
    } else if (key == "gscparticlepoolingforce") {
        out.gscParticlePoolingForce = ParseBool(val, out.gscParticlePoolingForce);
    } else if (key == "emitterfastpool") {
        out.emitterFastPool = ParseBool(val, out.emitterFastPool);
    } else if (key == "chaoscacheoverlappingleaves") {
        out.chaosCacheOverlappingLeaves = ParseBool(val, out.chaosCacheOverlappingLeaves);
    } else if (key == "chaosskipemptybodysetup") {
        out.chaosSkipEmptyBodySetup = ParseBool(val, out.chaosSkipEmptyBodySetup);
    } else if (key == "chaosdisableculledcontacts") {
        out.chaosDisableCulledContacts = ParseBool(val, out.chaosDisableCulledContacts);
    } else if (key == "grassmapasyncfetch") {
        out.grassMapAsyncFetch = ParseBool(val, out.grassMapAsyncFetch);
    } else if (key == "slatedeferretainedrender") {
        out.slateDeferRetainedRender = ParseBool(val, out.slateDeferRetainedRender);
    } else if (key == "slateignoreinvisibleworldwidgets") {
        out.slateIgnoreInvisibleWorldWidgets = ParseBool(val, out.slateIgnoreInvisibleWorldWidgets);
    } else if (key == "frustumculluseoctree") {
        out.frustumCullUseOctree = ParseBool(val, out.frustumCullUseOctree);
    } else if (key == "asyncregisterlevelcontext") {
        out.asyncRegisterLevelContext = ParseBool(val, out.asyncRegisterLevelContext);
    } else if (key == "chaosasyncinitbody") {
        out.chaosAsyncInitBody = ParseBool(val, out.chaosAsyncInitBody);
    } else if (key == "gcincrementalreachability") {
        out.gcIncrementalReachability = ParseBool(val, out.gcIncrementalReachability);
    } else if (key == "asyncendofframetasks") {
        out.asyncEndOfFrameTasks = ParseBool(val, out.asyncEndOfFrameTasks);
    } else if (key == "d3d12driveroptimizedpsocache") {
        out.d3d12DriverOptimizedPsoCache = ParseBool(val, out.d3d12DriverOptimizedPsoCache);
    } else {
        return false;
    }
    return true;
}

bool ParseBatchStreamKey(const std::string& key, const std::string& val, Config& out)
{
    if (key == "fxbatchasync") {
        out.fxBatchAsync = ParseBool(val, out.fxBatchAsync);
    } else if (key == "fxbatchasyncsize") {
        out.fxBatchAsyncSize = std::clamp(ParseInt(val, out.fxBatchAsyncSize), 0, 256);
    } else if (key == "fxearlyscheduleasync") {
        out.fxEarlyScheduleAsync = ParseBool(val, out.fxEarlyScheduleAsync);
    } else if (key == "niagaratickbatchsize") {
        out.niagaraTickBatchSize = std::clamp(ParseInt(val, out.niagaraTickBatchSize), 0, 64);
    } else if (key == "particlemanagerasyncbatchsize") {
        out.particleManagerAsyncBatchSize = std::clamp(ParseInt(val, out.particleManagerAsyncBatchSize), 0, 64);
    } else if (key == "frustumcullprimitivespertask") {
        out.frustumCullPrimitivesPerTask = std::clamp(ParseInt(val, out.frustumCullPrimitivesPerTask), 0, 16384);
    } else if (key == "lumensceneprimitivespertask") {
        out.lumenScenePrimitivesPerTask = std::clamp(ParseInt(val, out.lumenScenePrimitivesPerTask), 0, 1024);
    } else if (key == "lumenscenemeshcardspertask") {
        out.lumenSceneMeshCardsPerTask = std::clamp(ParseInt(val, out.lumenSceneMeshCardsPerTask), 0, 1024);
    } else if (key == "postprocessingprefercompute") {
        out.postProcessingPreferCompute = ParseTriState(val, out.postProcessingPreferCompute);
    } else if (key == "streamingamortizecputogpucopy") {
        out.streamingAmortizeCpuToGpuCopy = ParseBool(val, out.streamingAmortizeCpuToGpuCopy);
    } else if (key == "shaderlibraryasynciodontcache") {
        out.shaderLibraryAsyncIoDontCache = ParseBool(val, out.shaderLibraryAsyncIoDontCache);
    } else if (key == "pakcachenewtrim") {
        out.pakCacheNewTrim = ParseBool(val, out.pakCacheNewTrim);
    } else if (key == "streamingprestreamingrequests") {
        out.streamingPrestreamingRequests = ParseBool(val, out.streamingPrestreamingRequests);
    } else if (key == "maxprecacherequestsinflight") {
        out.maxPrecacheRequestsInFlight = std::clamp(ParseInt(val, out.maxPrecacheRequestsInFlight), 0, 32);
    } else if (key == "shadowcsmcaching") {
        out.shadowCsmCaching = ParseBool(val, out.shadowCsmCaching);
    } else {
        return false;
    }
    return true;
}

bool ParseV110Key(const std::string& key, const std::string& val, Config& out)
{
    if (key == "navquerypriority") {
        out.navQueryPriority = ParseBool(val, out.navQueryPriority);
    } else if (key == "chaosoptimizedaabb") {
        out.chaosOptimizedAabb = ParseBool(val, out.chaosOptimizedAabb);
    } else if (key == "halfresdepthfastclear") {
        out.halfResDepthFastClear = ParseBool(val, out.halfResDepthFastClear);
    } else if (key == "wpasyncstreamingpriority") {
        out.wpAsyncStreamingPriority = ParseBool(val, out.wpAsyncStreamingPriority);
    } else {
        return false;
    }
    return true;
}

bool ParseV120Key(const std::string& key, const std::string& val, Config& out)
{
    if (key == "iodispatchertaskpriority") {
        out.ioDispatcherTaskPriority = ParseBool(val, out.ioDispatcherTaskPriority);
    } else if (key == "asynciocpuworkpriority") {
        out.asyncIoCpuWorkPriority = ParseBool(val, out.asyncIoCpuWorkPriority);
    } else if (key == "chaosdefernarrowphase") {
        out.chaosDeferNarrowPhase = ParseBool(val, out.chaosDeferNarrowPhase);
    } else if (key == "nanitebinningtechnique") {
        out.naniteBinningTechnique = ParseBool(val, out.naniteBinningTechnique);
    } else if (key == "forceparallelanimupdate") {
        out.forceParallelAnimUpdate = ParseBool(val, out.forceParallelAnimUpdate);
    } else if (key == "rhimindrawsperparallelcmdlist") {
        out.rhiMinDrawsPerParallelCmdList = std::clamp(ParseInt(val, out.rhiMinDrawsPerParallelCmdList), 0, 256);
    } else if (key == "d3d12zerobuffersizemb") {
        out.d3d12ZeroBufferSizeMB = std::clamp(ParseInt(val, out.d3d12ZeroBufferSizeMB), 0, 64);
    } else if (key == "dlssautoexposure") {
        out.dlssAutoExposure = std::clamp(ParseInt(val, out.dlssAutoExposure), 0, 2);
    } else {
        return false;
    }
    return true;
}

void ParseOptionalKey(const std::string& key, const std::string& val, Config& out)
{
    if (key == "gamethreadsynctype") {
        out.gameThreadSyncType = ParseVendorInt(val, -1, 2, out.gameThreadSyncType);
    } else if (key == "skincacheparalleldispatch") {
        out.skinCacheParallelDispatch = ParseTriState(val, out.skinCacheParallelDispatch);
    } else if (key == "wpasyncstreamingupdate") {
        out.wpAsyncStreamingUpdate = ParseTriState(val, out.wpAsyncStreamingUpdate);
    } else if (key == "postprocessingprefercompute") {
        out.postProcessingPreferCompute = ParseTriState(val, out.postProcessingPreferCompute);
    } else if (key == "projdatacache") {
        out.projDataCache = ParseBool(val, out.projDataCache);
    } else if (key == "adjusttexturepooltobudget") {
        out.adjustTexturePoolToBudget = ParseBool(val, out.adjustTexturePoolToBudget);
    } else if (key == "limittexturepooltovram") {
        out.limitTexturePoolToVram = ParseBool(val, out.limitTexturePoolToVram);
    } else if (key == "transientheapkeepmb") {
        out.transientHeapKeepMB = ParseVendorInt(val, -1, 1024, out.transientHeapKeepMB);
    } else if (key == "dlssautoexposure") {
        out.dlssAutoExposure = std::clamp(ParseInt(val, out.dlssAutoExposure), 0, 2);
    } else if (key == "hitchledger") {
        out.hitchLedger = ParseBool(val, out.hitchLedger);
    } else if (key == "hitchledgerms") {
        out.hitchLedgerMs = std::clamp(ParseInt(val, out.hitchLedgerMs), 10, 2000);
    } else if (key == "concurrenttickqueue") {
        out.concurrentTickQueue = ParseBool(val, out.concurrentTickQueue);
    } else if (key == "taskstealfastempty") {
        out.taskStealFastEmpty = ParseBool(val, out.taskStealFastEmpty);
    } else if (key == "workerspiniterations") {
        out.workerSpinIterations = std::clamp(ParseInt(val, out.workerSpinIterations), 0, 53);
    } else if (key == "gpuasynccompute") {
        out.gpuAsyncCompute = ParseBool(val, out.gpuAsyncCompute);
    } else if (key == "hzbocclusion") {
        out.hzbOcclusion = ParseBool(val, out.hzbOcclusion);
    } else if (key == "adaptiveaddtoworld") {
        out.adaptiveAddToWorld = ParseBool(val, out.adaptiveAddToWorld);
    } else if (key == "keepusedpsosincache" || key == "keepusedpsos") {
        out.keepUsedPsos = ParseBool(val, out.keepUsedPsos);
    } else if (key == "keepprecachedpsosincache" || key == "keepprecachedpsos") {
        out.keepPrecachedPsos = ParseBool(val, out.keepPrecachedPsos);
    } else if (!ParsePipelineKey(key, val, out) &&
               !ParseMemoryKey(key, val, out) &&
               !ParseBatchStreamKey(key, val, out) &&
               !ParseSubsystemsKey(key, val, out)) {
        ParseV120Key(key, val, out);
    }
}

}  // namespace

const Config& ActiveConfig()
{
    return g_activeConfig;
}

void SetActiveConfig(const Config& cfg)
{
    g_activeConfig = cfg;
}

bool LoadConfig(const std::wstring& path, Config& out)
{
    out = Config{};

    std::string text;
    if (!ReadFileBytes(path, text)) return false;

    // Strip UTF-8 BOM if present.
    if (text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        text.erase(0, 3);
    }

    std::string section;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) eol = text.size();

        std::string line = text.substr(pos, eol - pos);
        pos = eol + 1;

        if (!line.empty() && line.back() == '\r') line.pop_back();
        line = Trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;

        if (line.front() == '[' && line.back() == ']') {
            section = ToLower(Trim(line.substr(1, line.size() - 2)));
            continue;
        }

        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;

        const std::string key = ToLower(Trim(line.substr(0, eq)));
        std::string val = line.substr(eq + 1);
        const size_t inlineComment = val.find_first_of(";#");
        if (inlineComment != std::string::npos) val.resize(inlineComment);
        val = Trim(val);

        if (section == "general" || section.empty()) {
            if (key == "enabled") out.enabled = ParseBool(val, out.enabled);
            else if (key == "loglevel") out.logLevel = std::clamp(ParseInt(val, out.logLevel), 0, 2);
            else if (key == "gpusceneparallelupload") out.gpuSceneParallelUpload = ParseBool(val, out.gpuSceneParallelUpload);
        } else if (section == "optional" || section == "optionaltweaks") {
            ParseOptionalKey(key, val, out);
        } else if (section == "render" || section == "fixes") {
            if (key == "gpusceneparallelupload") {
                out.gpuSceneParallelUpload = ParseBool(val, out.gpuSceneParallelUpload);
            } else if (key == "uploadmemorykeepframes") {
                out.uploadMemoryKeepFrames = std::clamp(ParseInt(val, out.uploadMemoryKeepFrames), 0, 3600);
            } else if (key == "uploadfastallocatorminpages") {
                out.uploadFastAllocatorMinPages = std::clamp(ParseInt(val, out.uploadFastAllocatorMinPages), 0, 128);
            } else if (key == "parallelnonwholesceneshadows") {
                out.parallelNonWholeSceneShadows = ParseBool(val, out.parallelNonWholeSceneShadows);
            } else if (key == "gpuasynccompute") {
                out.gpuAsyncCompute = ParseBool(val, out.gpuAsyncCompute);
            } else if (key == "customdepthfastclear") {
                out.customDepthFastClear = ParseBool(val, out.customDepthFastClear);
            } else if (key == "hzbocclusion") {
                out.hzbOcclusion = ParseBool(val, out.hzbOcclusion);
            } else if (key == "downsampledocclusionqueries") {
                out.downsampledOcclusionQueries = ParseBool(val, out.downsampledOcclusionQueries);
            } else if (key == "occlusionculllights") {
                out.occlusionCullLights = ParseBool(val, out.occlusionCullLights);
            } else if (key == "instanceocclusioncull") {
                out.instanceOcclusionCull = ParseBool(val, out.instanceOcclusionCull);
            } else if (key == "frustumspheretestfirst") {
                out.frustumSphereTestFirst = ParseBool(val, out.frustumSphereTestFirst);
            } else if (key == "lightcullingworkloadmode") {
                out.lightCullingWorkloadMode = std::clamp(ParseInt(val, out.lightCullingWorkloadMode), 0, 2);
            } else if (key == "nanitereservedresources") {
                out.naniteReservedResources = ParseBool(val, out.naniteReservedResources);
            } else if (key == "transientindirectargs") {
                out.transientIndirectArgs = ParseBool(val, out.transientIndirectArgs);
            } else if (key == "keepusedpsosincache" || key == "keepusedpsos") {
                out.keepUsedPsos = ParseBool(val, out.keepUsedPsos);
            } else if (key == "keepprecachedpsosincache" || key == "keepprecachedpsos") {
                out.keepPrecachedPsos = ParseBool(val, out.keepPrecachedPsos);
            } else if (key == "disabled3d12resourcelabels") {
                out.disableD3D12ResourceLabels = ParseBool(val, out.disableD3D12ResourceLabels);
            } else if (key == "parallelstreamingassets") {
                out.parallelStreamingAssets = ParseBool(val, out.parallelStreamingAssets);
            } else if (key == "parallelvtfeedback") {
                out.parallelVtFeedback = ParseBool(val, out.parallelVtFeedback);
            } else if (key == "adjusttexturepooltobudget") {
                out.adjustTexturePoolToBudget = ParseBool(val, out.adjustTexturePoolToBudget);
            } else if (key == "transientheapkeepmb") {
                out.transientHeapKeepMB = ParseVendorInt(val, -1, 1024, out.transientHeapKeepMB);
            } else {
                ParsePipelineKey(key, val, out);
            }
        } else if (section == "gpu") {
            if (key == "gpuasynccompute") {
                out.gpuAsyncCompute = ParseBool(val, out.gpuAsyncCompute);
            } else if (key == "customdepthfastclear") {
                out.customDepthFastClear = ParseBool(val, out.customDepthFastClear);
            } else if (key == "hzbocclusion") {
                out.hzbOcclusion = ParseBool(val, out.hzbOcclusion);
            } else if (key == "downsampledocclusionqueries") {
                out.downsampledOcclusionQueries = ParseBool(val, out.downsampledOcclusionQueries);
            } else if (key == "occlusionculllights") {
                out.occlusionCullLights = ParseBool(val, out.occlusionCullLights);
            } else if (key == "instanceocclusioncull") {
                out.instanceOcclusionCull = ParseBool(val, out.instanceOcclusionCull);
            } else if (key == "frustumspheretestfirst") {
                out.frustumSphereTestFirst = ParseBool(val, out.frustumSphereTestFirst);
            } else if (key == "lightcullingworkloadmode") {
                out.lightCullingWorkloadMode = std::clamp(ParseInt(val, out.lightCullingWorkloadMode), 0, 2);
            } else if (key == "nanitereservedresources") {
                out.naniteReservedResources = ParseBool(val, out.naniteReservedResources);
            } else if (key == "transientindirectargs") {
                out.transientIndirectArgs = ParseBool(val, out.transientIndirectArgs);
            } else if (key == "keepusedpsosincache" || key == "keepusedpsos") {
                out.keepUsedPsos = ParseBool(val, out.keepUsedPsos);
            } else if (key == "keepprecachedpsosincache" || key == "keepprecachedpsos") {
                out.keepPrecachedPsos = ParseBool(val, out.keepPrecachedPsos);
            } else if (key == "disabled3d12resourcelabels") {
                out.disableD3D12ResourceLabels = ParseBool(val, out.disableD3D12ResourceLabels);
            } else if (key == "parallelstreamingassets") {
                out.parallelStreamingAssets = ParseBool(val, out.parallelStreamingAssets);
            } else if (key == "parallelvtfeedback") {
                out.parallelVtFeedback = ParseBool(val, out.parallelVtFeedback);
            } else if (key == "adjusttexturepooltobudget") {
                out.adjustTexturePoolToBudget = ParseBool(val, out.adjustTexturePoolToBudget);
            } else if (key == "transientheapkeepmb") {
                out.transientHeapKeepMB = ParseVendorInt(val, -1, 1024, out.transientHeapKeepMB);
            } else {
                ParsePipelineKey(key, val, out);
            }
        } else if (section == "vram") {
            if (key == "nanitereservedresources") {
                out.naniteReservedResources = ParseBool(val, out.naniteReservedResources);
            } else if (key == "transientindirectargs") {
                out.transientIndirectArgs = ParseBool(val, out.transientIndirectArgs);
            } else if (key == "keepusedpsosincache" || key == "keepusedpsos") {
                out.keepUsedPsos = ParseBool(val, out.keepUsedPsos);
            } else if (key == "keepprecachedpsosincache" || key == "keepprecachedpsos") {
                out.keepPrecachedPsos = ParseBool(val, out.keepPrecachedPsos);
            } else if (key == "disabled3d12resourcelabels") {
                out.disableD3D12ResourceLabels = ParseBool(val, out.disableD3D12ResourceLabels);
            } else if (key == "parallelstreamingassets") {
                out.parallelStreamingAssets = ParseBool(val, out.parallelStreamingAssets);
            } else if (key == "parallelvtfeedback") {
                out.parallelVtFeedback = ParseBool(val, out.parallelVtFeedback);
            } else if (key == "adjusttexturepooltobudget") {
                out.adjustTexturePoolToBudget = ParseBool(val, out.adjustTexturePoolToBudget);
            } else if (key == "transientheapkeepmb") {
                out.transientHeapKeepMB = ParseVendorInt(val, -1, 1024, out.transientHeapKeepMB);
            }
        } else if (section == "pipeline") {
            ParsePipelineKey(key, val, out);
        } else if (section == "cpu") {
            if (key == "asynctickdispatch") {
                out.asyncTickDispatch = ParseBool(val, out.asyncTickDispatch);
            } else if (key == "asynctickcleanup") {
                out.asyncTickCleanup = ParseBool(val, out.asyncTickCleanup);
            } else if (key == "concurrenttickqueue") {
                out.concurrentTickQueue = ParseBool(val, out.concurrentTickQueue);
            } else if (key == "projdatacache") {
                out.projDataCache = ParseBool(val, out.projDataCache);
            } else if (key == "taskstealfastempty") {
                out.taskStealFastEmpty = ParseBool(val, out.taskStealFastEmpty);
            } else if (key == "workerspiniterations") {
                out.workerSpinIterations = std::clamp(ParseInt(val, out.workerSpinIterations), 0, 53);
            }
        } else if (section == "engine") {
            if (key == "allowbatchedticks") {
                out.allowBatchedTicks = ParseBool(val, out.allowBatchedTicks);
            } else if (key == "d3d12maxcommandsperlist") {
                out.d3d12MaxCommandsPerList = std::clamp(ParseInt(val, out.d3d12MaxCommandsPerList), 0, 100000);
            } else if (key == "d3d12outerocclusionquery") {
                out.d3d12OuterOcclusionQuery = ParseBool(val, out.d3d12OuterOcclusionQuery);
            } else if (key == "adaptiveaddtoworld") {
                out.adaptiveAddToWorld = ParseBool(val, out.adaptiveAddToWorld);
            } else if (key == "wpasyncstreamingupdate") {
                out.wpAsyncStreamingUpdate = ParseTriState(val, out.wpAsyncStreamingUpdate);
            } else if (key == "limittexturepooltovram") {
                out.limitTexturePoolToVram = ParseBool(val, out.limitTexturePoolToVram);
            } else {
                if (!ParseMemoryKey(key, val, out) && !ParseSubsystemsKey(key, val, out) &&
                    !ParseBatchStreamKey(key, val, out) && !ParseV110Key(key, val, out)) {
                    ParseV120Key(key, val, out);
                }
            }
        } else if (section == "streaming") {
            if (key == "streamregistergranularity") {
                out.streamRegisterGranularity = std::clamp(ParseInt(val, out.streamRegisterGranularity), 0, 10);
            } else if (key == "streamaddprimitivegranularity") {
                out.streamAddPrimitiveGranularity = std::clamp(ParseInt(val, out.streamAddPrimitiveGranularity), 0, 120);
            } else {
                ParseMemoryKey(key, val, out);
            }
        } else if (section == "memory") {
            ParseMemoryKey(key, val, out);
        } else if (section == "subsystems") {
            ParseSubsystemsKey(key, val, out);
        } else if (section == "batchstream") {
            ParseBatchStreamKey(key, val, out);
        } else if (section == "v110") {
            ParseV110Key(key, val, out);
        } else if (section == "v120") {
            ParseV120Key(key, val, out);
        } else if (section == "gc") {
            if (key == "gcdefermaxseconds") {
                out.gcDeferMaxSeconds = std::clamp(ParseInt(val, out.gcDeferMaxSeconds), 0, 60);
            }
        } else if (section == "diagnostics") {
            if (key == "hitchledger") out.hitchLedger = ParseBool(val, out.hitchLedger);
            else if (key == "hitchledgerms") out.hitchLedgerMs = std::clamp(ParseInt(val, out.hitchLedgerMs), 10, 2000);
        }
    }

    FILETIME ft{};
    if (GetWriteTime(path, ft)) {
        g_lastWriteTime = ft;
        g_hasLastWriteTime = true;
    }
    g_activeConfig = out;
    return true;
}

bool ReloadConfigIfChanged(const std::wstring& path, Config& out)
{
    FILETIME ft{};
    if (!GetWriteTime(path, ft)) return false;
    if (g_hasLastWriteTime && CompareFileTime(&ft, &g_lastWriteTime) == 0) return false;
    return LoadConfig(path, out);
}

}  // namespace s2pf

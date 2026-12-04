# Research & Binary Reconnaissance

Target binary: `Stalker2-Win64-Shipping.exe` (S.T.A.L.K.E.R. 2 v2.1.0, Steam `TimeDateStamp 0x2B1AEEBF`, `SizeOfImage 0xB954000`, `ImageBase 0x140000000`).

## 1. Confirmed UE5 CVar Anchors & Stock Defaults

Discovered via `python tools/scan_ue5_candidates.py` (`26/34` candidate strings present in `.rdata`) and verified with `dumpbin /disasm` + `.data` inspection:

| Area | CVar / Symbol | `.rdata` RVA | `.text` Reg Xref | Backing Data / Init | Stock Default | Notes |
|---|---|---|---|---|---|---|
| render | `d3d12.AllowPoolAllocateIndirectArgBuffers` | `0x95D33E8` | `exe+0x3CB8C55` | `data+0x9ED2B80` | `1` | Already enabled in stock |
| render | `d3d12.VRAMBufferPoolDefrag` | `0x979D4D8` | `exe+0x3CB8D19` | `data+0x9ED2B90` | `1` | Enabled in stock (must guard if RDG parallel translate is touched) |
| render | `d3d12.VRAMBufferPoolDefrag.MaxCopySizePerFrame` | `0x9818BA2` | `exe+0x3CB8D4A` | `data+0x9ED2B94` | `33554432` | 32 MiB/frame |
| render | `r.RDG.ParallelExecute` | `0x97C9F6A` | `exe+0x39C6B83` | `data+0x9ED2E00` | `2` | Enabled in stock (`PassMax=32` @ `data+0x9ED2E10`, `PassMin=1` @ `data+0x9ED2E20`) |
| render | `r.GPUScene.ParallelUpdate` | `0x97E1E9C` | `exe+0x3AE973C` | `TAutoConsoleVariable<int32>` @ `0xA1338A0` | `0` (`r14d`) | **Disabled in stock** (`mov [rdi], r14d`, `r14d=0` before `call 0x140B52996`) |
| render | `d3d12.FastAllocator.MinPagesToRetain` | `0x97298BE` | `exe+0x3CB8F95` | `data+0x9ED2BBC` | `5` | Read in `FD3D12FastAllocatorPagePool::Cleanup` (`exe+0x00196376` @ `exe+0x00196382`) |
| render | `r.ParallelShadowsNonWholeScene` | `0x980E3AC` | `exe+0x3B3D06C` | `TAutoConsoleVariable<int32>` @ `0x0A1A1898` | `0` (`r12d`) | RT reader `exe+0x002D367D`; all other `r.Parallel*` & `r.MeshDrawCommands.*` are already `1` |
| gpu | `Nanite.AsyncComputeCullBin`, `SceneDepthHZB`, `VSM.*`, `Lumen.*`, `Fog.*`, `VolumetricRT`, `DFShadow`, `CustomDepthFastClear`, `HZBOcclusion` | various | `exe+0x0306C014..` | `data+0x0A1293C8..` | `0` (`BSS` / `xor`) | 12 verified zero-loss GPU CVars (`6` `TcvBool` + `3` `TcvInt` + `3` `RefInt`), all with active `.text` readers; `StaticSeparate` & `SMRT.AdaptiveRayCount` already `1` in stock (now opt-in `0` by default) |
| gpu-cull | `r.DownsampledOcclusionQueries`, `r.OcclusionCullLights`, `r.InstanceCulling.OcclusionCull`, `r.Visibility.FrustumCull.UseSphereTestFirst`, `r.LightCulling.WorkloadDistributionMode` | `.rdata` | `exe+0x0105FC7F`, `0x0105FBEB`, `0x03B7B3C3`, `0x03B9AC31`, `0x03AF93C5` | `data+0x0A197CD8`, `0x0A19CFF8`, `0x0A14AEB8`, `0x0A19D608`, `0x0A14DB10` | `0` (`BSS` / `r15d` / `r14d`) | 5 Stage 1 culling/workload CVars (`RefInt`, 2× `RefBool`, 2× `TcvInt`), all with verified `.text` readers |
| gpu-vram | `r.Nanite.Streaming.ReservedResources`, `r.RDG.TransientAllocator.IndirectArgumentBuffers`, `D3D12.PSO.KeepUsedPSOsInLowLevelCache`, `D3D12.PSOPrecache.KeepLowLevel`, `d3d12.BindResourceLabels`, `r.Streaming.AllowParallelStreamingRenderAssets`, `r.VT.ParallelFeedbackTasks`, `D3D12.AdjustTexturePoolSizeBasedOnBudget` | `.rdata` | `exe+0x03A23E2F`, `0x039C6CB9`, `0x03CB9496`, `0x03CB9465`, `0x03CB98F0`, `0x03DA7E22`, `0x03B3065B`, `0x03CB9D72` | `data+0x0A2502E0`, `0x0A1E6F18`, `0x0A1C8CC0`, `0x0A1C8CA8`, `0x09ED2C08`, `0x0A25B8A0`, `0x0A1C31D8`, `0x0A1C9090` | `0` (`1` for `BindResourceLabels`) | 8 Stage 2 VRAM/memory/streaming CVars, all with verified `.text` readers; rejected `DynamicPageUploadBuffer` (shader slowdown risk), `RTUAVTextureVRAMPoolSize` (0 readers), `MeshCardsMergeInstances` (coarser Lumen GI) |
| gpu-pipe | `r.Lumen.RadianceCache.SortTraceTiles`, `r.SkinCache.RecomputeTangentsParallelDispatch`, `r.DistanceFields.MergeUpdateBounds`, `r.GPUScene.SortGeneratedNaniteInstances`, `r.Nanite.FastVisBufferClear`, `r.Shadow.Virtual.OnePassProjection.UseLightExtentToCollectShadowMaskBits`, `r.Shadow.Virtual.DynamicHZB`, `r.VolumetricCloud.RenderViews.UseExecutionFlowEarlyOut`, `r.HairStrands.Visibility.ComputeRaster.Culling`, `r.HairStrands.Visibility.TileCompaction`, `r.GTSyncType`, `r.FidelityFX.FI.AllowAsyncWorkloads` | `.rdata` | `exe+0x03C53A70`, `0x03AC4692`, `0x03AE8F9A`, `0x03AE9841`, `0x03AE61E5`, `0x03CB171C`, `0x03CB005E`, `0x03A8287B`, `0x03C3A139`, `0x03C3A4DC`, `0x03B81E94`, `0x03B7F709` | `data+0x0A154030`, `0x0A22EED4`, `0x0A131C48`, `0x0A133928`, `0x0A1755D0`, `0x0A1B9070`, `0x0A1B6530`, `0x0A1BBA38`, `0x0A13CFA0`, `0x0A13D128`, `0x0A25DE78`, `0x0B1853F8` | `0` (`1` for `FastVisBufferClear`) | 12 Stage 3 pipeline/shader/pacing CVars (10 active zero-loss + 2 opt-in `GTSyncType` / `FI.AllowAsyncWorkloads`), all with verified `.text` readers |
| engine-tw | `tick.AllowBatchedTicks`, `D3D12.MaxCommandsPerCommandList`, `D3D12.InsertOuterOcclusionQuery`, `s.AdaptiveAddToWorld.Enabled`, `wp.Runtime.UpdateStreaming.EnableAsyncUpdate`, `r.Streaming.LimitPoolSizeToVRAM` | `.rdata` | `exe+0x0331C8DD`, `0x03CB905E`, `0x03CB94C7`, `0x03BC518F`, `0x03DB447B`, `0x03DA9466` | `data+0x0A25CE68`, `0x09ED2BDC`, `0x0A1C8CDC`, `0x0A261680`, `0x0A2639D0`, `0x0A25BF58` | `0` (`10000` for `MaxCommands`) | 6 Stage 4 `Engine.ini`-derived CVars (3 active: `AllowBatchedTicks`, `MaxCommandsPerCommandList`, `InsertOuterOcclusionQuery`; 3 opt-in: `AdaptiveAddToWorld`, `EnableAsyncUpdate`, `LimitPoolSizeToVRAM`), all with verified `.text` readers |
| ram-io | `s.IoDispatcherCacheSizeMB`, `s.IoDispatcherBufferMemoryMB`, `s.IoDispatcherDecompressionWorkerCount`, `r.SceneRenderTargetResizeMethod`, `D3D12.UseUpdateTexture3DComputeShader`, `Slate.EnableGlobalInvalidation` | `.rdata` | `exe+0x03B31284`, `0x03B31222`, `0x03B31253`, `0x03B9A3DA`, `0x03CB9DA6`, `0x03B6825E` | `data+0x0A1169D8`, `0x09ED213C`, `0x09ED2140`, `0x0A19D290`, `0x0A1C90B8`, `0x0A0EC5B0` | `0` (`8` Buf, `4` Workers) | 6 Stage 6 RAM/IoStore/RT/UI CVars (3 active: auto `IoDispatcher` RAM cache/buffer + `r.SceneRenderTargetResizeMethod=2`; 3 opt-in `0`: `DecompressionWorkerCount`, `UseUpdateTexture3DComputeShader`, `Slate.EnableGlobalInvalidation`), all with verified `.text` readers |
| subsys | Stage 7A (16 active) + 7B (6 opt-in): `r.Lighting.ShadingModelSorting.UseForBatchedLights`, `r.VolumetricCloud.EmptySpaceSkipping`, `r.CloudDefaultTexturesNoFastClear`, `r.ApproximateOcclusionQueries`, `r.Water.WaterMesh.OcclusionCulling`, `r.MorphTarget.SkipLODsWithoutMorphData`, `r.DistanceFields.ParallelUpdate`, `au.DisableParallelSourceProcessing`, `gsc.Misc.ParticlePooling.ForceEnable`, `r.Emitter.FastPoolEnable`, `p.Chaos.*`, `grass.GrassMap.UseAsyncFetch`, `Slate.*`, `r.Visibility.FrustumCull.UseOctree`, `LevelStreaming.AsyncRegisterLevelContext.Enabled`, `p.Chaos.EnableAsyncInitBody`, `gc.AllowIncrementalReachability`, `tick.DoAsyncEndOfFrameTasks`, `D3D12.PSO.DriverOptimizedDiskCache` | `.rdata` | `exe+0x03AF9B40..0x03D3F496` | `data+0x0A0B9A48..0x0B157128` | `0` (`1` for `CloudNoFastClear`, `au.DisableParallel`) | 22 binary-verified Stage 7 subsystem CVars (`16` active zero-loss 7A + `6` opt-in `0` experimental 7B), covering `RefInt`/`RefBool`/`RefFloat`/`TcvInt`/`TcvBool` with verified ctors & `.text` readers |
| batch-io | Stage 8 (14 active + 1 opt-in): `FX.BatchAsync`, `FX.BatchAsyncBatchSize`, `FX.EarlyScheduleAsync`, `fx.Niagara.SystemSimulation.TickBatchSize`, `fx.ParticleManagerAsyncBatchSize`, `r.Visibility.FrustumCull.NumPrimitivesPerTask`, `r.LumenScene.PrimitivesPerTask`, `r.LumenScene.MeshCardsPerTask`, `r.PostProcessing.PreferCompute`, `r.Streaming.AmortizeCPUToGPUCopy`, `r.ShaderCodeLibrary.AsyncIOAllowDontCache`, `pakcache.UseNewTrim`, `s.ProcessPrestreamingRequests`, `s.MaxPrecacheRequestsInFlight`, `r.Shadow.CSMCaching` | `.rdata` | `exe+0x03A89657..0x03DF4FD4` | `data+0x09ED18E8..0x0A25BA10` | `0` (`32`/`4`/`8`/`128`/`128`/`2` batches) | 15 binary-verified Stage 8 batching & I/O CVars (`14` active zero-loss + `1` opt-in `0` `r.Shadow.CSMCaching`), covering `RefInt`/`TcvInt` with verified ctors & `.text` readers |
| cpu | `tick.AllowAsyncTickDispatch`, `Cleanup`, `ConcurrentTickQueue` | `0x977C230..` | `exe+0x0331C948..` | `data+0x0A25CE98..CEB8` | `0` (`r15d`) | Read in `FTickTaskSequencer::ReleaseTickGroup` (`exe+0x0004940C`, 47.1% inclusive GT); `tick.AllowAsyncComponentTicks` is already `1` |
| physics | `p.MaxPayloadSize` | `0x97BDD90` | `exe+0x3BF74BE` | `0x0A10AC40` | `n/a` | **Rejected:** 0 `.text` readers in shipping build |
| gc | `gc.TimeBetweenPurgingPendingKillObjects` | `0x95B5A28` | `exe+0x3B8212F` | `data+0x9ED3F18` | `60.0` (float) | Standard 60s GC interval; `UEngine::ConditionalCollectGarbage` (`exe+0x0068D96C`, caller `exe+0x02581C10`, `GEngine` `data+0xA25E5E0`, offsets `+0x0ED0/+0x0ED4/+0x0ED5`) |
| streaming | `s.UseBackgroundLevelStreaming` | `0x978EE12` | `exe+0x3D61219` | `data+0x9ED3560` | `1` | Enabled in stock |
| streaming | `s.AsyncLoadingTimeLimit` | `0x957EA34` | `exe+0x3D6124B` | `data+0x9ED3564` | `15.0` (float) | 15 ms async loading budget |
| streaming | `s.LevelStreamingActorsUpdateTimeLimit` | `0x957EBD2` | `exe+0x3D612E1` | `data+0x9ED3570` | `5.0` (float) | 5 ms actor update budget |
| streaming | `s.UnregisterComponentsTimeLimit` | `0x957E950` | `exe+0x3D61345` | `data+0x9ED3580` | `1.0` (float) | 1 ms component unregister budget |
| streaming | `s.LevelStreamingComponentsRegistrationGranularity` | `0x950D54C` | `exe+0x3D61377` | `data+0x9ED3578` | `10` | 10 components/slice |
| streaming | `s.LevelStreamingComponentsUnregistrationGranularity` | `0x950D4E4` | `exe+0x3D6143F` | `data+0x9ED3574` | `120` | 120 components/slice |

Additional confirmed `.rdata` anchors (to inspect once CPU traces confirm hotspots):
- `D3D12.MaxCommandsPerCommandList` (`0x9554BE0` -> `exe+0x3CB905E`)
- `r.OneFrameThreadLag` (`0x979EAC0` -> `exe+0x3B81E67`)
- `r.CreateShadersOnLoad` (`0x98BF15E` -> `exe+0x39B2056`)
- `gc.IncrementalBeginDestroyEnabled` (`0x98B015E` -> `exe+0x105E8CF`)
- `gc.CreateGCClusters` (`0x95C5BB2` -> `exe+0x1029A70`)
- `LevelStreaming.ShouldReuseUnloadedButStillAroundLevels` (`0x95EABAA` -> `exe+0x3B69E2A`)
- `p.Chaos.Solver.Deterministic` (`0x98E2D9A` -> `exe+0x3BFC280`)
- `a.ParallelAnimEvaluation` (`0x9712042` -> `exe+0x3D5BE2D`), `a.ParallelAnimUpdate` (`0x97E1CCA` -> `exe+0x3D5BE63`), `a.URO.Enable` (`0x982F0D4`)
- `r.LumenScene.SurfaceCache.CardCaptureRefreshFraction` (`0x970C880` -> `exe+0x3C6947B`)
- `r.Nanite.Streaming.Async` (`0x98E2570` -> `exe+0x3A23957`)
- `EnumDisplaySettingsW` (`0x9C3B8F6`)

## 2. Stage 2 Candidate Shortlist (Pending CPU Profiling & A/B Verification)
1. **CPU Hotspot Profiling First (`tools/Profile-CPU.ps1`):** capture a 25s WPR CPU trace in a CPU-heavy hub (Zalissya / Rostok) and traversal hitches to identify top actual main-thread / render-thread / GC / streaming functions in S.T.A.L.K.E.R. 2.
2. **Low-risk UE5 render candidate (`r.GPUScene.ParallelUpdate`):** verified `0` in stock; investigate readers of `0x14A1338A0` and thread-safety in UE 5.1.1's `FGPUScene::Update` before enabling.
3. **GC / Streaming hitch candidates:** `gc.TimeBetweenPurgingPendingKillObjects` / GC timing & `s.UnregisterComponentsTimeLimit` / `StreamOutEndPlaySlice`-style frame-budget slicing if WPR shows GC or level-streaming hitches.
4. **Already handled by stock S.T.A.L.K.E.R. 2 (skip):** `d3d12.AllowPoolAllocateIndirectArgBuffers=1` and `r.RDG.ParallelExecute=2` are already enabled out of the box.

## 3. Real CPU Profile Findings (`hub_trace` v2.1.0)

Captured via `tools/Bench-Measure.ps1` and `tools/Profile-CPU.ps1` on Steam v2.1.0 (`PID 10168`) and analyzed with `tools/analyze_etl.py`:

### PresentMon Baseline
- **Ultra + FSR 3.1.6 + FSR FG (`stock_hub_20261127_114524.csv`, `114615.csv`):**
  - Avg FPS `33.9–35.4`, Median `37.4`, 1% Low `13.2`, 0.1% Low `5.7–6.2`, Max FrameTime `192.6–222.5 ms`.
  - Two distinct stutter modes:
    1. **141–222 ms pure-CPU stalls** (`CPUBusy = 141–222 ms`, `CPUWait = 0.3 ms`).
    2. **76–83 ms FSR FG pacing stalls** (`CPUBusy ~28 ms`, `CPUWait ~50 ms`, `GPUBusy ~28 ms`, 60–87 occurrences / 30s).
- **Ultra native (no FSR / FG, `stock_hub_20261127_115001.csv`):** Avg `3.7 FPS`, `GPUBusy = 268.9 ms` (VRAM/GPU-bound).

### ETW CPU Breakdown (`hub_trace_20261127_114706.etl`, 302,842 samples / 199,114 matched stacks; `115107.etl`, 78,988 samples / 51,296 matched stacks)
- **Thread distribution (FSR+FG):** `RHIThread` `15.11%` (47.1% `ntdll.dll` from `ZwDelayExecution` + `RtlQueryPerformanceCounter` inside `FD3D12Viewport::PresentInternal` `exe+0x01E6DFE`), `AMD FSR Interpolation/Presenter` `13.37%`, `GameThread` `4.61%`, `Foreground Worker #0/#1` `8.06%`, `RenderThread 0` `3.10%`, `Background Worker #*` (~2.3% each).
- **`RenderThread 0` top verified `.pdata` hotspots:**
  - `exe+0x22EED30..0x22FD7E8` (**11.4% inclusive** of `RenderThread 0`) — `UpdateGPUScene` (`AddPrimitiveSceneInfos`, `UpdatePrimitiveInstances`, `UpdatePrimitiveTransform`, `RemovePrimitiveSceneInfos`) + `FRDGBuilder::AddCommandListSetupTask`. Directly tied to `r.GPUScene.ParallelUpdate = 0` in stock!
  - `exe+0x24758D6..0x247FE05` (**5.4% self**) — HairStrands / Groom / SkinCache (`Hair.Transient.ClusterAABBs`, `r.SkinCache.Mode`, reads CVar `data+0x9ED4808`).
  - `exe+0x205DA14..0x20695E8` (**3.6% self**) — `FRDGBuilder::AddSetupTask` / `AddCommandListSetupTask` (`RenderGraphBuilder.cpp`).
  - `exe+0x02403AE..0x024ADCD` (**32.4% inclusive**) — `FDeferredShadingSceneRenderer::Render`.
- **`GameThread` top verified `.pdata` hotspots:**
  - `exe+0x22B9D72..0x22BF6DE` (**3.9% self**, #1 in both traces) — `FSceneView` / AutoExposure / Streamline tagging (`r.DefaultFeature.AutoExposure.*`, `slforcetagging`, `CameraPen`).
  - `exe+0x258108E..0x2583E4D` (**55.9% inclusive**) — `UWorld::Tick` (`WorldTickMisc`).
  - `exe+0x245481E` — top `GameThread` caller into `ntdll.dll` (`ZwWaitForSingleObject` / critical sections).
- **`Foreground Worker #0` / `IoService`:**
  - `exe+0x2611E3C` (**7.4% self** on Foreground Worker #0) — UE5 task-scheduler `rdtsc + pause` spin-wait (`53` iterations).
  - `IoService` (`TID 5528`, 1.75% proc): 96.2% `[kernel]` + `ZwReadFile` (`exe+0x21C7A2C`).

### Prioritized Stage 2 Action Plan
1. **Fix #1 — `GpuSceneParallelUpdate` (`r.GPUScene.ParallelUpdate = 1`):** `UpdateGPUScene` (`exe+0x22EED30`) is 11.4% of `RenderThread 0` and `r.GPUScene.ParallelUpdate` is `0` in stock (`exe+0x3AE973C`). Inspect `0x22EED30` and `0x14A1338A0` usage to verify UE 5.1.1 thread safety, implement toggleable CVar fix + `selftest`, and A/B benchmark.
2. **Fix #2 — `HitchLedger` diagnostic + `GameThread` stall investigation (`exe+0x245481E`, `exe+0x22B9D72`):** log exact subsystem/frame duration on >33 ms / >100 ms `GameThread` stalls to catch the 141–222 ms CPU spikes.
3. **Fix #3 — `UploadMemoryKeep` (`FD3D12Adapter::EndFrame` `exe+0x00035CBA` & `d3d12.FastAllocator.MinPagesToRetain` `data+0x9ED2BBC`):** extends upload-heap and fast-allocator page retention from `20/20/10` frames / `5` pages to `600` frames / `32` pages (system RAM only, 0 VRAM impact) to eliminate repeated `CreateCommittedResource` and critical-section churn during streaming and UI bursts. Also inspect `exe+0x2611E3C` worker spin-wait (`53` iters) and `Hair/SkinCache` overhead.

## 4. Post-Stage-4 ETW CPU Profile (`stage5_cpu` Traces, Fix #1–#10 Active)

Captured three 25s WPR ETW CPU traces on Steam v2.1.0 with Fix #1–#10 active (`GameThreadSyncType=1`, `WpAsyncStreamingUpdate=1`):
`stage5_cpu_20261129_041025.etl` (`337,694` samples / `209,718` matched stacks), `041133.etl` (`355,063` / `202,446`), and `041244.etl` (`380,808` / `223,931`).

### Key Shifts vs Stock `hub_trace`
- **`RHIThread`:** dropped from `15.11%` proc (`47.1%` in `ntdll.dll`) to **`7.96–9.68%`** (`29.4–32.6%` in `ntdll.dll`).
- **`UpdateGPUScene` (`exe+0x22EED30`):** dropped from `11.4%` to **`7.8–9.0%` inclusive** of `RenderThread 0` (`1.7–2.1%` self).
- **Unavoidable / external runtime share:** `AMD FSR Interpolation / Presenter` (`~17–19%` proc incl. QPC), `RDG::AddSetupTask` (`11.9–12.4%` RT), `RT_Huffman_259CC0C` (`5.8–6.6%` RT), `Hair/SkinCache` (`5.3–6.1%` RT), `ScenarioManager` (`3.0–3.1%` GT), `Physics SyncBodies` (`1.9–2.0%` GT), `BackgroundThreadPool #0` Oodle (`3.8–6.1%`), `UE4SS.dll` (`0.04–0.07%`).

### Verified Stage 5 Binary Hook Findings (`5A + 5B + 5C`)
1. **Fix #11 (5A) — `ProjDataCache` (`[proj-cache]`, `src/cpu/proj_data_cache.cpp`):**
   - `ULocalPlayer::GetProjectionData` (`exe+0x22B9D72`, `22,892` B) is **`6.22–6.59%` inclusive** of `GameThread` (`3.7–4.7%` self — #1 GT self hotspot), with `51%` of its body spent in two `FSceneViewExtensions::GatherActiveExtensions` loops (`+0x1200`, `+0x2600`) doing TArray allocations and `5×` `LOCK` refcount ops per extension.
   - Over `94%` (`~95%` in GT stacks) of calls originate from a single call site inside GSC's `UPrimitiveComponent::WasRecentlyRendered` (`exe+0x215C8C4`, call at `exe+0x215D3BB` via `FF 90 78 03 00 00`).
   - Hooks `exe+0x215D3BB` with a thread-local per-frame cache keyed on `(GFrameCounter data+0x09FD16E0, LocalPlayer, Viewport, StereoViewIndex, ViewportRect +0x98..+0xA7, LocalPlayerRect +0x80..+0x9F, PlayerController +0x30, CameraManager +0x368, CameraCachePrivate.POV +0x17C0 [0x78 B])`, bypassing on `CachedViewLocalPlayer`/`CachedViewFlag` (`data+0x0A23A4A8`/`0x0A23A4E8`) or custom `GetCameraCacheView` overrides, and copying the exact `0x158`-byte `FSceneViewProjectionData` POD span.
2. **Fix #12 (5B) — `TaskStealFast` (`[task-steal]`, `src/cpu/task_steal_fix.cpp`):**
   - `LowLevelTasks::FQueueRegistry::DequeueSteal` (`exe+0x2546242`, called uniquely at `WorkerLoop` `exe+0x31A91B2`) consumes **`5.97–6.46%` inclusive of the entire process** (`4.25%` self + **`2.00–2.15%`** inside `ntdll!RtlQueryPerformanceCounter`).
   - Inside its double loop over queues × priorities, stock code unconditionally calls `QueryPerformanceCounter`, converts to `double ms`, and queries TLS + vtable for `TaskGraph.MaxStealTime` on **every empty queue** before seeing `task == nullptr` and discarding the timing.
   - Atomically hooks `exe+0x31A91B3` (`PatchBytesAtomicInAlignedQword`) to perform a lockless zero-QPC peek across `(reg+0x7A00)` queues × `(bIsBg ? 5 : 2)` rings (stride `0x20100`, head `+0x80`, slots `+0x100`), delegating to stock `DequeueSteal` immediately if any ring slot is non-null or concurrent-head-changed, and fast-returning `0` after resetting `localQueue + 0xA0558 = 0x00000000FFFFFFFF` when all queues are empty.
3. **Fix #13 (5C) — `WorkerSpin` (`[worker-spin]`, `src/cpu/worker_spin.cpp`):**
   - `LowLevelTasks::FScheduler::TrySleep` (`exe+0x2611E3C`) is the **#1 self CPU hotspot process-wide** (`5.63–5.83%` inclusive, `5.04%` self across 2 FG + 18 BG workers), spinning `53` (`0x35`) outer loops of `rdtsc + pause` at `exe+0x2611F07..0x2611F1F`.
   - Atomically patches `(imm8, Jcc)` inside aligned qword `exe+0x2611F18` from `{0x35, 0x75 jne}` to `{WorkerSpinIterations, 0x72 jb}` (default `8`, `0` = stock `53`) so wrap-around is impossible even if a worker is already mid-spin.
4. **Inspected & Deliberately Skipped (`FMeshDrawCommand::SubmitDraw`):**
   - `exe+0x2D8F8C8` (`3.07–3.58%` process-wide; `~2.65%` in `ntdll!AcquireSRWLockShared` / `ReleaseSRWLockShared` on PSO table `SRWLOCK` `data+0x0A173960`). All 17 `.text` xrefs were audited; 4 sites (`0x20CB866`, `0x25DC4DA`, `0x4CFE68E`, `0x4CFE962`) acquire the lock **exclusively** for live PSO insertion, so eliding the lock risks use-after-free / crash during shader/PSO table growth.


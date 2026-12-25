# Stalker2PerfFix (`version.dll` / `Stalker2PerfFix.asi`)

Native Win64 C++20 performance, frame-pacing, and stutter-reduction DLL/ASI mod for **S.T.A.L.K.E.R. 2: Heart of Chornobyl** (custom Unreal Engine 5.5.4; **Steam `Win64`** and **Xbox / MS Store `WinGDK`**).

Built around one strict rule: **same image, same gameplay** — every enabled optimization preserves stock visuals, lighting, LODs, foliage, draw distance, and gameplay semantics.

---

## Key Features

- **71 active zero-loss optimizations** (+ 32 optional opt-in switches in [Stalker2PerfFix.ini](src/Stalker2PerfFix/Stalker2PerfFix.ini), with all user-facing optional & vendor-auto tweaks grouped cleanly under `[Optional]` right at the top of the INI) — 67 universal active + 4 GPU-vendor auto-tuned (`-1` auto: ON on AMD, OFF on NVIDIA/Intel/other via safe DXGI VendorId detection) across D3D12 (compute 3D texture updates, half-res depth fast clear), GPU culling/pipeline, Nanite shading binning (`NaniteBinningTechnique=1`), async ticks, elevated IoDispatcher async decompression (`IoDispatcherTaskPriority=1`), async navigation, and World Partition streaming task priorities, SIMD Chaos AABB transforms, busy-frame GC deferral, streaming granularity, auto-tiered RAM IoDispatcher cache, subsystem threading, and FX/Lumen batching.
- **Four platform packages — Steam (`Win64`) & Xbox / MS Store (`WinGDK`):**
  - **Main (`version.dll` proxy):** no external mod loaders required — forwards all 17 exports to `System32\version.dll`.
  - **Dedicated ASI (`Stalker2PerfFix.asi`):** zero-export pure plugin (`KERNEL32.dll` only) for **OptiScaler**, **OptiScaler forks**, or **Ultimate ASI Loader** when another mod already occupies `version.dll` (e.g., *Environment Bullet Ricochets* or a Frame Generation `version.dll` proxy).
- **Version-independent fail-safe signature scanning:** dynamically locates every CVar, struct offset, and hook in `.text` / `.rdata` / `.data` via byte signatures rather than hardcoded offsets — automatically adapts across game hotfixes (verified on Steam `0xB3C6C8B4` / `SizeOfImage 0xB95C000`, Steam v2.1.0 `0x2B1AEEBF` / `0xB954000`, Steam v2.1.5 `0x8BC4E2C8` / `0xB93C000`, and Xbox / MS Store WinGDK `0xBCFCD877` / `0xAD8C000`). Any mismatch disables that single fix cleanly with a log entry.
- **Clean sibling mod coexistence & duplicate-load guard:** never conflicts with **OptiScaler** (`dxgi.dll`), **S2AE** (`winmm.dll`), or **UE4SS** (`dwmapi.dll`), automatically yields if another `Engine.ini` or `.pak` mod overrides a tracked CVar, and safely skips double-initialization if both `version.dll` and `.asi` are accidentally installed.
- **Live 1-second INI hot-reload:** toggle `Enabled=0` or edit settings in `Stalker2PerfFix.ini` at any time without restarting the game.
- **Automatic GPU-vendor profiling & Linux/Proton compatible:** safe Loader-Lock-free DXGI VendorId detection logs your adapter (`[gpu]`) alongside OS/RAM/CPU telemetry (`[host]`) and auto-tunes 4 vendor-sensitive tweaks (ON on AMD, OFF on NVIDIA/Intel/other) across Windows and Steam Deck / Linux via `WINEDLLOVERRIDES`.
- **Also on Nexus Mods:** [Stalker2PerfFix on Nexus Mods](https://www.nexusmods.com/stalker2heartofchornobyl/mods/3471).

---

## Verified 30-Minute PresentMon v2 Benchmarks

Measured with **Intel PresentMon v2** on automated Zone traversal (`Run` & `Sweep` 30-minute benchmarks, candidate vs 60-minute stock `Enabled=0` baseline) at `1920×1080`, No V-Sync, FSR Quality + FSR Frame Generation ON, Light Shafts ON, Max View/Sim Distance & Max FOV (24-thread CPU + **AMD Radeon RX 580X 8 GB**):

### Baseline — Stock (`Enabled=0`) vs `v1.0.0` (`Run`, all 4 presets)

| Preset | Avg FPS | 1% Low FPS | 0.1% Low FPS | Frame Jitter `\|dFT\|` | Max FrameTime / Hitches | GPU / CPU Busy |
|---|---|---|---|---|---|---|
| **Low** | `61.13 -> 62.62` (**`+2.43%`**) | **`+10.29%`** | **`+6.20%`** | **`-14.20%`** | `>=33.3ms` **`-26.84%`**, `0` `>=50ms` | — |
| **Medium** | `57.53 -> 59.67` (**`+3.72%`**) | **`+8.94%`** | **`+5.78%`** | **`-15.51%`** | **`>=50ms`: `-100%` (`0`)** | GPU **`-3.60%`** |
| **High** | `51.99 -> 53.27` (**`+2.45%`**) | `+0.25%` | **`+1.77%`** | **`-11.01%`** | Max **`-16.58%`** (`59.27 ms`), `>=50ms` **`-26.53%`**, `0` `>=100ms` | — |
| **Ultra (`8 GB VRAM`)** | `39.99 -> 40.94` (**`+2.39%`**) | **`+3.58%`** | **`+3.97%`** | **`-6.74%`** | Max **`-15.78%`** (`93.77 ms`), `0` `>=100ms` (**`-100%`**) | — |

*Note: Subsequent release comparisons below track the **Medium** preset because it is the primary everyday playable preset on the test GPU (RX 580X 8 GB); every release is still verified across all 4 presets (`Low` / `Medium` / `High` / `Ultra`) before publishing (full multi-preset ledger in [docs/STATUS.md](docs/STATUS.md)).*

### Release Progression — `v1.0.0 -> v1.1.0` (`Medium` preset, 30-minute `Run` & `Sweep`)

| Benchmark | Avg FPS | 1% Low FPS | 0.1% Low FPS | P99 / Max FrameTime | `>=33.3ms` & `>=50ms` Hitches | CPU / GPU / DispLat |
|---|---|---|---|---|---|---|
| **Medium `Run`** *(traversal)* | `59.67 -> 59.56` (`-0.19%`, **`+3.52%`** vs Stock) | `30.70 -> 32.87` (**`+7.07%`**, **`+16.65%`** vs Stock) | `23.80 -> 23.74` (`-0.27%`, **`+5.49%`** vs Stock) | P99 `32.57 -> 30.42 ms` (**`-6.60%`**, **`-14.27%`** vs Stock); Max `49.41 -> 48.32 ms` (`-2.21%`, `-4.71%` vs Stock) | `>=33.3/m` `34.3 -> 31.1` (**`-9.43%`**, **`-17.52%`** vs Stock); `0` `>=50ms` & `0` `>=100ms` | CPU **`-0.59%`** (`-2.11%` vs Stock), GPU **`-3.43%`** vs Stock, DispLat **`-0.62%`** (`-2.16%` vs Stock) |
| **Medium `Sweep`** *(360° camera)* | `58.94 -> 60.10` (**`+1.97%`**, **`+1.92%`** vs Stock) | `37.85 -> 39.02` (**`+3.11%`**, **`+2.00%`** vs Stock) | `23.52 -> 25.13` (**`+6.85%`**, **`+3.65%`** vs Stock) | Max `48.92 -> 47.00 ms` (**`-3.94%`**) | `>=33.3/m` `13.0 -> 6.4` (**`-50.90%`**, **`-15.42%`** vs Stock); `0` `>=50ms` & `0` `>=100ms` | CPU **`-2.77%`**, GPU **`-1.89%`**, DispLat **`-2.82%`** |

### Release Progression — `v1.1.0 -> v1.2.0` (`Medium` preset, `1920×1080`, FSR Quality + FSR FG ON + Allow Async, NVIDIA Reflex ON+Boost, **NVIDIA GeForce GTX 1660 Ti 6 GB**, 30-minute `Run` & `Sweep`)

| Benchmark | Avg FPS | 1% Low FPS | 0.1% Low FPS | Frame Jitter `\|dFT\|` & Spikes `>=18ms/m` | Max FrameTime & Hitches | CPU / GPU / DispLat |
|---|---|---|---|---|---|---|
| **Medium `Run`** *(traversal)* | `94.15 -> 95.58` (**`+1.52%`**, **`+1.74%`** vs Stock) | `61.32 -> 73.88` (**`+20.48%`**) | `42.23 -> 56.10` (**`+32.84%`**) | `\|dFT\|` `0.961 -> 0.652 ms` (**`-32.2%`**); `>=18ms/m` `32.87 -> 5.17` (**`-84.3%`**) | Max **`40.0 ms`** (**`-42.6%`** vs Stock `69.7 ms`); **`0`** `>=50ms` & `>=100ms` (**`-100%`** vs Stock) | CPU **`-1.88%`**, GPU **`-1.82%`**, DispLat **`-1.71%`** vs Stock |
| **Medium `Sweep`** *(360° camera)* | `94.96 -> 94.68` (`-0.29%`, `+0.10%` vs Stock) | `74.86 -> 78.57` (**`+4.96%`**) | `53.46 -> 61.82` (**`+15.64%`**) | `\|dFT\|` `0.747 -> 0.603 ms` (**`-19.3%`**); `>=18ms/m` `7.47 -> 1.20` (**`-83.9%`**) | Max **`49.8 ms`** (`-3.17%` vs Stock `51.5 ms`); **`0`** `>=50ms` & `>=100ms` | — |

*On NVIDIA GPUs, the major jump from `v1.1.0 -> v1.2.0` comes from automatic GPU-vendor profiling disabling 4 AMD-tuned tweaks that conflicted with Reflex + FSR FG, plus adding `IoDispatcherTaskPriority=1` and `NaniteBinningTechnique=1` (reaching `97.13 Avg / 75.76 1% Low / 0 >=33.3ms` in clear 15m screening before weather/fog/rain in the 30m Run).*

*(Each optimization was isolated and A/B tested individually across 15+15m and 30+30m sweeps and runs; unsafe or regressive UE5 flags — including PSO warmup OOM traps, GC world-leak triggers, pacing regressions, and ghosting/shader-budget risks — were rejected or kept locked `0` by default.)*

---

## What It Optimizes

- **Render & D3D12 Pipeline:** Parallel `GPUScene` uploads, non-whole-scene parallel shadow setup, downsampled/instance/light occlusion culling, hardware `CustomDepth` fast clear, Nanite reserved resources, Nanite shading binning (`NaniteBinningTechnique=1`), RDG transient indirect args, removal of debug D3D12 resource labels (`d3d12.BindResourceLabels=0`), extended D3D12 upload ring retention (`20/20/10 -> 600` frames in system RAM), Distance Field bounds merging, Virtual Shadow Map light-extent mask, volumetric cloud early-out, hair compute culling/compaction, plus DXGI GPU-vendor auto-tuned (`-1` = AMD ON / NVIDIA & Intel OFF) SkinCache parallel tangents and `r.GTSyncType` frame pacing.
- **CPU Scheduling & Busy-Frame GC Deferral:** Async tick dispatch/cleanup, batched component ticks, DXGI GPU-vendor auto-tuned async World Partition streaming updates (`WpAsyncStreamingUpdate=-1`), elevated normal task priorities for async nav queries & World Partition streaming (`NavQueryPriority=1`, `WpAsyncStreamingPriority=1`), SIMD Chaos AABB transforms (`p.Chaos.AABBTransform.Optimized=1`), plus a `UEngine::ConditionalCollectGarbage` hook that defers periodic garbage collection off busy/spiking frames (up to 15s, respecting full-purge and >=88% RAM safety guards).
- **Streaming & Auto-Tiered RAM I/O:** Smoother level-streaming registration (`10 -> 2`) and primitive-addition (`120 -> 30`) slicing, auto-tiered IoDispatcher `.ucas` RAM cache (`128 / 64 / 0 MB` based on installed RAM) & read buffer (`32 / 16 / 8 MB`), elevated IoDispatcher async decompression task priority (`IoDispatcherTaskPriority=1`), grow-only scene render target resizing, D3D12 compute 3D texture updates (`D3D12.UseUpdateTexture3DComputeShader=1`), half-res depth fast clear (`r.HalfResDepthNoFastClear=0`), uncached shader-library async I/O, pre-streaming requests (`MaxPrecacheRequestsInFlight=8`), and new pakcache LRU trimming.
- **Subsystems & FX Batching:** Shading-model warp sorting, volumetric cloud empty-space skipping & fast clear, approximate & water-mesh occlusion culling, empty-LOD morph skipping, parallel Distance Fields & audio source processing, GSC/emitter particle pooling, Chaos leaf caching & culled-contact skipping, async grass-map fetch, Slate deferred render & invisible-world-widget culling, batched async FX/Niagara/LumenScene/frustum-culling tasks, plus DXGI GPU-vendor auto-tuned compute post-processing (`PostProcessingPreferCompute=-1`).
- **Diagnostics & Telemetry:** Restructured `[Optional]` section at the top of `Stalker2PerfFix.ini`, startup `[host]` (OS/Wine/Proton/RAM/CPU) & runtime `[gpu]` (Loader-Lock-safe DXGI adapter vendor/VRAM auto-profile) log lines, plus lightweight `Stalker2PerfFix-hitches.csv` frame-split logging (`world_tick_ms` vs `outside_ms` for frames >= 100 ms).

---

## Installation

Choose **either** Option 1 (`version.dll`) **or** Option 2 (`Stalker2PerfFix.asi`) and download the archive matching your platform — do not keep both installed at the same time (if both are present, a built-in guard disables the duplicate copy automatically).

**Your game binary folder (`<BinDir>`):**
- **Steam:** `<GameFolder>\Stalker2\Binaries\Win64\` (next to `Stalker2-Win64-Shipping.exe`)
- **Xbox / MS Store:** `C:\XboxGames\S.T.A.L.K.E.R. 2- Heart of Chornobyl\Content\Stalker2\Binaries\WinGDK\` (next to `Stalker2-WinGDK-Shipping.exe`)

### Updating from any older version
1. Close the game completely.
2. Overwrite **both** the mod binary (`version.dll` or `Stalker2PerfFix.asi`) **and** `Stalker2PerfFix.ini` with the files from the new archive so any newly added or promoted optimizations are enabled automatically.
3. *(Optional)* If you customized opt-in flags in `Stalker2PerfFix.ini`, back it up first and re-apply your tweaks afterward. If switching between `version.dll` and `Stalker2PerfFix.asi`, delete the old edition's binary first.

### Option 1 — Main Edition (`version.dll`) *(Recommended if no other mod uses `version.dll`)*
- **Vortex / MO2:** Install the Steam DLL (or Xbox DLL) archive directly (targets `Stalker2\Binaries\Win64\` on Steam or `Stalker2\Binaries\WinGDK\` under `Content\` on Xbox).
- **Manual:** Extract `version.dll` and `Stalker2PerfFix.ini` into `<BinDir>\`.
- **Linux / Steam Deck (Proton, Steam):**
  ```text
  WINEDLLOVERRIDES="version=n,b" %command%
  ```
  *(Add siblings to the same list if installed, e.g. `WINEDLLOVERRIDES="version,dxgi,winmm,dwmapi=n,b" %command%`.)*

### Option 2 — ASI Edition (`Stalker2PerfFix.asi`) *(For conflicts with other `version.dll` mods, e.g. Environment Bullet Ricochets or a Frame Generation `version.dll` proxy)*

> [!IMPORTANT]
> Do **not** append `-loadlate` to the filename (e.g. `Stalker2PerfFix-loadlate.asi`) — startup CVars require early injection before UE5 initializes the renderer and I/O dispatcher. Keep `Stalker2PerfFix.ini` in the same folder as `Stalker2PerfFix.asi` (or in `<BinDir>\` as a fallback).

#### Method A — Via OptiScaler & OptiScaler Forks (e.g. HelixSR / custom builds)
1. **Standard OptiScaler:** Place `Stalker2PerfFix.asi` and `Stalker2PerfFix.ini` in `<BinDir>\plugins\` (or install the Steam/Xbox ASI archive via Vortex / MO2).
2. **OptiScaler Forks (when `[Plugins] Path = auto` points to `.\OptiScaler\plugins\`):** Place `Stalker2PerfFix.asi` and `Stalker2PerfFix.ini` in `<BinDir>\OptiScaler\plugins\` (or whichever folder `Path` is set to in `OptiScaler.ini`).
3. Open `OptiScaler.ini` and under `[Plugins]` set:
   ```ini
   [Plugins]
   LoadAsiPlugins = true
   ```

#### Method B — Via Ultimate ASI Loader (x64) (No OptiScaler needed)
1. Keep the other mod's `version.dll` in `<BinDir>\`.
2. Download **Ultimate ASI Loader (x64)** (`dinput8-x64.zip` from ThirteenAG's GitHub), extract it into `<BinDir>\`, and rename it to **`dsound.dll`** (or **`winhttp.dll`** — avoids OptiScaler `dxgi.dll`, S2AE `winmm.dll`, and UE4SS `dwmapi.dll`).
3. Place `Stalker2PerfFix.asi` and `Stalker2PerfFix.ini` in `<BinDir>\plugins\` (or `scripts\` / `<BinDir>\`).
4. **Linux / Steam Deck (Proton, Steam):**
   ```text
   WINEDLLOVERRIDES="version,dsound=n,b" %command%
   ```

### Verify It Loaded
After launching the game, open `Stalker2PerfFix.log` next to your DLL/ASI (or in `<BinDir>\`) — you should see `Stalker2PerfFix vX.Y.Z initialized (proxy: version.dll)` or `(mode: asi)` along with your detected game build and loaded fixes.

*Important: Keep ONLY ONE edition (either `version.dll` OR `Stalker2PerfFix.asi`), and never add `-loadlate` to the `.asi` filename.*

---

## Optional Tweaks (`Stalker2PerfFix.ini`)

Every option is documented inside [Stalker2PerfFix.ini](src/Stalker2PerfFix/Stalker2PerfFix.ini):
- **GPU-vendor auto-tuned tweaks (`[Optional]` at top of INI):** `GameThreadSyncType=-1`, `SkinCacheParallelDispatch=-1`, `WpAsyncStreamingUpdate=-1`, `PostProcessingPreferCompute=-1` (auto-enabled on AMD, auto-disabled on NVIDIA / Intel / other via safe DXGI detection; set `0` or `1` to force, or `2` for SwapChain flip on `GameThreadSyncType`).
- **CPU-bound / Frame Gen OFF:** Set `ProjDataCache=1` under `[Optional]` (legacy `[CPU]` also supported; caches view projection queries at 99.5% hit rate and reduces CPU busy time by ~1.9%). Left `0` by default because FSR Frame Generation paces slightly tighter with it off when GPU-bound.
- **8 GB VRAM on High preset:** Test `AdjustTexturePoolToBudget=1` + `LimitTexturePoolToVram=1` under `[Optional]` (legacy `[VRAM]` / `[Engine]` also supported). Left `0` by default because it can cause texture eviction stalls on Ultra.
- **12+ GB VRAM GPUs only:** Try `TransientHeapKeepMB=128` (or `-1` auto for 256 MB on >=10 GB VRAM) under `[Optional]` to keep freed RHI transient heaps past 16-frame GC latency with a DXGI VRAM-budget hysteresis guard; leave `0` on 6–8 GB GPUs.
- **NVIDIA RTX DLSS ghosting (rain / dark areas / water):** Try `DlssAutoExposure=1` under `[Optional]` (`0`=stock untouched, `1`=force DLSS internal auto-exposure, `2`=force engine exposure `0`). Left `0` by default.
- **Disable hitch CSV logging:** Set `HitchLedger=0` under `[Optional]` (legacy `[Diagnostics]` also supported).

---

## Uninstallation

- **Main (`version.dll`):** Delete `version.dll`, `Stalker2PerfFix.ini`, `Stalker2PerfFix.log`, and `Stalker2PerfFix-hitches.csv` from `Stalker2\Binaries\Win64\` (Steam) or `Stalker2\Binaries\WinGDK\` (Xbox / MS Store).
- **ASI Edition (`Stalker2PerfFix.asi`):** Delete `Stalker2PerfFix.asi`, `Stalker2PerfFix.ini`, `Stalker2PerfFix.log`, and `Stalker2PerfFix-hitches.csv` from your `plugins\` (or `OptiScaler\plugins\`) folder inside `Win64\` or `WinGDK\`.
- Or temporarily disable everything live (without deleting files) by setting `Enabled=0` under `[General]` in `Stalker2PerfFix.ini`.

---

## Building From Source

Requires Windows x64, **Visual Studio 2022+ Build Tools** (`Desktop development with C++`), PowerShell 5.1+, and Python 3 (stdlib only).

```powershell
# Compile Release DLL + ASI (zero warnings /W4 /WX) and run full offline PE self-test suite (112 checks)
powershell -ExecutionPolicy Bypass -File src\Stalker2PerfFix\build.ps1 -SelfTest

# Verify all 191 byte patterns against tools/pattern-baseline.tsv
python tools\find_patterns.py

# Deploy version.dll + Stalker2PerfFix.ini to detected Steam installation (while game is closed)
powershell -ExecutionPolicy Bypass -File tools\Install-PerfFix.ps1

# Or deploy ASI edition to Win64\plugins\ (pass -AsiDir 'OptiScaler\plugins' for OptiScaler forks)
powershell -ExecutionPolicy Bypass -File tools\Install-PerfFix.ps1 -Asi
```

See [docs/fix-index.md](docs/fix-index.md), [docs/STATUS.md](docs/STATUS.md), and [docs/porting.md](docs/porting.md) for architecture details and benchmark methodology.

---

## Recommended Mod Authors & Mods

**Recommended mod authors:**
- [HunterPunk13](https://www.nexusmods.com/profile/HunterPunk13)
- [Zivaka](https://www.nexusmods.com/profile/Zivaka)

**Mods i use and recommend:**
- [S2AE - Achievements Enabler. QoL. Fixes.](https://www.nexusmods.com/stalker2heartofchornobyl/mods/1493)
- [Dust clouds removal (FPS boost) 2.0 UPDATE](https://www.nexusmods.com/stalker2heartofchornobyl/mods/2085)
- [HelixSR](https://github.com/lonewolf0622/HelixSR)

---

## Credits & References

- Architecture, signature-validation discipline, PresentMon/`HitchLedger` benchmarking methodology, and `GpuSceneParallelUpload` / `UploadMemoryKeep` / `GcPassAfterBusy` / `StreamGranularity` patterns were inspired by **[OblivionRemasteredPerformanceFix](https://github.com/LTSharpe/OblivionRemasteredPerformanceFix)** by LTSharpe.
- Xbox / MS Store (`WinGDK`) testing & log verification thanks to **dyeultralite45**.
- Benchmarked with **Intel PresentMon v2**.

---

## License

Licensed under the [MIT License](LICENSE).

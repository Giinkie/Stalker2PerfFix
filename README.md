# Stalker2PerfFix (`version.dll` / `Stalker2PerfFix.asi`)

Native Win64 C++20 performance, frame-pacing, and stutter-reduction DLL/ASI mod for **S.T.A.L.K.E.R. 2: Heart of Chornobyl** (v2.1.0, custom Unreal Engine 5.5.4).

Built around one strict rule: **same image, same gameplay** — every enabled optimization preserves stock visuals, lighting, LODs, and gameplay semantics.

---

## Key Features

- **Zero visual degradation by default** — activates **64 verified, zero-loss** UE 5.5.4 / D3D12 optimizations (plus 26 optional opt-in switches) disabled in the shipping executable.
- **Two drop-in editions (`v1.0.1`):**
  - **Main (`version.dll` proxy):** no external mod loaders required — forwards all 17 exports to `System32\version.dll`.
  - **Dedicated ASI (`Stalker2PerfFix.asi`):** zero-export pure plugin (`KERNEL32.dll` only) for **OptiScaler**, **OptiScaler forks**, or **Ultimate ASI Loader** when another mod already occupies `version.dll` (e.g., *Environment Bullet Ricochets*).
- **Fail-safe signature scanning** — locates every CVar, struct offset, and hook via `.text` / `.rdata` / `.data` byte patterns rather than fragile hardcoded offsets. Any mismatch disables that single fix cleanly with a log entry.
- **Clean sibling mod coexistence & duplicate-load guard** — never conflicts with **OptiScaler** (`dxgi.dll`), **S2AE** (`winmm.dll`), or **UE4SS** (`dwmapi.dll`), automatically yields if another `Engine.ini` or `.pak` mod sets a different value for a tracked CVar, and safely skips double-initialization if both `version.dll` and `.asi` are accidentally present.
- **Live 1-second INI hot-reload** — toggle `Enabled=0` or edit settings in `Stalker2PerfFix.ini` at any time without restarting the game.
- **Vendor-agnostic & Proton/Linux ready** — works on AMD, NVIDIA, and Intel GPUs on Windows, and on Linux/Steam Deck via `WINEDLLOVERRIDES`.

---

## Verified 30-Minute A/B Benchmarks

All measurements were captured with **Intel PresentMon v2** on real gameplay traversal (`30m` automated `Run` benchmark across the Zone, `1920×1080`, No V-Sync, FSR Quality + FSR Frame Generation ON, Light Shafts ON, Max View/Sim Distance, Max FOV) comparing **Stock (`Enabled=0`, 60 min baseline)** vs **Stalker2PerfFix `v1.0.0` (30 min)** on a 24-thread CPU + **AMD Radeon RX 580X (8 GB VRAM)**:

| Preset | Avg FPS | 1% Low FPS | 0.1% Low FPS | Frame Jitter `\|dFT\|` | Max FrameTime | `>=50 ms` / `>=100 ms` Hitches | GPU Busy |
|---|---|---|---|---|---|---|---|
| **Low** (`Run`) | `61.13 -> 62.62` (**`+2.43%`**) | `33.94 -> 37.43` (**`+10.29%`**) | `24.89 -> 26.43` (**`+6.20%`**) | **`-14.20%`** | `-14.87%` | `0 -> 0` `>=50ms` (`>=33.3ms` **`-26.84%`**) | `-2.60%` |
| **Medium** (`Run`) | `57.53 -> 59.67` (**`+3.72%`**) | `28.18 -> 30.70` (**`+8.94%`**) | `22.50 -> 23.80` (**`+5.78%`**) | **`-15.51%`** | `-2.56%` | `>=50ms`: **`-100%` (`0`)** | `-3.60%` |
| **High** (`Run`) | `51.99 -> 53.27` (**`+2.45%`**) | `23.19 -> 23.25` (`+0.25%`) | `19.25 -> 19.59` (**`+1.77%`**) | **`-11.01%`** | **`-16.58%`** (`59.27 ms`) | `>=50ms`: **`-26.53%`** (`0` `>=100ms`) | `-2.60%` |
| **Ultra** (`Run`, 8 GB VRAM) | `39.99 -> 40.94` (**`+2.39%`**) | `15.39 -> 15.94` (**`+3.58%`**) | `12.67 -> 13.18` (**`+3.97%`**) | **`-6.74%`** | **`-15.78%`** (`93.77 ms`) | `>=100ms`: **`-100%` (`0`)** | `-2.08%` |

*(Each stage was isolated and A/B tested individually; unsafe or regressive UE5 flags — including PSO warmup OOM traps, GC world-leak triggers, and pacing regressions — were caught and locked `0` by default.)*

---

## What It Optimizes

- **Render & D3D12 Pipeline:** Parallel `GPUScene` uploads, non-whole-scene parallel shadow setup, downsampled/instance/light occlusion culling, hardware `CustomDepth` fast clear, Nanite reserved resources, RDG transient indirect args, removal of debug D3D12 resource labels (`d3d12.BindResourceLabels=0`), extended D3D12 upload ring retention (`20/20/10 -> 600` frames in system RAM), SkinCache parallel tangents, Distance Field bounds merging, Virtual Shadow Map light-extent mask, volumetric cloud early-out, hair compute culling/compaction, and `r.GTSyncType=1` frame pacing.
- **CPU Scheduling & Busy-Frame GC Deferral:** Async tick dispatch/cleanup, batched component ticks, async World Partition streaming updates (`wp.Runtime.UpdateStreaming.EnableAsyncUpdate=1`), plus a `UEngine::ConditionalCollectGarbage` hook that defers periodic garbage collection off busy/spiking frames (up to 15s, respecting full-purge and >=88% RAM safety guards).
- **Streaming & Auto-Tiered RAM I/O:** Smoother level-streaming registration (`10 -> 2`) and primitive-addition (`120 -> 30`) slicing, auto-tiered IoDispatcher `.ucas` RAM cache (`128 / 64 / 0 MB` based on installed RAM) & read buffer (`32 / 16 / 8 MB`), grow-only scene render target resizing, uncached shader-library async I/O, pre-streaming requests (`MaxPrecacheRequestsInFlight=8`), and new pakcache LRU trimming.
- **Subsystems & FX Batching:** Shading-model warp sorting, volumetric cloud empty-space skipping & fast clear, approximate & water-mesh occlusion culling, empty-LOD morph skipping, parallel Distance Fields & audio source processing, GSC/emitter particle pooling, Chaos leaf caching & culled-contact skipping, async grass-map fetch, Slate deferred render & invisible-world-widget culling, plus batched async FX/Niagara/LumenScene/frustum-culling tasks and compute post-processing.
- **Diagnostics:** Lightweight `Stalker2PerfFix-hitches.csv` frame-split logger (`world_tick_ms` vs `outside_ms` for frames >= 100 ms).

---

## Installation

Choose **either** Option 1 (`version.dll`) **or** Option 2 (`Stalker2PerfFix.asi`) — do not keep both installed at the same time (if both are present, the second copy automatically logs a warning and disables itself).

### Option 1: Standard `version.dll` (Recommended if no other mod uses `version.dll`)

**Manual:**
1. Open your game binary folder:  
   `<GameFolder>\Stalker2\Binaries\Win64\` (next to `Stalker2-Win64-Shipping.exe`)
2. Extract `version.dll` and `Stalker2PerfFix.ini` from `Stalker2PerfFix_v1.0.1.zip` into that `Win64` folder.

**Vortex / Mod Organizer 2:**
- Install `Stalker2PerfFix_v1.0.1.zip` directly — the archive root is already structured as `Stalker2\Binaries\Win64\`.

**Linux / Steam Deck (Proton / Wine):**
```text
WINEDLLOVERRIDES="version=n,b" %command%
```
*(Add siblings to the same list if installed, e.g. `WINEDLLOVERRIDES="version,dxgi,winmm,dwmapi=n,b" %command%`.)*

---

### Option 2: ASI Edition (`Stalker2PerfFix.asi`) — for `version.dll` conflicts

Use `Stalker2PerfFix_ASI_v1.0.1.zip` if another mod already uses `version.dll` (such as *Environment Bullet Ricochets*). Keep `Stalker2PerfFix.ini` in the same folder as `Stalker2PerfFix.asi` (or in `Win64\` — ASI mode also checks `Win64\Stalker2PerfFix.ini` as a fallback).

> [!IMPORTANT]
> Do **not** rename the file with `-loadlate` (e.g. `Stalker2PerfFix-loadlate.asi`). Startup-only optimizations (such as Nanite Reserved Resources and IoDispatcher cache/buffer sizing) must initialize before UE5 starts the renderer and I/O dispatcher.

#### Method A — Via OptiScaler & OptiScaler Forks
1. **Where to put `Stalker2PerfFix.asi` + `Stalker2PerfFix.ini`:**
   - **Standard OptiScaler:** place both files in `<GameFolder>\Stalker2\Binaries\Win64\plugins\` *(you can install `Stalker2PerfFix_ASI_v1.0.1.zip` directly via Vortex / MO2 for this path)*.
   - **OptiScaler forks / custom `OptiDllPath` builds (e.g. HelixSR / fork builds where `[Plugins] Path = auto` defaults to `.\OptiScaler\plugins\`):** place both files in `<GameFolder>\Stalker2\Binaries\Win64\OptiScaler\plugins\` (next to `OptiPatcher.asi` if present, or whichever folder `[Plugins] -> Path` points to in `OptiScaler.ini`).
2. **Enable ASI loading in `OptiScaler.ini`:**
   ```ini
   [Plugins]
   LoadAsiPlugins = true
   ```

#### Method B — Via Ultimate ASI Loader (x64) (No OptiScaler required)
1. Keep the other mod's `version.dll` in `<GameFolder>\Stalker2\Binaries\Win64\`.
2. Download **Ultimate ASI Loader (x64)** (`dinput8-x64.zip` from ThirteenAG's GitHub), extract it into `<GameFolder>\Stalker2\Binaries\Win64\`, and rename the loader DLL to **`dsound.dll`** (or **`winhttp.dll`** — both are direct game imports and avoid **OptiScaler** `dxgi.dll`, **S2AE** `winmm.dll`, and **UE4SS** `dwmapi.dll`).
3. Place `Stalker2PerfFix.asi` and `Stalker2PerfFix.ini` in `<GameFolder>\Stalker2\Binaries\Win64\plugins\` (or `Win64\scripts\`, or directly in `Win64\`).
4. **Linux / Steam Deck (Proton):**
   ```text
   WINEDLLOVERRIDES="version,dsound=n,b" %command%
   ```

### Verify It Loaded
After launching the game, open `Stalker2PerfFix.log` next to your DLL/ASI (or in `Win64\`). You should see:
- Main edition: `[core] Stalker2PerfFix v1.0.1 initialized (proxy: version.dll)` and `[core] game build verified`
- ASI edition: `[core] Stalker2PerfFix v1.0.1 initialized (mode: asi)` and `[core] game build verified`

---

## Uninstallation

- **Main (`version.dll`):** Remove `version.dll`, `Stalker2PerfFix.ini`, `Stalker2PerfFix.log`, and `Stalker2PerfFix-hitches.csv` from `Stalker2\Binaries\Win64\`.
- **ASI (`Stalker2PerfFix.asi`):** Remove `Stalker2PerfFix.asi`, `Stalker2PerfFix.ini`, `Stalker2PerfFix.log`, and `Stalker2PerfFix-hitches.csv` from your `plugins\` (or `OptiScaler\plugins\`) folder.
- Or temporarily disable everything live (without removing files) by setting `Enabled=0` under `[General]` in `Stalker2PerfFix.ini`.

---

## Optional Tuning (`Stalker2PerfFix.ini`)

Every option is documented inside [Stalker2PerfFix.ini](src/Stalker2PerfFix/Stalker2PerfFix.ini). Notable opt-in switches (`0` by default):
- `[CPU] ProjDataCache=1` — caches `GetProjectionData` per frame (`99.5%` hit rate, cuts CPU Busy by ~1.9%). **Recommended if CPU-bound or playing with Frame Generation OFF.** Left `0` by default because FSR FG sees slightly tighter pacing without it under GPU bottlenecks.
- `[VRAM] AdjustTexturePoolToBudget=1` + `[Engine] LimitTexturePoolToVram=1` — caps texture streaming pool to VRAM budget. Can help **High** preset on 8 GB cards, but causes VRAM eviction stalls on **Ultra**, so left `0` by default.
- `[Diagnostics] HitchLedger=0` — turn off CSV hitch logging if not needed.

---

## Building From Source

Requires Windows x64, **Visual Studio 2022+ Build Tools** (`Desktop development with C++`), PowerShell 5.1+, and Python 3 (stdlib only).

```powershell
# Compile Release DLL + ASI (zero warnings /W4 /WX) and run full offline PE self-test suite (99 checks)
powershell -ExecutionPolicy Bypass -File src\Stalker2PerfFix\build.ps1 -SelfTest

# Verify all 140 byte patterns against tools/pattern-baseline.tsv
python tools\find_patterns.py

# Deploy version.dll + Stalker2PerfFix.ini to detected Steam installation (while game is closed)
powershell -ExecutionPolicy Bypass -File tools\Install-PerfFix.ps1

# Or deploy ASI edition to Win64\plugins\ (pass -AsiDir 'OptiScaler\plugins' for OptiScaler forks)
powershell -ExecutionPolicy Bypass -File tools\Install-PerfFix.ps1 -Asi
```

See [docs/fix-index.md](docs/fix-index.md), [docs/STATUS.md](docs/STATUS.md), and [docs/porting.md](docs/porting.md) for architecture details and benchmark methodology.

---

## Credits & References

- Architecture, signature-validation discipline, PresentMon/`HitchLedger` benchmarking methodology, and `GpuSceneParallelUpload` / `UploadMemoryKeep` / `GcPassAfterBusy` / `StreamGranularity` patterns were inspired by **[OblivionRemasteredPerformanceFix](https://github.com/LTSharpe/OblivionRemasteredPerformanceFix)** by LTSharpe.
- Benchmarked with **Intel PresentMon v2**.

---

## License

Licensed under the [MIT License](LICENSE).

# Stalker2PerfFix (`version.dll` / `Stalker2PerfFix.asi`)

Native Win64 C++20 performance, frame-pacing, and stutter-reduction DLL/ASI mod for **S.T.A.L.K.E.R. 2: Heart of Chornobyl** (custom Unreal Engine 5.5.4; **Steam `Win64`** and **Xbox / MS Store `WinGDK`**).

Built around one strict rule: **same image, same gameplay** — every enabled optimization preserves stock visuals, lighting, LODs, and gameplay semantics.

---

## Key Features

- **Zero visual degradation by default** — activates **69 verified, zero-loss** UE 5.5.4 / D3D12 optimizations (plus 25 optional opt-in switches) disabled in the shipping executable.
- **Four platform packages (`v1.1.0`) — Steam (`Win64`) & Xbox / MS Store (`WinGDK`):**
  - **Main (`version.dll` proxy):** no external mod loaders required — forwards all 17 exports to `System32\version.dll`.
  - **Dedicated ASI (`Stalker2PerfFix.asi`):** zero-export pure plugin (`KERNEL32.dll` only) for **OptiScaler**, **OptiScaler forks**, or **Ultimate ASI Loader** when another mod already occupies `version.dll` (e.g., *Environment Bullet Ricochets* or a Frame Generation `version.dll` proxy).
- **Version-independent dynamic pattern scanning** — locates every CVar, struct offset, and hook via `.text` / `.rdata` / `.data` byte signatures rather than hardcoded offsets. Tested across Steam `0xB3C6C8B4` (`SizeOfImage 0xB95C000`), Steam v2.1.0 `0x2B1AEEBF` (`0xB954000`), and Xbox/MS Store WinGDK `0xBCFCD877` (`0xAD8C000`). Any mismatch disables that single fix cleanly with a log entry.
- **Clean sibling mod coexistence & duplicate-load guard** — never conflicts with **OptiScaler** (`dxgi.dll`), **S2AE** (`winmm.dll`), or **UE4SS** (`dwmapi.dll`), automatically yields if another `Engine.ini` or `.pak` mod sets a different value for a tracked CVar, and safely skips double-initialization if both `version.dll` and `.asi` are accidentally present.
- **Live 1-second INI hot-reload** — toggle `Enabled=0` or edit settings in `Stalker2PerfFix.ini` at any time without restarting the game.
- **Vendor-agnostic & Proton/Linux ready** — works on AMD, NVIDIA, and Intel GPUs on Windows, and on Linux/Steam Deck via `WINEDLLOVERRIDES`.

---

## Verified 30-Minute A/B Benchmarks

All measurements were captured with **Intel PresentMon v2** on real gameplay traversal (`30m` automated `Run` & `Sweep` benchmarks across the Zone, `1920×1080`, No V-Sync, FSR Quality + FSR Frame Generation ON, Light Shafts ON, Max View/Sim Distance, Max FOV) comparing **Stock (`Enabled=0`, 60 min baseline)** vs **Stalker2PerfFix `v1.1.0` (30 min)** on a 24-thread CPU + **AMD Radeon RX 580X (8 GB VRAM)**:

| Preset | Avg FPS | 1% Low FPS | 0.1% Low FPS | Frame Jitter `\|dFT\|` | Max FrameTime | `>=50 ms` / `>=100 ms` Hitches | GPU / CPU Busy |
|---|---|---|---|---|---|---|---|
| **Low** (`Run`) | `61.13 -> 62.82` (**`+2.76%`**) | `33.94 -> 36.85` (**`+8.57%`**) | `24.89 -> 25.49` (**`+2.43%`**, Sweep `+19.51%`) | **`-7.91%`** | `49.72 -> 67.92 ms` (1 isolated `8s` burst; rest `<=44.8 ms`) | `0` `>=100ms` (`>=33.3/m` **`-13.75%`**) | CPU `-1.21%` vs `v1.0.1` (Sweep `-4.22%`) |
| **Medium** (`Run`) | `57.53 -> 59.56` (**`+3.52%`**, Sweep `60.10 +1.92%`) | `28.18 -> 32.87` (**`+16.65%`**) | `22.50 -> 23.74` (**`+5.49%`**) | **`-10.20%`** | `50.71 -> 44.36 ms` (**`-12.52%`**) | **`>=50ms`: `-100%` (`0`)**, `0` `>=100ms` (Sweep `>=33.3/m` `-50.9%` vs `v1.0.1`) | GPU **`-3.43%`**, CPU `-2.11%` |
| **High** (`Run`) | `51.99 -> 53.61` (**`+3.11%`**, Sweep `+1.89%`) | `23.19 -> 23.37` (`+0.74%`, Sweep **`+32.93%`** vs `v1.0.1`) | `19.25 -> 19.79` (**`+2.79%`**) | **`-11.01%`** | **`-19.19%`** (`57.40 ms`) | **`>=50ms`: `-34.18%`** (Sweep **`-48.42%`**), `0` `>=100ms` | GPU **`-2.97%`**, CPU `-1.69%` |
| **Ultra** (`8 GB VRAM`) | Within 8 GB VRAM (`0–10m` Sweep): `+1.69%..+2.45%` vs Stock (`+0.18%..+0.60%` vs `v1.0.1`); `v1.0.1` full 30m `Run`: `39.99 -> 40.94` (**`+2.39%`**) | `v1.0.1` `Run`: `15.39 -> 15.94` (**`+3.58%`**) | `v1.0.1` `Run`: `12.67 -> 13.18` (**`+3.97%`**) | `v1.0.1` `Run`: **`-6.74%`** | `v1.0.1` `Run`: **`-15.78%`** (`93.77 ms`) | `0` `>=100ms` while inside 8 GB VRAM | `v1.0.1` `Run`: GPU **`-2.08%`** |

*(Each optimization was isolated and A/B tested individually across 15+15m and 30+30m sweeps and runs; unsafe or regressive UE5 flags — including PSO warmup OOM traps, GC world-leak triggers, pacing regressions, and ghosting/shader-budget risks — were rejected or kept locked `0` by default.)*

---

## What It Optimizes

- **Render & D3D12 Pipeline:** Parallel `GPUScene` uploads, non-whole-scene parallel shadow setup, downsampled/instance/light occlusion culling, hardware `CustomDepth` fast clear, Nanite reserved resources, RDG transient indirect args, removal of debug D3D12 resource labels (`d3d12.BindResourceLabels=0`), extended D3D12 upload ring retention (`20/20/10 -> 600` frames in system RAM), SkinCache parallel tangents, Distance Field bounds merging, Virtual Shadow Map light-extent mask, volumetric cloud early-out, hair compute culling/compaction, and `r.GTSyncType=1` frame pacing.
- **CPU Scheduling & Busy-Frame GC Deferral:** Async tick dispatch/cleanup, batched component ticks, async World Partition streaming updates (`wp.Runtime.UpdateStreaming.EnableAsyncUpdate=1`), elevated normal task priorities for async nav queries & World Partition streaming (`NavQueryPriority=1`, `WpAsyncStreamingPriority=1`), SIMD Chaos AABB transforms (`p.Chaos.AABBTransform.Optimized=1`), plus a `UEngine::ConditionalCollectGarbage` hook that defers periodic garbage collection off busy/spiking frames (up to 15s, respecting full-purge and >=88% RAM safety guards).
- **Streaming & Auto-Tiered RAM I/O:** Smoother level-streaming registration (`10 -> 2`) and primitive-addition (`120 -> 30`) slicing, auto-tiered IoDispatcher `.ucas` RAM cache (`128 / 64 / 0 MB` based on installed RAM) & read buffer (`32 / 16 / 8 MB`), grow-only scene render target resizing, D3D12 compute 3D texture updates (`D3D12.UseUpdateTexture3DComputeShader=1`), half-res depth fast clear (`r.HalfResDepthNoFastClear=0`), uncached shader-library async I/O, pre-streaming requests (`MaxPrecacheRequestsInFlight=8`), and new pakcache LRU trimming.
- **Subsystems & FX Batching:** Shading-model warp sorting, volumetric cloud empty-space skipping & fast clear, approximate & water-mesh occlusion culling, empty-LOD morph skipping, parallel Distance Fields & audio source processing, GSC/emitter particle pooling, Chaos leaf caching & culled-contact skipping, async grass-map fetch, Slate deferred render & invisible-world-widget culling, plus batched async FX/Niagara/LumenScene/frustum-culling tasks and compute post-processing.
- **Diagnostics:** Lightweight `Stalker2PerfFix-hitches.csv` frame-split logger (`world_tick_ms` vs `outside_ms` for frames >= 100 ms).

---

## Installation

Choose **either** `version.dll` **or** `Stalker2PerfFix.asi` (and choose the **Steam** `Win64` or **Xbox / MS Store** `WinGDK` archive) — do not keep both installed at the same time (if both are present, the second copy automatically logs a warning and disables itself).

> **Updating from v1.0.0 / v1.0.1 -> v1.1.0:** Overwrite **both** the binary (`version.dll` or `Stalker2PerfFix.asi`) **and** `Stalker2PerfFix.ini` so the 5 new `v1.1.0` defaults (`D3D12UpdateTex3DCompute`, `NavQueryPriority`, `ChaosOptimizedAabb`, `HalfResDepthFastClear`, `WpAsyncStreamingPriority`) are enabled.

### Option 1: Standard `version.dll` (Recommended if no other mod uses `version.dll`)

**Manual:**
1. Open your game binary folder:  
   - **Steam:** `<GameFolder>\Stalker2\Binaries\Win64\` (next to `Stalker2-Win64-Shipping.exe`)
   - **Xbox / MS Store:** `C:\XboxGames\S.T.A.L.K.E.R. 2- Heart of Chornobyl\Content\Stalker2\Binaries\WinGDK\` (next to `Stalker2-WinGDK-Shipping.exe`)
2. Extract `version.dll` and `Stalker2PerfFix.ini` from `Stalker2PerfFix_v1.1.0_Steam_DLL.zip` (or `Stalker2PerfFix_v1.1.0_Xbox_DLL.zip`) into that folder.

**Vortex / Mod Organizer 2:**
- Install `Stalker2PerfFix_v1.1.0_Steam_DLL.zip` directly (archive root is `Stalker2\Binaries\Win64\`; for Xbox `WinGDK`, `Stalker2PerfFix_v1.1.0_Xbox_DLL.zip` targets `Stalker2\Binaries\WinGDK\` under `Content\`).

**Linux / Steam Deck (Proton / Wine):**
```text
WINEDLLOVERRIDES="version=n,b" %command%
```
*(Add siblings to the same list if installed, e.g. `WINEDLLOVERRIDES="version,dxgi,winmm,dwmapi=n,b" %command%`.)*

---

### Option 2: ASI Edition (`Stalker2PerfFix.asi`) — for `version.dll` conflicts

Use `Stalker2PerfFix_v1.1.0_Steam_ASI.zip` (or `Stalker2PerfFix_v1.1.0_Xbox_ASI.zip`) if another mod already uses `version.dll` (such as *Environment Bullet Ricochets* or a Frame Generation `version.dll` proxy). Keep `Stalker2PerfFix.ini` in the same folder as `Stalker2PerfFix.asi` (or in `Win64\`/`WinGDK\` — ASI mode also checks the game binary folder as a fallback).

> [!IMPORTANT]
> Do **not** rename the file with `-loadlate` (e.g. `Stalker2PerfFix-loadlate.asi`). Startup-only optimizations (such as Nanite Reserved Resources and IoDispatcher cache/buffer sizing) must initialize before UE5 starts the renderer and I/O dispatcher.

#### Method A — Via OptiScaler & OptiScaler Forks
1. **Where to put `Stalker2PerfFix.asi` + `Stalker2PerfFix.ini`:**
   - **Standard OptiScaler:** place both files in `<BinDir>\plugins\` (where `<BinDir>` is `Win64` or `WinGDK`).
   - **OptiScaler forks / custom `OptiDllPath` builds (e.g. HelixSR / fork builds where `[Plugins] Path = auto` defaults to `.\OptiScaler\plugins\`):** place both files in `<BinDir>\OptiScaler\plugins\` (next to `OptiPatcher.asi` if present, or whichever folder `[Plugins] -> Path` points to in `OptiScaler.ini`).
2. **Enable ASI loading in `OptiScaler.ini`:**
   ```ini
   [Plugins]
   LoadAsiPlugins = true
   ```

#### Method B — Via Ultimate ASI Loader (x64) (No OptiScaler required)
1. Keep the other mod's `version.dll` in `<BinDir>\` (`Win64\` or `WinGDK\`).
2. Download **Ultimate ASI Loader (x64)** (`dinput8-x64.zip` from ThirteenAG's GitHub), extract it into `<BinDir>\`, and rename the loader DLL to **`dsound.dll`** (or **`winhttp.dll`** — both are direct game imports and avoid **OptiScaler** `dxgi.dll`, **S2AE** `winmm.dll`, and **UE4SS** `dwmapi.dll`).
3. Place `Stalker2PerfFix.asi` and `Stalker2PerfFix.ini` in `<BinDir>\plugins\` (or `scripts\`, or directly in `<BinDir>\`).
4. **Linux / Steam Deck (Proton):**
   ```text
   WINEDLLOVERRIDES="version,dsound=n,b" %command%
   ```

### Verify It Loaded
After launching the game, open `Stalker2PerfFix.log` next to your DLL/ASI (or in `Win64\`/`WinGDK\`). You should see:
- Main edition: `[core] Stalker2PerfFix v1.1.0 initialized (proxy: version.dll)`
- ASI edition: `[core] Stalker2PerfFix v1.1.0 initialized (mode: asi)`

---

## Uninstallation

- **Main (`version.dll`):** Remove `version.dll`, `Stalker2PerfFix.ini`, `Stalker2PerfFix.log`, and `Stalker2PerfFix-hitches.csv` from `Stalker2\Binaries\Win64\` (or `WinGDK\`).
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
# Compile Release DLL + ASI (zero warnings /W4 /WX) and run full offline PE self-test suite (96 checks)
powershell -ExecutionPolicy Bypass -File src\Stalker2PerfFix\build.ps1 -SelfTest

# Verify all 156 byte patterns against tools/pattern-baseline.tsv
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

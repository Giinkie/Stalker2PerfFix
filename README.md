# Stalker2PerfFix (`version.dll`)

Native Win64 C++20 performance, frame-pacing, and stutter-reduction DLL mod for **S.T.A.L.K.E.R. 2: Heart of Chornobyl** (v2.1.0, custom Unreal Engine 5.1.1).

Built around one strict rule: **same image, same gameplay** — every enabled optimization preserves stock visuals, lighting, LODs, and gameplay semantics.

---

## Key Features

- **Zero visual degradation by default** — activates **64 verified, zero-loss** UE 5.1.1 / D3D12 optimizations (plus 26 optional opt-in switches) disabled in the shipping executable.
- **No external mod loaders required** — drops in as `version.dll` next to `Stalker2-Win64-Shipping.exe` (forwarding all 17 exports to `System32\version.dll`).
- **Fail-safe signature scanning** — locates every CVar, struct offset, and hook via `.text` / `.rdata` / `.data` byte patterns rather than fragile hardcoded offsets. Any mismatch disables that single fix cleanly with a log entry.
- **Clean sibling mod coexistence** — never conflicts with **OptiScaler** (`dxgi.dll`), **S2AE** (`winmm.dll`), or **UE4SS** (`dwmapi.dll`), and automatically yields if another `Engine.ini` or `.pak` mod sets a different value for a tracked CVar.
- **Live 1-second INI hot-reload** — toggle `Enabled=0` or edit settings in `Stalker2PerfFix.ini` at any time without restarting the game.
- **Vendor-agnostic & Proton/Linux ready** — works on AMD, NVIDIA, and Intel GPUs on Windows, and on Linux/Steam Deck via `WINEDLLOVERRIDES="version=n,b" %command%`.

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

### Manual (Recommended)
1. Open your game binary folder:  
   `<GameFolder>\Stalker2\Binaries\Win64\` (next to `Stalker2-Win64-Shipping.exe`)
2. Extract `version.dll` and `Stalker2PerfFix.ini` from `Stalker2PerfFix_v1.0.0.zip` into that `Win64` folder.

### Vortex / Mod Organizer 2
- Install `Stalker2PerfFix_v1.0.0.zip` directly — the archive root is already structured as `Stalker2\Binaries\Win64\`.

### Linux / Steam Deck (Proton / Wine)
Set the Steam Launch Options to:
```text
WINEDLLOVERRIDES="version=n,b" %command%
```
*(If using OptiScaler/S2AE/UE4SS alongside it, add them to the same override, e.g. `WINEDLLOVERRIDES="version,dxgi,winmm,dwmapi=n,b" %command%`.)*

### Verify It Loaded
After launching the game, open `Stalker2\Binaries\Win64\Stalker2PerfFix.log`. You should see `[core] Stalker2PerfFix v1.0.0 initialized (proxy: version.dll)` and `[core] game build verified`.

---

## Uninstallation

- Remove `version.dll`, `Stalker2PerfFix.ini`, `Stalker2PerfFix.log`, and `Stalker2PerfFix-hitches.csv` from `Stalker2\Binaries\Win64\`.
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
# Compile Release DLL (zero warnings /W4 /WX) and run full offline PE self-test suite (99 checks)
powershell -ExecutionPolicy Bypass -File src\Stalker2PerfFix\build.ps1 -SelfTest

# Verify all 140 byte patterns against tools/pattern-baseline.tsv
python tools\find_patterns.py

# Deploy to detected Steam installation (while game is closed)
powershell -ExecutionPolicy Bypass -File tools\Install-PerfFix.ps1
```

See [docs/fix-index.md](docs/fix-index.md), [docs/STATUS.md](docs/STATUS.md), and [docs/porting.md](docs/porting.md) for architecture details and benchmark methodology.

---

## License

Licensed under the [MIT License](LICENSE).

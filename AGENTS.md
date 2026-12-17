# AGENTS.md

Orientation for AI coding agents and contributors working on **Stalker2HoCPerformanceFix** (`Stalker2PerfFix.dll`). Keep this file concise; **read [docs/STATUS.md](docs/STATUS.md) first when resuming in a new session** and consult `docs/` as needed.

## What This Repo Is
- **Stalker2PerfFix**: a native Win64 C++20 DLL for *S.T.A.L.K.E.R. 2: Heart of Chornobyl* (custom Unreal Engine 5.5.4; version-independent dynamic pattern scanner verified on Steam `0xB3C6C8B4` / `0xB95C000`, Steam v2.1.0 `0x2B1AEEBF` / `0xB954000`, and Xbox/MS Store WinGDK `0xBCFCD877` / `0xAD8C000`).
- **Deployment routes:**
  - Main edition: loads as `version.dll` next to `Stalker2-Win64-Shipping.exe` (forwarding all 17 exports to `System32\version.dll`).
  - ASI edition (`S2PF_ASI_BUILD`): compiles as `Stalker2PerfFix.asi` (zero exports, `KERNEL32.dll` only) for **OptiScaler**, **OptiScaler forks**, or **Ultimate ASI Loader** (`dsound.dll`/`winhttp.dll`) when another mod already occupies `version.dll`. A process-scoped named event prevents double initialization if both are present.
- **Coexisting DLL mods:** designed to coexist cleanly alongside:
  - **OptiScaler** (`dxgi.dll`)
  - **S2AE** (`winmm.dll`)
  - **UE4SS** (`dwmapi.dll`)
  Never proxy `dxgi.dll`, `winmm.dll`, or `dwmapi.dll`, and never hook or conflict with those DLLs without explicit verification.

## Core Rules
1. **Same image, same gameplay:** every optimization must preserve visual fidelity and gameplay semantics unless explicitly guarded behind an opt-in config flag.
2. **Fail-safe signature validation:** every fix locates its target via byte patterns (`??` wildcards) in `.text`/`.rdata`/`.data`, decodes RIP targets / struct offsets, verifies invariants, and **disables itself cleanly** (logging `[tag] ... not found / disabled`) if anything mismatches.
3. **Build in repo, deploy explicitly:** build artifacts only inside `src\Stalker2PerfFix\build\`; deploy to the game's `Win64` folder only via `tools\Install-PerfFix.ps1` when the game is closed.
4. **Zero-warning C++20:** compiles cleanly with `/std:c++20 /W4 /WX /permissive- /EHsc /MT`.

## Build, Self-Test, Pattern Scan, Deploy
Needs Windows x64, VS 2022+ Build Tools (`Desktop development with C++`), PowerShell 5.1+, and Python 3 (stdlib only).

```powershell
# Build DLL + ASI + run offline self-test against mapped Stalker2-Win64-Shipping.exe (no game launch)
powershell -ExecutionPolicy Bypass -File src\Stalker2PerfFix\build.ps1 -SelfTest

# Build against an explicit exe path
powershell -ExecutionPolicy Bypass -File src\Stalker2PerfFix\build.ps1 -SelfTest -Exe "path\to\Stalker2-Win64-Shipping.exe"

# Scan byte patterns across src/Stalker2PerfFix/src vs tools/pattern-baseline.tsv
python tools\find_patterns.py

# Deploy version.dll + Stalker2PerfFix.ini to game Win64 folder (or -Uninstall; add -Asi [-AsiDir ...] for ASI build)
powershell -ExecutionPolicy Bypass -File tools\Install-PerfFix.ps1
```

## Layout
| Path | Purpose |
|---|---|
| `src/Stalker2PerfFix/Stalker2PerfFix.def` | Export forwarding table for `System32\version.dll` |
| `src/Stalker2PerfFix/Stalker2PerfFix.ini` | User configuration (reloaded every 1s by monitor thread) |
| `src/Stalker2PerfFix/build.ps1` | MSVC/MASM build + `-SelfTest` runner |
| `src/Stalker2PerfFix/src/core/` | `common.h`, `main.cpp`, `proxy.cpp`, `proxy_stubs.asm`, `mem.cpp`, `config.cpp`, `log.cpp`, `fixes.cpp` |
| `src/Stalker2PerfFix/src/render/` | `gpuscene_upload.cpp` (`GpuSceneParallelUpload`), `upload_memory_keep.cpp` (`UploadMemoryKeep`), `parallel_shadows.cpp` (`ParallelNonWholeSceneShadows`), `gpu_culling.cpp` (`GpuCulling` Stage 1), `gpu_vram.cpp` (`GpuVram` Stage 2), `gpu_pipeline.cpp` (`GpuPipeline` Stage 3), `gpu_async_compute.cpp` (opt-in `GpuAsyncCompute`, `HzbOcclusion`; active `CustomDepthFastClear`) |
| `src/Stalker2PerfFix/src/cpu/` | `parallel_tick.cpp` (`AsyncTickDispatch`, `AsyncTickCleanup`, `ConcurrentTickQueue`), `engine_tweaks.cpp` (`EngineTweaks` Stage 4), `subsystem_tweaks.cpp` (`Subsystems.*` Stage 7), `batch_streaming_tweaks.cpp` (`BatchStream.*` Stage 8), `v110_tweaks.cpp` (`V110.*` v1.1.0), `proj_data_cache.cpp` (`ProjDataCache` 5A), `task_steal_fix.cpp` (`TaskStealFast` 5B), `worker_spin.cpp` (`WorkerSpin` 5C) |
| `src/Stalker2PerfFix/src/streaming/` | `stream_granularity.cpp` (`StreamRegisterGranularity`, `StreamAddPrimitiveGranularity`), `ram_io_tweaks.cpp` (`Memory.*` Stage 6 RAM/IoStore & RT tweaks) |
| `src/Stalker2PerfFix/src/gc/` | `gc_pass_after_busy.cpp` (`GcDeferMaxSeconds`) |
| `src/Stalker2PerfFix/src/diagnostics/` | `hitch_ledger.cpp` (`HitchLedger` CSV frame-split logger) |
| `src/Stalker2PerfFix/tests/selftest.cpp` | Offline PE-mapped self-test suite |
| `mods/ue4ss/Stalker2Bench/` | UE4SS Lua bench mod (`F9` 60x360 sweep 30m, `F10` 30x60s run+rest+180 turn 30m, `F12` abort) |
| `tools/GamePaths.ps1` | Steam/env game path resolver (`Get-Stalker2Game`) |
| `tools/Install-PerfFix.ps1` | Safe deployer/uninstaller for game `Win64` |
| `tools/Install-BenchMod.ps1` | Safe deployer/uninstaller for UE4SS `Stalker2Bench` mod |
| `tools/find_patterns.py` | Byte-pattern & `.rdata` string scanner (`exe+0x...` RVAs) |
| `tools/scan_ue5_candidates.py` | Fast single-pass UE5 CVar & `.text` LEA xref reconnaissance |
| `tools/generate_archive_readmes.py` | Generates 12 localized archive READMEs (4 editions × EN/RU/UA) from `docs/publishing/Nexus_Description.txt` (`--check` verifies sync) |
| `tools/Bench-Auto.ps1` | Automated multi-cycle PresentMon v2 + `W+Shift` runner pairing `F9`/`F10`/`F12` (`-Runs 2` default -> `bench/results/`) |
| `tools/Bench-Auto_Quick.ps1` | Automated 15m Sweep + 15m Run quick screening runner -> `bench/results/` |
| `tools/Bench-Measure.ps1` | PresentMon v2 frametime capture wrapper (candidate runs go to `bench/results/`) |
| `tools/Bench-Walk.ps1` | PresentMon v2 traversal capture wrapper (10s delay, no F10 sweep -> `bench/results/`) |
| `tools/Bench-StockBaseline.ps1` | Single-run canonical `Enabled=0` stock baseline capture wrapper (`-Mode Sweep` F10 / `-Mode Walk` 10s wait `-> bench/stock_baseline/`) |
| `bench/stock_baseline/` | Canonical `Enabled=0` stock baseline CSVs (`stock_sweep_*.csv`, `stock_walk_*.csv`) — always use as `--baseline`; keep candidate runs in `bench/results/` |
| `tools/analyze_bench.py` | PresentMon CSV summary & A/B comparison calculator |
| `tools/analyze_etl.py` | WPR `.etl` ETW CPU profiler & StackWalk call-stack analyzer |
| `tools/Profile-CPU.ps1` | Windows Performance Recorder (`wpr`) CPU trace capture |
| `docs/porting.md` | Profiling, RE, pattern porting, and benchmarking workflow |
| `docs/STATUS.md` | Current project state, full A/B benchmark ledger, rejected candidates, and next steps |
| `docs/fix-index.md` | Master index of every fix (`INI key`, `Log tag`, source file) |
| `docs/publishing/` | Standardized release templates, edit rules, & localized archive READMEs (`PUBLISHING_RULES.md`, `Nexus_Description.txt`, `GitHub_Description.md`, `archive_readmes/`) |
| `docs/research.md` | Verified UE5 binary reconnaissance & stock CVar defaults |

Stalker2PerfFix — Xbox / MS Store (ASI Edition / Stalker2PerfFix.asi)
=====================================================================

SHORT DESCRIPTION
-----------------
Native C++20 performance, frame-pacing, and stutter-reduction mod for
S.T.A.L.K.E.R. 2: Heart of Chornobyl (UE 5.5.4) on Xbox App / Microsoft Store (Stalker2-WinGDK-Shipping.exe).
Edition: dedicated zero-export ASI plugin (KERNEL32.dll only) for OptiScaler, OptiScaler forks, or Ultimate ASI Loader when another mod already uses version.dll.

Strict rule: Same image, same gameplay. None of the default fixes downgrade textures, shadows, lighting, LODs, foliage, or draw distance.

- 71 active zero-loss optimizations (+ 32 optional opt-in switches in Stalker2PerfFix.ini) across D3D12, GPU culling/pipeline, async ticks, task priorities, SIMD Chaos AABB, busy-frame GC deferral, streaming granularity, auto-tiered RAM IoDispatcher cache, subsystem threading, and FX/Lumen batching.
- Version-independent fail-safe signature scanning: locates every CVar, offset, and hook dynamically and safely disables any mismatched fix across game updates.
- Clean coexistence with OptiScaler (dxgi.dll), S2AE (winmm.dll), and UE4SS (dwmapi.dll); built-in duplicate-load guard; automatic yield if Engine.ini/.pak overrides a CVar; live 1-second INI hot-reload.

INSTALLATION
------------
Use this edition for Xbox App / MS Store (WinGDK) when another mod already uses
version.dll (for example: a Frame Generation version.dll proxy or Bullet Ricochets).

IMPORTANT:
- Keep ONLY ONE edition (do NOT keep both version.dll and Stalker2PerfFix.asi from this mod).
- Do NOT append "-loadlate" to the filename — startup CVars require early injection.
- Keep Stalker2PerfFix.ini next to Stalker2PerfFix.asi (or in WinGDK\ as fallback).

Method A — Via OptiScaler & OptiScaler Forks (e.g. HelixSR / custom builds):
1. Standard OptiScaler: Place Stalker2PerfFix.asi and Stalker2PerfFix.ini in:
     C:\XboxGames\S.T.A.L.K.E.R. 2- Heart of Chornobyl\Content\Stalker2\Binaries\WinGDK\plugins\
   (Or install this archive via Vortex / MO2 targeting ...\Content\.)
2. OptiScaler Forks (when [Plugins] Path = auto points to .\OptiScaler\plugins\):
   Place both files in:
     ...\Content\Stalker2\Binaries\WinGDK\OptiScaler\plugins\
   (or whichever folder [Plugins] -> Path points to in OptiScaler.ini).
3. Open OptiScaler.ini and under [Plugins] set:
     LoadAsiPlugins = true

Method B — Via Ultimate ASI Loader (x64) (No OptiScaler needed):
1. Keep the other mod's version.dll in ...\Content\Stalker2\Binaries\WinGDK\.
2. Download Ultimate ASI Loader (x64) (dinput8-x64.zip from ThirteenAG's GitHub),
   extract it into WinGDK\, and rename the loader DLL to dsound.dll (or winhttp.dll —
   avoids OptiScaler dxgi.dll, S2AE winmm.dll, and UE4SS dwmapi.dll).
3. Place Stalker2PerfFix.asi and Stalker2PerfFix.ini in WinGDK\plugins\ (or scripts\ / WinGDK\).

How to Verify:
Launch the game and open Stalker2PerfFix.log next to Stalker2PerfFix.asi (or in WinGDK\).
You should see: [core] Stalker2PerfFix vX.Y.Z initialized (mode: asi)

UPDATING FROM ANY OLDER VERSION
-------------------------------
1. Close the game completely.
2. Overwrite BOTH Stalker2PerfFix.asi and Stalker2PerfFix.ini with the files from
   this archive so newly added or promoted optimizations activate automatically.
3. (Optional) If you edited opt-in flags in Stalker2PerfFix.ini, back it up first
   and re-apply your custom values afterward. If switching from
   version.dll, delete that older edition's binary first.

OPTIONAL TWEAKS (Stalker2PerfFix.ini)
-------------------------------------
Every setting reloads live every second without restarting the game:
- GPU-vendor auto-tuned tweaks ([Optional] at top of INI): GameThreadSyncType=-1, SkinCacheParallelDispatch=-1, WpAsyncStreamingUpdate=-1, PostProcessingPreferCompute=-1 (auto-enabled on AMD, auto-disabled on NVIDIA / Intel / other via safe DXGI detection; set 0 or 1 to force, or 2 for SwapChain flip on GameThreadSyncType).
- CPU-bound / Frame Gen OFF: Set ProjDataCache=1 under [Optional] (legacy [CPU] also supported; caches view projection queries at 99.5% hit rate and reduces CPU busy time by ~1.9%). Left 0 by default because FSR Frame Generation paces slightly tighter with it off when GPU-bound.
- 8 GB VRAM on High preset: Test AdjustTexturePoolToBudget=1 + LimitTexturePoolToVram=1 under [Optional] (legacy [VRAM] / [Engine] also supported). Left 0 by default because it can cause texture eviction stalls on Ultra.
- 12+ GB VRAM GPUs only: Try TransientHeapKeepMB=128 (or -1 auto for 256 MB on >=10 GB VRAM) under [Optional] to keep freed RHI transient heaps past 16-frame GC latency with a DXGI VRAM-budget hysteresis guard; leave 0 on 6–8 GB GPUs.
- NVIDIA RTX DLSS ghosting (rain / dark areas / water): Try DlssAutoExposure=1 under [Optional] (0=stock untouched, 1=force DLSS internal auto-exposure, 2=force engine exposure 0). Left 0 by default.
- Disable hitch CSV logging: Set HitchLedger=0 under [Optional] (legacy [Diagnostics] also supported).

UNINSTALLATION
--------------
- Delete Stalker2PerfFix.asi, Stalker2PerfFix.ini, Stalker2PerfFix.log, and
  Stalker2PerfFix-hitches.csv from WinGDK\plugins\ (or WinGDK\OptiScaler\plugins\), or from ...\Content\Stalker2\Binaries\WinGDK\.
- If you installed Ultimate ASI Loader (dsound.dll / winhttp.dll) solely for this
  mod, you may also remove that loader DLL from ...\Content\Stalker2\Binaries\WinGDK\.
- Or temporarily disable everything live without removing files by setting
  Enabled=0 under [General] in Stalker2PerfFix.ini.

LINKS
-----
Nexus Mods: https://www.nexusmods.com/stalker2heartofchornobyl/mods/3471
GitHub:     https://github.com/Giinkie/Stalker2PerfFix

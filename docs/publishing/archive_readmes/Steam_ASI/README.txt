Stalker2PerfFix — Steam (ASI Edition / Stalker2PerfFix.asi)
===========================================================

SHORT DESCRIPTION
-----------------
Native C++20 performance, frame-pacing, and stutter-reduction mod for
S.T.A.L.K.E.R. 2: Heart of Chornobyl (UE 5.5.4) on Steam (Stalker2-Win64-Shipping.exe).
Edition: dedicated zero-export ASI plugin (KERNEL32.dll only) for OptiScaler, OptiScaler forks, or Ultimate ASI Loader when another mod already uses version.dll.

Strict rule: Same image, same gameplay. None of the default fixes downgrade textures, shadows, lighting, LODs, foliage, or draw distance.

- 69 active zero-loss optimizations (+ 25 optional opt-in switches in Stalker2PerfFix.ini) across D3D12, GPU culling/pipeline, async ticks, task priorities, SIMD Chaos AABB, busy-frame GC deferral, streaming granularity, auto-tiered RAM IoDispatcher cache, subsystem threading, and FX/Lumen batching.
- Version-independent fail-safe signature scanning: locates every CVar, offset, and hook dynamically and safely disables any mismatched fix across game updates.
- Clean coexistence with OptiScaler (dxgi.dll), S2AE (winmm.dll), and UE4SS (dwmapi.dll); built-in duplicate-load guard; automatic yield if Engine.ini/.pak overrides a CVar; live 1-second INI hot-reload.

INSTALLATION
------------
Use this edition if another mod already uses version.dll in Win64\ (e.g. Environment
Bullet Ricochets or a Frame Generation version.dll proxy).

IMPORTANT:
- Keep ONLY ONE edition (do NOT keep both version.dll and Stalker2PerfFix.asi from this mod).
- Do NOT append "-loadlate" to the filename — startup CVars require early injection.
- Keep Stalker2PerfFix.ini next to Stalker2PerfFix.asi (or in Win64\ as fallback).

Method A — Via OptiScaler & OptiScaler Forks (e.g. HelixSR / custom builds):
1. Standard OptiScaler: Place Stalker2PerfFix.asi and Stalker2PerfFix.ini in:
     <GameFolder>\Stalker2\Binaries\Win64\plugins\
   (Or install this archive directly via Vortex / MO2.)
2. OptiScaler Forks (when [Plugins] Path = auto points to .\OptiScaler\plugins\):
   Place both files in:
     <GameFolder>\Stalker2\Binaries\Win64\OptiScaler\plugins\
   (or whichever folder [Plugins] -> Path points to in OptiScaler.ini).
3. Open OptiScaler.ini and under [Plugins] set:
     LoadAsiPlugins = true

Method B — Via Ultimate ASI Loader (x64) (No OptiScaler needed):
1. Keep the other mod's version.dll in <GameFolder>\Stalker2\Binaries\Win64\.
2. Download Ultimate ASI Loader (x64) (dinput8-x64.zip from ThirteenAG's GitHub),
   extract it into Win64\, and rename the loader DLL to dsound.dll (or winhttp.dll —
   avoids OptiScaler dxgi.dll, S2AE winmm.dll, and UE4SS dwmapi.dll).
3. Place Stalker2PerfFix.asi and Stalker2PerfFix.ini in Win64\plugins\ (or scripts\ / Win64\).
4. Linux / Steam Deck (Proton): Set Steam Launch Options to:
     WINEDLLOVERRIDES="version,dsound=n,b" %command%

How to Verify:
Launch the game and open Stalker2PerfFix.log next to Stalker2PerfFix.asi (or in Win64\).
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
- CPU-bound / Frame Gen OFF: Try setting ProjDataCache=1 under [CPU] (caches view projection queries at 99.5% hit rate and reduces CPU busy time by ~1.9%). Left 0 by default because FSR Frame Generation paces slightly tighter with it off when GPU-bound.
- 8 GB VRAM on High preset: You can test AdjustTexturePoolToBudget=1 ([VRAM]) + LimitTexturePoolToVram=1 ([Engine]). Left 0 by default because it can cause texture eviction stalls on Ultra.
- Disable hitch CSV logging: Set HitchLedger=0 under [Diagnostics].

UNINSTALLATION
--------------
- Delete Stalker2PerfFix.asi, Stalker2PerfFix.ini, Stalker2PerfFix.log, and
  Stalker2PerfFix-hitches.csv from Win64\plugins\ (or Win64\OptiScaler\plugins\), or from Stalker2\Binaries\Win64\.
- If you installed Ultimate ASI Loader (dsound.dll / winhttp.dll) solely for this
  mod, you may also remove that loader DLL from Stalker2\Binaries\Win64\.
- Or temporarily disable everything live without removing files by setting
  Enabled=0 under [General] in Stalker2PerfFix.ini.

LINKS
-----
Nexus Mods: https://www.nexusmods.com/stalker2heartofchornobyl/mods/3471
GitHub:     https://github.com/Giinkie/Stalker2PerfFix

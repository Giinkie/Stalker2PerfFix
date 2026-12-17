Stalker2PerfFix — Steam (version.dll Edition)
=============================================

SHORT DESCRIPTION
-----------------
Native C++20 performance, frame-pacing, and stutter-reduction mod for
S.T.A.L.K.E.R. 2: Heart of Chornobyl (UE 5.5.4) on Steam (Stalker2-Win64-Shipping.exe).
Edition: standard version.dll proxy (forwards all 17 exports to System32\version.dll; no extra mod loaders required).

Strict rule: Same image, same gameplay. None of the default fixes downgrade textures, shadows, lighting, LODs, foliage, or draw distance.

- 69 active zero-loss optimizations (+ 25 optional opt-in switches in Stalker2PerfFix.ini) across D3D12, GPU culling/pipeline, async ticks, task priorities, SIMD Chaos AABB, busy-frame GC deferral, streaming granularity, auto-tiered RAM IoDispatcher cache, subsystem threading, and FX/Lumen batching.
- Version-independent fail-safe signature scanning: locates every CVar, offset, and hook dynamically and safely disables any mismatched fix across game updates.
- Clean coexistence with OptiScaler (dxgi.dll), S2AE (winmm.dll), and UE4SS (dwmapi.dll); built-in duplicate-load guard; automatic yield if Engine.ini/.pak overrides a CVar; live 1-second INI hot-reload.

INSTALLATION
------------
1. Manual: Extract version.dll and Stalker2PerfFix.ini into:
     <GameFolder>\Stalker2\Binaries\Win64\
   (next to Stalker2-Win64-Shipping.exe), OR extract the archive's Stalker2\
   folder straight into your game root directory.
2. Vortex / MO2: Install this archive directly (archive root is Stalker2\Binaries\Win64\).
3. Conflict check: If another mod already uses version.dll (e.g. Environment Bullet Ricochets
   or a Frame Generation proxy), do NOT overwrite it — use the Steam ASI archive instead.
   Never keep both version.dll and Stalker2PerfFix.asi installed from this mod.
4. Linux / Steam Deck (Proton): Set Steam Launch Options to:
     WINEDLLOVERRIDES="version=n,b" %command%
   (Include siblings in the same list if installed, e.g. version,dxgi,winmm,dwmapi=n,b.)

How to Verify:
Launch the game and open Stalker2\Binaries\Win64\Stalker2PerfFix.log.
You should see: [core] Stalker2PerfFix vX.Y.Z initialized (proxy: version.dll)

UPDATING FROM ANY OLDER VERSION
-------------------------------
1. Close the game completely.
2. Overwrite BOTH version.dll and Stalker2PerfFix.ini with the files from
   this archive so newly added or promoted optimizations activate automatically.
3. (Optional) If you edited opt-in flags in Stalker2PerfFix.ini, back it up first
   and re-apply your custom values afterward. If switching from
   Stalker2PerfFix.asi, delete that older edition's binary first.

OPTIONAL TWEAKS (Stalker2PerfFix.ini)
-------------------------------------
Every setting reloads live every second without restarting the game:
- CPU-bound / Frame Gen OFF: Try setting ProjDataCache=1 under [CPU] (caches view projection queries at 99.5% hit rate and reduces CPU busy time by ~1.9%). Left 0 by default because FSR Frame Generation paces slightly tighter with it off when GPU-bound.
- 8 GB VRAM on High preset: You can test AdjustTexturePoolToBudget=1 ([VRAM]) + LimitTexturePoolToVram=1 ([Engine]). Left 0 by default because it can cause texture eviction stalls on Ultra.
- Disable hitch CSV logging: Set HitchLedger=0 under [Diagnostics].

UNINSTALLATION
--------------
- Delete version.dll, Stalker2PerfFix.ini, Stalker2PerfFix.log, and
  Stalker2PerfFix-hitches.csv from Stalker2\Binaries\Win64\.
- Or temporarily disable everything live without removing files by setting
  Enabled=0 under [General] in Stalker2PerfFix.ini.

LINKS
-----
Nexus Mods: https://www.nexusmods.com/stalker2heartofchornobyl/mods/3471
GitHub:     https://github.com/Giinkie/Stalker2PerfFix

#!/usr/bin/env python3
"""Scan Stalker2-Win64-Shipping.exe for UE5 CVar/subsystem strings and .text LEA xrefs.

Does one single regex pass over .text to resolve RIP-relative LEA references to all
discovered .rdata UTF-16LE CVar strings simultaneously.
"""
from __future__ import annotations

import argparse
import re
import struct
from pathlib import Path

from find_patterns import PeImage, find_steam_exe

# RIP-relative LEA r64, [rip+disp32] (REX.W 0x48 or REX.WR 0x4C + 0x8D + ModRM mod=00 rm=101)
LEA_RIP_RX = re.compile(rb'[\x48\x4C]\x8D[\x05\x0D\x15\x1D\x25\x2D\x35\x3D]')

CANDIDATES: list[tuple[str, str]] = [
    # Render / D3D12 / RDG
    ('render', 'd3d12.AllowPoolAllocateIndirectArgBuffers'),
    ('render', 'r.GPUScene.ParallelUpdate'),
    ('render', 'r.RDG.ParallelExecute'),
    ('render', 'r.RDG.ParallelExecute.PassMin'),
    ('render', 'd3d12.VRAMBufferPoolDefrag'),
    ('render', 'd3d12.VRAMBufferPoolDefrag.MaxCopySizePerFrame'),
    ('render', 'D3D12.MaxCommandsPerCommandList'),
    ('render', 'r.RHICmdUseParallelAlgorithms'),
    ('render', 'r.RHICmdUseDeferredContexts'),
    ('render', 'r.OneFrameThreadLag'),
    ('render', 'r.CreateShadersOnLoad'),
    ('render', 'r.D3D12.PSO.DiskCache'),
    ('render', 'r.D3D12.PSO.DriverOptimizedDiskCache'),
    # GC
    ('gc', 'gc.TimeBetweenPurgingPendingKillObjects'),
    ('gc', 'gc.IncrementalBeginDestroyEnabled'),
    ('gc', 'gc.MultithreadedDestructionEnabled'),
    ('gc', 'gc.CreateGCClusters'),
    ('gc', 'gc.MaxObjectsNotConsideredByGC'),
    # Streaming
    ('streaming', 's.AsyncLoadingTimeLimit'),
    ('streaming', 's.LevelStreamingActorsUpdateTimeLimit'),
    ('streaming', 's.UnregisterComponentsTimeLimit'),
    ('streaming', 's.LevelStreamingComponentsRegistrationGranularity'),
    ('streaming', 's.LevelStreamingComponentsUnregistrationGranularity'),
    ('streaming', 's.UseBackgroundLevelStreaming'),
    ('streaming', 'LevelStreaming.ShouldReuseUnloadedButStillAroundLevels'),
    # Physics / Anim
    ('physics', 'p.Chaos.Solver.Deterministic'),
    ('physics', 'p.Chaos.AllowCreateBodiesOutsideGameThread'),
    ('physics', 'p.AsyncSceneEnabled'),
    ('anim', 'a.ParallelAnimEvaluation'),
    ('anim', 'a.ParallelAnimUpdate'),
    ('anim', 'a.URO.Enable'),
    # Lumen / Nanite
    ('lumen', 'r.Lumen.Scene.Lighting.AsyncCompute'),
    ('lumen', 'r.LumenScene.SurfaceCache.CardCaptureRefreshFraction'),
    ('nanite', 'r.Nanite.Streaming.Async'),
]


def find_exact_utf16_rvas(img: PeImage, names: list[tuple[str, str]]) -> dict[int, tuple[str, str]]:
    va, rdata = img.section_bytes('.rdata')
    if va is None:
        return {}
    found: dict[int, tuple[str, str]] = {}
    for area, name in names:
        needle = name.encode('utf-16le') + b'\x00\x00'
        pos = rdata.find(needle)
        if pos >= 0:
            found[va + pos] = (area, name)
    return found


def scan_text_xrefs(img: PeImage, target_rvas: set[int]) -> dict[int, list[int]]:
    text_va, text = img.section_bytes('.text')
    if text_va is None or not target_rvas:
        return {}
    hits: dict[int, list[int]] = {rva: [] for rva in target_rvas}
    limit = len(text) - 7
    for m in LEA_RIP_RX.finditer(text):
        off = m.start()
        if off > limit:
            break
        disp = struct.unpack_from('<i', text, off + 3)[0]
        target = text_va + off + 7 + disp
        if target in target_rvas:
            hits[target].append(text_va + off)
    return hits


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('exe', nargs='?', help='Path to Stalker2-Win64-Shipping.exe')
    args = ap.parse_args()

    exe_path = Path(args.exe) if args.exe else find_steam_exe()
    if not exe_path or not exe_path.exists():
        raise SystemExit('Could not locate Stalker2-Win64-Shipping.exe')

    img = PeImage(exe_path)
    print(f'Target: {img.path} (TimeDateStamp=0x{img.timestamp:08X}, SizeOfImage=0x{img.size_of_image:X})')

    rva_map = find_exact_utf16_rvas(img, CANDIDATES)
    xrefs = scan_text_xrefs(img, set(rva_map.keys()))

    found_names = {name for _, name in rva_map.values()}
    for area, name in CANDIDATES:
        if name not in found_names:
            print(f'[MISS ] [{area:<9}] {name}')
            continue
        rva = next(r for r, (_, nm) in rva_map.items() if nm == name)
        refs = xrefs.get(rva, [])
        ref_str = ', '.join(f'exe+0x{x:07X}' for x in refs[:6])
        if len(refs) > 6:
            ref_str += f' (+{len(refs) - 6} more)'
        print(f'[FOUND] [{area:<9}] {name:<54} rdata=0x{rva:07X}  xrefs({len(refs)}): {ref_str}')

    print(f'Summary: {len(rva_map)}/{len(CANDIDATES)} candidate CVar strings present in .rdata')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())

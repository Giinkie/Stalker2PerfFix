#!/usr/bin/env python3
"""Analyze PresentMon v1/v2 CSV captures and compare Stock vs Fix A/B runs.

Standard library only.
"""
from __future__ import annotations

import argparse
import csv
import io
import math
import statistics
import sys
from dataclasses import dataclass
from pathlib import Path

FRAME_TIME_COLS = ('FrameTime', 'MsBetweenPresents', 'MsBetweenDisplayChange')
CPU_BUSY_COLS = ('CPUBusy', 'MsCPUBusy')
GPU_BUSY_COLS = ('GPUBusy', 'MsGPUActive')
DISPLAY_LAT_COLS = ('DisplayLatency', 'MsUntilDisplayed')


@dataclass
class BenchMetrics:
    frames: int
    duration_s: float
    avg_fps: float
    median_fps: float
    low_1_fps: float
    low_01_fps: float
    avg_ft_ms: float
    p95_ft_ms: float
    p99_ft_ms: float
    max_ft_ms: float
    mean_abs_dft_ms: float
    pct_over_16_7: float
    hitches_33ms: int
    hitches_50ms: int
    hitches_100ms: int
    avg_cpu_busy_ms: float | None
    avg_gpu_busy_ms: float | None
    avg_display_lat_ms: float | None


def percentile(sorted_vals: list[float], pct: float) -> float:
    if not sorted_vals:
        return 0.0
    if len(sorted_vals) == 1:
        return sorted_vals[0]
    k = (len(sorted_vals) - 1) * (pct / 100.0)
    f = math.floor(k)
    c = math.ceil(k)
    if f == c:
        return sorted_vals[int(k)]
    return sorted_vals[f] * (c - k) + sorted_vals[c] * (k - f)


def parse_float(val: str | None) -> float | None:
    if val is None:
        return None
    s = val.strip()
    if not s or s.upper() in ('NA', 'NAN', 'INF', '-INF'):
        return None
    try:
        x = float(s)
        return x if math.isfinite(x) and x > 0.0 else None
    except ValueError:
        return None


def pick_column(fieldnames: list[str], candidates: tuple[str, ...]) -> str | None:
    lower_map = {name.strip().lower(): name for name in fieldnames}
    for cand in candidates:
        if cand.lower() in lower_map:
            return lower_map[cand.lower()]
    return None


def load_csv_series(path: Path | io.StringIO) -> tuple[list[float], list[float], list[float], list[float]]:
    if isinstance(path, io.StringIO):
        reader = csv.DictReader(path)
        return _read_rows(reader)
    with path.open('r', encoding='utf-8-sig', newline='') as f:
        reader = csv.DictReader(f)
        return _read_rows(reader)


def _read_rows(reader: csv.DictReader[str]) -> tuple[list[float], list[float], list[float], list[float]]:
    if not reader.fieldnames:
        raise ValueError('CSV has no header row')
    ft_col = pick_column(list(reader.fieldnames), FRAME_TIME_COLS)
    if not ft_col:
        raise ValueError(f'No frame time column found in headers: {reader.fieldnames}')
    cpu_col = pick_column(list(reader.fieldnames), CPU_BUSY_COLS)
    gpu_col = pick_column(list(reader.fieldnames), GPU_BUSY_COLS)
    disp_col = pick_column(list(reader.fieldnames), DISPLAY_LAT_COLS)

    fts: list[float] = []
    cpus: list[float] = []
    gpus: list[float] = []
    disps: list[float] = []
    for row in reader:
        ft = parse_float(row.get(ft_col))
        if ft is None:
            continue
        fts.append(ft)
        if cpu_col:
            c = parse_float(row.get(cpu_col))
            if c is not None:
                cpus.append(c)
        if gpu_col:
            g = parse_float(row.get(gpu_col))
            if g is not None:
                gpus.append(g)
        if disp_col:
            d = parse_float(row.get(disp_col))
            if d is not None:
                disps.append(d)
    return fts, cpus, gpus, disps


def compute_metrics(
    fts: list[float],
    cpus: list[float],
    gpus: list[float],
    disps: list[float] | None = None,
    dft_sum: float | None = None,
    dft_count: int | None = None,
) -> BenchMetrics:
    if not fts:
        raise ValueError('No valid frame samples found')
    s_fts = sorted(fts)
    total_ms = sum(fts)
    avg_ft = total_ms / len(fts)
    med_ft = statistics.median(s_fts)
    p95 = percentile(s_fts, 95.0)
    p99 = percentile(s_fts, 99.0)
    p999 = percentile(s_fts, 99.9)
    max_ft = s_fts[-1]
    over_16_7_ms = sum(x for x in fts if x > 16.6667)

    if dft_sum is None or dft_count is None:
        dft_count = max(0, len(fts) - 1)
        dft_sum = sum(abs(fts[i + 1] - fts[i]) for i in range(dft_count))
    mean_abs_dft = (dft_sum / dft_count) if dft_count > 0 else 0.0

    return BenchMetrics(
        frames=len(fts),
        duration_s=total_ms / 1000.0,
        avg_fps=1000.0 / avg_ft,
        median_fps=1000.0 / med_ft,
        low_1_fps=1000.0 / p99,
        low_01_fps=1000.0 / p999,
        avg_ft_ms=avg_ft,
        p95_ft_ms=p95,
        p99_ft_ms=p99,
        max_ft_ms=max_ft,
        mean_abs_dft_ms=mean_abs_dft,
        pct_over_16_7=(over_16_7_ms / total_ms) * 100.0 if total_ms > 0 else 0.0,
        hitches_33ms=sum(1 for x in fts if x >= 33.3333),
        hitches_50ms=sum(1 for x in fts if x >= 50.0),
        hitches_100ms=sum(1 for x in fts if x >= 100.0),
        avg_cpu_busy_ms=(sum(cpus) / len(cpus)) if cpus else None,
        avg_gpu_busy_ms=(sum(gpus) / len(gpus)) if gpus else None,
        avg_display_lat_ms=(sum(disps) / len(disps)) if disps else None,
    )


def aggregate_files(paths: list[Path]) -> BenchMetrics:
    all_fts: list[float] = []
    all_cpus: list[float] = []
    all_gpus: list[float] = []
    all_disps: list[float] = []
    dft_sum = 0.0
    dft_count = 0
    for p in paths:
        fts, cpus, gpus, disps = load_csv_series(p)
        if len(fts) > 1:
            dft_sum += sum(abs(fts[i + 1] - fts[i]) for i in range(len(fts) - 1))
            dft_count += len(fts) - 1
        all_fts.extend(fts)
        all_cpus.extend(cpus)
        all_gpus.extend(gpus)
        all_disps.extend(disps)
    return compute_metrics(all_fts, all_cpus, all_gpus, all_disps, dft_sum=dft_sum, dft_count=dft_count)


def hitches_per_min(count: int, duration_s: float) -> float:
    return (count / duration_s) * 60.0 if duration_s > 0.0 else 0.0


def print_single(label: str, m: BenchMetrics) -> None:
    print(f'=== {label} ({m.frames} frames, {m.duration_s:.2f}s) ===')
    print(f'  FPS        : avg={m.avg_fps:.2f}  median={m.median_fps:.2f}  1%_low={m.low_1_fps:.2f}  0.1%_low={m.low_01_fps:.2f}')
    print(
        f'  FrameTime  : avg={m.avg_ft_ms:.2f} ms  p95={m.p95_ft_ms:.2f} ms  '
        f'p99={m.p99_ft_ms:.2f} ms  max={m.max_ft_ms:.2f} ms  jitter(|dFT|)={m.mean_abs_dft_ms:.2f} ms'
    )
    r33 = hitches_per_min(m.hitches_33ms, m.duration_s)
    r50 = hitches_per_min(m.hitches_50ms, m.duration_s)
    r100 = hitches_per_min(m.hitches_100ms, m.duration_s)
    print(
        f'  Hitches    : >16.7ms={m.pct_over_16_7:.1f}% time  '
        f'>=33.3ms={m.hitches_33ms} ({r33:.1f}/m)  '
        f'>=50ms={m.hitches_50ms} ({r50:.1f}/m)  '
        f'>=100ms={m.hitches_100ms} ({r100:.1f}/m)'
    )
    if m.avg_cpu_busy_ms is not None or m.avg_gpu_busy_ms is not None or m.avg_display_lat_ms is not None:
        cpu_s = f'{m.avg_cpu_busy_ms:.2f} ms' if m.avg_cpu_busy_ms is not None else 'n/a'
        gpu_s = f'{m.avg_gpu_busy_ms:.2f} ms' if m.avg_gpu_busy_ms is not None else 'n/a'
        disp_s = f'  DispLat={m.avg_display_lat_ms:.2f} ms' if m.avg_display_lat_ms is not None else ''
        print(f'  Busy       : CPU={cpu_s}  GPU={gpu_s}{disp_s}')


def pct_delta(base: float, cand: float, higher_is_better: bool) -> str:
    if base == 0:
        return 'n/a'
    d = ((cand - base) / base) * 100.0
    good = (d > 0) if higher_is_better else (d < 0)
    tag = 'better' if abs(d) >= 0.05 and good else ('worse' if abs(d) >= 0.05 else 'same')
    return f'{d:+6.2f}% ({tag})'


def print_ab(base: BenchMetrics, cand: BenchMetrics) -> None:
    print(f'=== A/B Comparison (Baseline {base.frames} frames, {base.duration_s:.1f}s vs Candidate {cand.frames} frames, {cand.duration_s:.1f}s) ===')
    b33 = hitches_per_min(base.hitches_33ms, base.duration_s)
    c33 = hitches_per_min(cand.hitches_33ms, cand.duration_s)
    b50 = hitches_per_min(base.hitches_50ms, base.duration_s)
    c50 = hitches_per_min(cand.hitches_50ms, cand.duration_s)
    rows = [
        ('Avg FPS', f'{base.avg_fps:.2f}', f'{cand.avg_fps:.2f}', pct_delta(base.avg_fps, cand.avg_fps, True)),
        ('1% Low FPS', f'{base.low_1_fps:.2f}', f'{cand.low_1_fps:.2f}', pct_delta(base.low_1_fps, cand.low_1_fps, True)),
        ('0.1% Low FPS', f'{base.low_01_fps:.2f}', f'{cand.low_01_fps:.2f}', pct_delta(base.low_01_fps, cand.low_01_fps, True)),
        ('Avg FrameTime ms', f'{base.avg_ft_ms:.2f}', f'{cand.avg_ft_ms:.2f}', pct_delta(base.avg_ft_ms, cand.avg_ft_ms, False)),
        ('P99 FrameTime ms', f'{base.p99_ft_ms:.2f}', f'{cand.p99_ft_ms:.2f}', pct_delta(base.p99_ft_ms, cand.p99_ft_ms, False)),
        ('Max FrameTime ms', f'{base.max_ft_ms:.2f}', f'{cand.max_ft_ms:.2f}', pct_delta(base.max_ft_ms, cand.max_ft_ms, False)),
        ('Mean |dFT| ms', f'{base.mean_abs_dft_ms:.2f}', f'{cand.mean_abs_dft_ms:.2f}', pct_delta(base.mean_abs_dft_ms, cand.mean_abs_dft_ms, False)),
        ('Time >16.7ms %', f'{base.pct_over_16_7:.1f}%', f'{cand.pct_over_16_7:.1f}%', pct_delta(base.pct_over_16_7, cand.pct_over_16_7, False)),
        ('Hitches >=33.3/m', f'{b33:.1f} ({base.hitches_33ms})', f'{c33:.1f} ({cand.hitches_33ms})', pct_delta(b33, c33, False)),
        ('Hitches >=50/m', f'{b50:.1f} ({base.hitches_50ms})', f'{c50:.1f} ({cand.hitches_50ms})', pct_delta(b50, c50, False)),
    ]
    if base.hitches_100ms > 0 or cand.hitches_100ms > 0:
        b100 = hitches_per_min(base.hitches_100ms, base.duration_s)
        c100 = hitches_per_min(cand.hitches_100ms, cand.duration_s)
        rows.append(('Hitches >=100/m', f'{b100:.1f} ({base.hitches_100ms})', f'{c100:.1f} ({cand.hitches_100ms})', pct_delta(b100, c100, False)))
    if base.avg_cpu_busy_ms is not None and cand.avg_cpu_busy_ms is not None:
        rows.append(('Avg CPU Busy ms', f'{base.avg_cpu_busy_ms:.2f}', f'{cand.avg_cpu_busy_ms:.2f}', pct_delta(base.avg_cpu_busy_ms, cand.avg_cpu_busy_ms, False)))
    if base.avg_gpu_busy_ms is not None and cand.avg_gpu_busy_ms is not None:
        rows.append(('Avg GPU Busy ms', f'{base.avg_gpu_busy_ms:.2f}', f'{cand.avg_gpu_busy_ms:.2f}', pct_delta(base.avg_gpu_busy_ms, cand.avg_gpu_busy_ms, False)))
    if base.avg_display_lat_ms is not None and cand.avg_display_lat_ms is not None:
        rows.append(('Avg DisplayLat ms', f'{base.avg_display_lat_ms:.2f}', f'{cand.avg_display_lat_ms:.2f}', pct_delta(base.avg_display_lat_ms, cand.avg_display_lat_ms, False)))

    print(f'  {"Metric":<18} {"Baseline":>14} {"Candidate":>14}   {"Delta"}')
    print(f'  {"-"*18} {"-"*14} {"-"*14}   {"-"*18}')
    for name, b_s, c_s, d_s in rows:
        print(f'  {name:<18} {b_s:>14} {c_s:>14}   {d_s}')


def run_medians(runs: list[BenchMetrics]) -> dict[str, float]:
    out = {
        'avg_fps': statistics.median(r.avg_fps for r in runs),
        'low_1_fps': statistics.median(r.low_1_fps for r in runs),
        'low_01_fps': statistics.median(r.low_01_fps for r in runs),
        'max_ft_ms': statistics.median(r.max_ft_ms for r in runs),
        'mean_abs_dft_ms': statistics.median(r.mean_abs_dft_ms for r in runs),
        'pct_over_16_7': statistics.median(r.pct_over_16_7 for r in runs),
        'h33_m': statistics.median(hitches_per_min(r.hitches_33ms, r.duration_s) for r in runs),
        'h50_m': statistics.median(hitches_per_min(r.hitches_50ms, r.duration_s) for r in runs),
        'h100_m': statistics.median(hitches_per_min(r.hitches_100ms, r.duration_s) for r in runs),
    }
    cpus = [r.avg_cpu_busy_ms for r in runs if r.avg_cpu_busy_ms is not None]
    gpus = [r.avg_gpu_busy_ms for r in runs if r.avg_gpu_busy_ms is not None]
    disps = [r.avg_display_lat_ms for r in runs if r.avg_display_lat_ms is not None]
    if len(cpus) == len(runs):
        out['cpu_busy'] = statistics.median(cpus)
    if len(gpus) == len(runs):
        out['gpu_busy'] = statistics.median(gpus)
    if len(disps) == len(runs):
        out['display_lat'] = statistics.median(disps)
    return out


def print_run_medians(label: str, runs: list[BenchMetrics]) -> None:
    med = run_medians(runs)
    print(f'=== {label} Cross-Run Medians ({len(runs)} runs) ===')
    print(
        f'  FPS        : avg={med["avg_fps"]:.2f} ({min(r.avg_fps for r in runs):.2f}..{max(r.avg_fps for r in runs):.2f})  '
        f'1%_low={med["low_1_fps"]:.2f}  0.1%_low={med["low_01_fps"]:.2f}'
    )
    print(
        f'  FrameTime  : max={med["max_ft_ms"]:.2f} ms  jitter(|dFT|)={med["mean_abs_dft_ms"]:.2f} ms  '
        f'>16.7ms={med["pct_over_16_7"]:.1f}%  >=33.3/m={med["h33_m"]:.1f}  >=50/m={med["h50_m"]:.1f}  >=100/m={med["h100_m"]:.1f}'
    )
    if 'cpu_busy' in med or 'gpu_busy' in med or 'display_lat' in med:
        c = f'{med["cpu_busy"]:.2f} ms' if 'cpu_busy' in med else 'n/a'
        g = f'{med["gpu_busy"]:.2f} ms' if 'gpu_busy' in med else 'n/a'
        d = f'  DispLat={med["display_lat"]:.2f} ms' if 'display_lat' in med else ''
        print(f'  Busy       : CPU={c}  GPU={g}{d}')


def print_ab_medians(base_runs: list[BenchMetrics], cand_runs: list[BenchMetrics]) -> None:
    bm = run_medians(base_runs)
    cm = run_medians(cand_runs)
    print(f'=== Cross-Run Median A/B (Baseline {len(base_runs)} runs vs Candidate {len(cand_runs)} runs) ===')
    rows = [
        ('Median Avg FPS', f'{bm["avg_fps"]:.2f}', f'{cm["avg_fps"]:.2f}', pct_delta(bm['avg_fps'], cm['avg_fps'], True)),
        ('Median 1% Low', f'{bm["low_1_fps"]:.2f}', f'{cm["low_1_fps"]:.2f}', pct_delta(bm['low_1_fps'], cm['low_1_fps'], True)),
        ('Median 0.1% Low', f'{bm["low_01_fps"]:.2f}', f'{cm["low_01_fps"]:.2f}', pct_delta(bm['low_01_fps'], cm['low_01_fps'], True)),
        ('Median Max FT ms', f'{bm["max_ft_ms"]:.2f}', f'{cm["max_ft_ms"]:.2f}', pct_delta(bm['max_ft_ms'], cm['max_ft_ms'], False)),
        ('Median |dFT| ms', f'{bm["mean_abs_dft_ms"]:.2f}', f'{cm["mean_abs_dft_ms"]:.2f}', pct_delta(bm['mean_abs_dft_ms'], cm['mean_abs_dft_ms'], False)),
        ('Median >=33.3/m', f'{bm["h33_m"]:.1f}', f'{cm["h33_m"]:.1f}', pct_delta(bm['h33_m'], cm['h33_m'], False)),
        ('Median >=50/m', f'{bm["h50_m"]:.1f}', f'{cm["h50_m"]:.1f}', pct_delta(bm['h50_m'], cm['h50_m'], False)),
    ]
    if bm['h100_m'] > 0 or cm['h100_m'] > 0:
        rows.append(('Median >=100/m', f'{bm["h100_m"]:.1f}', f'{cm["h100_m"]:.1f}', pct_delta(bm['h100_m'], cm['h100_m'], False)))
    if 'cpu_busy' in bm and 'cpu_busy' in cm:
        rows.append(('Median CPU Busy ms', f'{bm["cpu_busy"]:.2f}', f'{cm["cpu_busy"]:.2f}', pct_delta(bm['cpu_busy'], cm['cpu_busy'], False)))
    if 'gpu_busy' in bm and 'gpu_busy' in cm:
        rows.append(('Median GPU Busy ms', f'{bm["gpu_busy"]:.2f}', f'{cm["gpu_busy"]:.2f}', pct_delta(bm['gpu_busy'], cm['gpu_busy'], False)))
    if 'display_lat' in bm and 'display_lat' in cm:
        rows.append(('Median DispLat ms', f'{bm["display_lat"]:.2f}', f'{cm["display_lat"]:.2f}', pct_delta(bm['display_lat'], cm['display_lat'], False)))
    print(f'  {"Metric":<18} {"Baseline":>14} {"Candidate":>14}   {"Delta"}')
    print(f'  {"-"*18} {"-"*14} {"-"*14}   {"-"*18}')
    for name, b_s, c_s, d_s in rows:
        print(f'  {name:<18} {b_s:>14} {c_s:>14}   {d_s}')


def run_selftest() -> int:
    stock_csv = io.StringIO(
        'Application,FrameTime,CPUBusy,GPUBusy\n'
        + ''.join('Stalker2,16.0,11.0,14.0\n' for _ in range(95))
        + 'Stalker2,40.0,35.0,15.0\n'
        + 'Stalker2,55.0,50.0,16.0\n'
        + 'Stalker2,20.0,15.0,14.0\n'
        + 'Stalker2,20.0,15.0,14.0\n'
        + 'Stalker2,16.0,11.0,14.0\n'
    )
    fix_csv = io.StringIO(
        'Application,FrameTime,CPUBusy,GPUBusy\n'
        + ''.join('Stalker2,13.0,9.0,12.0\n' for _ in range(99))
        + 'Stalker2,25.0,18.0,13.0\n'
    )
    s_fts, s_cpus, s_gpus, s_disps = load_csv_series(stock_csv)
    m_stock = compute_metrics(s_fts, s_cpus, s_gpus, s_disps)
    m_stock_2x = compute_metrics(s_fts * 2, s_cpus * 2, s_gpus * 2, s_disps * 2)
    m_fix = compute_metrics(*load_csv_series(fix_csv))
    assert m_stock.frames == 100
    assert m_stock.hitches_33ms == 2
    assert m_stock.hitches_50ms == 1
    assert abs(m_stock.max_ft_ms - 55.0) < 1e-6
    assert math.isfinite(m_stock.mean_abs_dft_ms) and m_stock.mean_abs_dft_ms > 0.0
    assert m_fix.hitches_33ms == 0
    assert m_fix.avg_fps > m_stock.avg_fps
    r1 = hitches_per_min(m_stock.hitches_33ms, m_stock.duration_s)
    r2 = hitches_per_min(m_stock_2x.hitches_33ms, m_stock_2x.duration_s)
    assert abs(r1 - r2) < 1e-6
    assert pct_delta(r1, r2, False).strip().startswith('+0.00% (same)')
    med = run_medians([m_stock, m_fix])
    assert abs(med['avg_fps'] - ((m_stock.avg_fps + m_fix.avg_fps) / 2.0)) < 1e-6
    print_ab(m_stock, m_fix)
    print('PASS analyze_bench.py selftest')
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('files', nargs='*', help='PresentMon CSV file(s) to summarize')
    ap.add_argument('--baseline', nargs='+', help='Baseline (stock) CSV file(s)')
    ap.add_argument('--candidate', nargs='+', help='Candidate (fix) CSV file(s)')
    ap.add_argument('--per-run', action='store_true', help='Print per-run breakdown and cross-run medians')
    ap.add_argument('--selftest', action='store_true', help='Run built-in synthetic CSV verification')
    args = ap.parse_args()

    if args.selftest:
        return run_selftest()

    if args.baseline or args.candidate:
        if not (args.baseline and args.candidate):
            raise SystemExit('Provide both --baseline and --candidate for A/B comparison')
        base_paths = [Path(p) for p in args.baseline]
        cand_paths = [Path(p) for p in args.candidate]
        base_m = aggregate_files(base_paths)
        cand_m = aggregate_files(cand_paths)
        if args.per_run:
            for p in base_paths:
                print_single(f'Baseline: {p.name}', aggregate_files([p]))
            for p in cand_paths:
                print_single(f'Candidate: {p.name}', aggregate_files([p]))
        print_ab(base_m, cand_m)
        if len(base_paths) > 1 or len(cand_paths) > 1:
            base_runs = [aggregate_files([p]) for p in base_paths]
            cand_runs = [aggregate_files([p]) for p in cand_paths]
            print_ab_medians(base_runs, cand_runs)
        return 0

    if not args.files:
        ap.print_help()
        return 1

    paths = [Path(p) for p in args.files]
    per_runs: list[BenchMetrics] = []
    for p in paths:
        m = aggregate_files([p])
        per_runs.append(m)
        print_single(p.name, m)
    if len(paths) > 1:
        print_single(f'Combined ({len(paths)} runs)', aggregate_files(paths))
        if args.per_run:
            print_run_medians('Summary', per_runs)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())

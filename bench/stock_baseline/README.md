# Canonical Stock Baseline (`Enabled=0`)

This directory holds the canonical unmodded (`[General] Enabled=0`) PresentMon v2 CSV captures across all four graphics presets, collected with deterministic **UE4SS `Stalker2Bench` + `Bench-Auto.ps1`** runs.

## Layout & Fixed Settings
- Subdirectories: `Low/`, `Med/`, `High/`, `Ultra/`
- Fixed settings across every run:
  - **Preset:** `Low` / `Med` / `High` / `Ultra`
  - **Display & Camera:** `1920x1080`, `No V-Sync`, `Max FOV`
  - **Upscaling & FG:** `FSR Quality` + `FSR Frame Generation ON`
  - **Effects & World Sliders:** `Light Shafts ON`, `Max View Distance`, `Max Simulation Distance`
  - **Mod disabled:** `[General] Enabled=0` in game `Win64\Stalker2PerfFix.ini` (with a full game restart after toggling)

## Capture Workflow (`tools\Bench-Auto.ps1` + `F9` / `F10` / `F12`)
Default `-Runs 2` runs both scenarios in one session (`1 × Sweep` on Save #1 + `1 × Run` on Save #2), each waiting **120s** (for UE4SS `Sync` & shader/streaming warmup) before recording a single CSV:
- **`F9` (Sweep):** `60 × 30s` continuous `360°` camera sweeps (`1800s` = `30m`, `21,600°` total) -> `<label>_sweep_*.csv`
- **`F10` (Run):** `30 × 60s` cycles = `2 × [15s W+Shift + 12.5s stamina rest + 2.5s 180° turn]` (`1800s` = `30m`) -> `<label>_run_*.csv`
- **`F12`:** abort active warmup or run cleanly

*(Note: earlier `low_stock` and `med_stock` Run captures used `60` cycles / `60m` before shortening F10 to `30` cycles / `30m`; they remain directly comparable because `analyze_bench.py` normalizes hitches per minute (`/m`).)*

Run `Bench-Auto.ps1` once per preset (`-Runs 2` is the default):
```powershell
powershell -ExecutionPolicy Bypass -File tools\Bench-Auto.ps1 -Label low_stock   -OutDir bench\stock_baseline\Low
powershell -ExecutionPolicy Bypass -File tools\Bench-Auto.ps1 -Label med_stock   -OutDir bench\stock_baseline\Med
powershell -ExecutionPolicy Bypass -File tools\Bench-Auto.ps1 -Label high_stock  -OutDir bench\stock_baseline\High
powershell -ExecutionPolicy Bypass -File tools\Bench-Auto.ps1 -Label ultra_stock -OutDir bench\stock_baseline\Ultra
```

Candidate (`Enabled=1`) runs go into `bench\results\` (`-OutDir` omitted) and are compared via `tools\analyze_bench.py`:
```powershell
$py = "$env:LOCALAPPDATA\Programs\Python\Python312\python.exe"
$b = @(Get-ChildItem bench\stock_baseline\Med\*_sweep_*.csv | ForEach-Object FullName)
$c = @(Get-ChildItem bench\results\med_mod_sweep_*.csv | ForEach-Object FullName)
& $py tools\analyze_bench.py --baseline $b --candidate $c --per-run
```

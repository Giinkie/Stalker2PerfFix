<#
.SYNOPSIS
  Automated deterministic multi-cycle benchmark orchestrator pairing UE4SS Stalker2Bench + PresentMon v2.

.DESCRIPTION
  Default -Runs 2 captures 1 Sweep (F9) + 1 Run/Walk (F10) in one session:
  - F9  (Sweep): 120s warmup + 60 x 30s (360 deg each = 21600 deg, 1800s total) -> 1 CSV
  - F10 (Run)  : 120s warmup + 30 cycles x 60s (2 x [15s W+Shift + 12.5s rest + 2.5s 180-deg turn], 1800s total) -> 1 CSV
  - F12        : abort active warmup/run cleanly
  Starts PresentMon v2 automatically when warmup ends (no UAC popup mid-run),
  drives hardware scan-code W + LShift only during the 15s sprint windows while the game is foreground,
  displays a live 1-second warmup countdown and cycle X/60 or X/30 ticker, and plays audible chimes.
#>
[CmdletBinding()]
param(
    [string]$Label = 'auto',
    [int]$Runs = 2,
    [int]$Warmup = 120,
    [int]$SweepCycles = 60,
    [int]$RunCycles = 30,
    [int]$SweepSec = 30,
    [double]$LegSec = 15.0,
    [double]$RestSec = 12.5,
    [double]$TurnSec = 2.5,
    [switch]$QuickTest,
    [string]$OutDir,
    [string]$GameDir,
    [switch]$NoBeep,
    [switch]$ElevatedChild
)

$ErrorActionPreference = 'Stop'

if ($QuickTest) {
    if (-not $PSBoundParameters.ContainsKey('Warmup'))      { $Warmup      = 5 }
    if (-not $PSBoundParameters.ContainsKey('SweepCycles')) { $SweepCycles = 2 }
    if (-not $PSBoundParameters.ContainsKey('RunCycles'))   { $RunCycles   = 2 }
    if (-not $PSBoundParameters.ContainsKey('SweepSec'))    { $SweepSec    = 15 }
    if (-not $PSBoundParameters.ContainsKey('LegSec'))      { $LegSec      = 5.0 }
    if (-not $PSBoundParameters.ContainsKey('RestSec'))     { $RestSec     = 3.0 }
    if (-not $PSBoundParameters.ContainsKey('TurnSec'))     { $TurnSec     = 2.0 }
}

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)

if (-not $isAdmin) {
    Write-Host 'Elevating Bench-Auto.ps1 once so PresentMon captures silently without stealing focus...'
    $fwd = New-Object System.Collections.Generic.List[string]
    $fwd.Add('-ExecutionPolicy')
    $fwd.Add('Bypass')
    $fwd.Add('-File')
    $fwd.Add("`"$PSCommandPath`"")
    $fwd.Add('-Label');       $fwd.Add("`"$Label`"")
    $fwd.Add('-Runs');        $fwd.Add("$Runs")
    $fwd.Add('-Warmup');      $fwd.Add("$Warmup")
    $fwd.Add('-SweepCycles'); $fwd.Add("$SweepCycles")
    $fwd.Add('-RunCycles');   $fwd.Add("$RunCycles")
    $fwd.Add('-SweepSec');    $fwd.Add("$SweepSec")
    $fwd.Add('-LegSec');   $fwd.Add(([string]$LegSec).Replace(',', '.'))
    $fwd.Add('-RestSec');  $fwd.Add(([string]$RestSec).Replace(',', '.'))
    $fwd.Add('-TurnSec');  $fwd.Add(([string]$TurnSec).Replace(',', '.'))
    if ($OutDir)    { $fwd.Add('-OutDir');  $fwd.Add("`"$OutDir`"") }
    if ($GameDir)   { $fwd.Add('-GameDir'); $fwd.Add("`"$GameDir`"") }
    if ($NoBeep)    { $fwd.Add('-NoBeep') }
    if ($QuickTest) { $fwd.Add('-QuickTest') }
    $fwd.Add('-ElevatedChild')

    $child = Start-Process -FilePath 'powershell.exe' -ArgumentList ($fwd -join ' ') -Verb RunAs -Wait -PassThru
    exit $child.ExitCode
}

$repoRoot = Split-Path -Parent $PSScriptRoot
$resolvedOut = if ($OutDir) { $OutDir } else { Join-Path $repoRoot 'bench\results' }
New-Item -ItemType Directory -Force $resolvedOut | Out-Null

$env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User')
$pmCmd = Get-Command presentmon -ErrorAction SilentlyContinue
if (-not $pmCmd) {
    throw 'presentmon.exe not found in PATH. Install Intel.PresentMon.Console first.'
}

function Resolve-Python3 {
    $candidates = New-Object System.Collections.Generic.List[string]
    foreach ($cmdName in @('python3', 'python')) {
        $cmd = Get-Command $cmdName -ErrorAction SilentlyContinue
        if ($cmd -and $cmd.Source -and ($cmd.Source -notlike '*\WindowsApps\*')) {
            $candidates.Add($cmd.Source)
        }
    }
    $localDirs = Get-ChildItem (Join-Path $env:LOCALAPPDATA 'Programs\Python\Python3*') -Directory -ErrorAction SilentlyContinue |
        Sort-Object Name -Descending
    foreach ($d in $localDirs) {
        $exe = Join-Path $d.FullName 'python.exe'
        if (Test-Path -LiteralPath $exe) { $candidates.Add($exe) }
    }
    foreach ($c in ($candidates | Select-Object -Unique)) {
        return $c
    }
    throw 'Python 3 executable not found.'
}

$pyExe = Resolve-Python3
$analyzePy = Join-Path $PSScriptRoot 'analyze_bench.py'

. (Join-Path $PSScriptRoot 'GamePaths.ps1')
$game = Get-Stalker2Game -GameDir $GameDir
$modDir = Join-Path $game.UE4SSDir 'Mods\Stalker2Bench'
if (-not (Test-Path -LiteralPath (Join-Path $modDir 'Scripts\main.lua'))) {
    throw "Stalker2Bench is not installed at $modDir. Run tools\Install-BenchMod.ps1 first."
}

$cfgPath   = Join-Path $modDir 'bench_config.txt'
$statePath = Join-Path $modDir 'bench_state.txt'

function Play-Tone([int]$Freq, [int]$Ms) {
    if ($NoBeep) { return }
    try { [Console]::Beep($Freq, $Ms) } catch { }
}

function Write-StatusLine([string]$Text) {
    $padWidth = 96
    try {
        if ($Host.UI.RawUI -and $Host.UI.RawUI.WindowSize.Width -gt 20) {
            $padWidth = [math]::Min(120, $Host.UI.RawUI.WindowSize.Width - 2)
        }
    } catch { }
    if ($Text.Length -lt $padWidth) {
        $Text = $Text.PadRight($padWidth)
    }
    Write-Host "`r$Text" -NoNewline
}

function Read-BenchState {
    if (-not (Test-Path -LiteralPath $statePath)) { return $null }
    try {
        $raw = Get-Content -LiteralPath $statePath -Raw -ErrorAction Stop
        if (-not $raw) { return $null }
        $map = @{}
        foreach ($tok in ($raw.Trim() -split '\s+')) {
            $kv = $tok -split '=', 2
            if ($kv.Count -eq 2) { $map[$kv[0]] = $kv[1] }
        }
        if (-not $map.ContainsKey('seq')) { return $null }
        $inv = [Globalization.CultureInfo]::InvariantCulture
        return [pscustomobject]@{
            Seq      = [int]$map['seq']
            State    = [string]$map['state']
            Mode     = [string]$map['mode']
            Warmup   = [double]::Parse($map['warmup'], $inv)
            Duration = [double]::Parse($map['duration'], $inv)
            Cycles   = [int]$map['cycles']
            LegSec   = [double]::Parse($map['leg_sec'], $inv)
            RestSec  = if ($map.ContainsKey('rest_sec')) { [double]::Parse($map['rest_sec'], $inv) } else { 0.0 }
            TurnSec  = [double]::Parse($map['turn_sec'], $inv)
        }
    } catch {
        return $null
    }
}

$inputCs = @'
using System;
using System.Diagnostics;
using System.Runtime.InteropServices;

public static class S2BenchInput {
    [StructLayout(LayoutKind.Sequential)]
    struct INPUT {
        public uint type;
        public INPUTUNION u;
    }

    [StructLayout(LayoutKind.Explicit)]
    struct INPUTUNION {
        [FieldOffset(0)] public KEYBDINPUT ki;
        [FieldOffset(0)] public int pad1;
        [FieldOffset(28)] public int padEnd;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct KEYBDINPUT {
        public ushort wVk;
        public ushort wScan;
        public uint dwFlags;
        public uint time;
        public IntPtr dwExtraInfo;
    }

    const uint INPUT_KEYBOARD = 1;
    const uint KEYEVENTF_KEYUP = 0x0002;
    const uint KEYEVENTF_SCANCODE = 0x0008;
    const ushort SC_W = 0x11;
    const ushort SC_LSHIFT = 0x2A;

    static bool s_wDown = false;
    static bool s_shiftDown = false;

    [DllImport("user32.dll", SetLastError = true)]
    static extern uint SendInput(uint nInputs, INPUT[] pInputs, int cbSize);

    [DllImport("user32.dll")]
    static extern IntPtr GetForegroundWindow();

    [DllImport("user32.dll")]
    static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint lpdwProcessId);

    static void SendKey(ushort scan, bool down) {
        INPUT[] arr = new INPUT[1];
        arr[0].type = INPUT_KEYBOARD;
        arr[0].u.ki.wVk = 0;
        arr[0].u.ki.wScan = scan;
        arr[0].u.ki.dwFlags = KEYEVENTF_SCANCODE | (down ? 0u : KEYEVENTF_KEYUP);
        SendInput(1, arr, Marshal.SizeOf(typeof(INPUT)));
    }

    public static void SetKeys(bool wDown, bool shiftDown) {
        if (wDown != s_wDown) {
            SendKey(SC_W, wDown);
            s_wDown = wDown;
        }
        if (shiftDown != s_shiftDown) {
            SendKey(SC_LSHIFT, shiftDown);
            s_shiftDown = shiftDown;
        }
    }

    public static void ReleaseAll() {
        SetKeys(false, false);
    }

    public static bool IsProcessForeground(string procName) {
        IntPtr hwnd = GetForegroundWindow();
        if (hwnd == IntPtr.Zero) return false;
        uint pid = 0;
        GetWindowThreadProcessId(hwnd, out pid);
        if (pid == 0) return false;
        try {
            using (Process p = Process.GetProcessById((int)pid)) {
                return string.Equals(p.ProcessName, procName, StringComparison.OrdinalIgnoreCase);
            }
        } catch {
            return false;
        }
    }
}
'@

if (-not ('S2BenchInput' -as [type])) {
    Add-Type -TypeDefinition $inputCs
}

$inv = [Globalization.CultureInfo]::InvariantCulture
$cfgLines = @(
    "warmup=$($Warmup.ToString($inv))",
    "sweep_cycles=$SweepCycles",
    "sweep_sec=$($SweepSec.ToString($inv))",
    "run_cycles=$RunCycles",
    "run_leg_sec=$($LegSec.ToString($inv))",
    "run_rest_sec=$($RestSec.ToString($inv))",
    "run_turn_sec=$($TurnSec.ToString($inv))"
)
[IO.File]::WriteAllLines($cfgPath, $cfgLines, [Text.Encoding]::ASCII)

$initState = Read-BenchState
$lastSeq = if ($initState) { $initState.Seq } else { 0 }

$sweepTotal = $SweepCycles * $SweepSec
$halfRunSec = $LegSec + $RestSec + $TurnSec
$cycleRunSec = 2.0 * $halfRunSec
$runTotal = [int][math]::Ceiling($RunCycles * $cycleRunSec)
Write-Host ''
Write-Host '================ Stalker2Bench Auto Orchestrator ================' -ForegroundColor Cyan
Write-Host "Label      : $Label | Runs: $Runs | Output: $resolvedOut"
Write-Host "Config/IPC : $cfgPath"
Write-Host "Warmup     : ${Warmup}s | SweepCycles: $SweepCycles | RunCycles: $RunCycles"
Write-Host "F9  Sweep  : $SweepCycles x ${SweepSec}s = ${sweepTotal}s ($([math]::Round($sweepTotal / 60.0, 1))m, $($SweepCycles * 360) deg) -> 1 CSV"
Write-Host "F10 Run    : $RunCycles x ${cycleRunSec}s (2 x [${LegSec}s W+Shift + ${RestSec}s rest + ${TurnSec}s 180-deg]) = ${runTotal}s ($([math]::Round($runTotal / 60.0, 1))m) -> 1 CSV"
Write-Host 'F12 in-game: abort active warmup/run cleanly'
Write-Host '=================================================================' -ForegroundColor Cyan

$completedRuns = New-Object System.Collections.Generic.List[psobject]
$runIdx = 0

try {
    while ($runIdx -lt $Runs) {
        $nextNum = $runIdx + 1
        Write-Host "`n[$nextNum/$Runs] Жду в игре нажатия F9 (Sweep 360) или F10 (Run)..." -ForegroundColor Yellow

        # 1. Wait for ARMED state from UE4SS
        $armed = $null
        while ($true) {
            $st = Read-BenchState
            if ($st -and $st.Seq -gt $lastSeq) {
                $lastSeq = $st.Seq
                if ($st.State -eq 'ARMED') {
                    $armed = $st
                    break
                }
            }
            Start-Sleep -Milliseconds 50
        }

        if ($armed.Mode -eq 'sweep') {
            Play-Tone 880 140
        } else {
            Play-Tone 660 110
            Play-Tone 880 110
        }
        $warmInt = [int][math]::Ceiling($armed.Warmup)
        $modeTag = if ($armed.Mode -eq 'sweep') { 'F9 Sweep' } else { 'F10 Run' }
        Write-Host ("[$nextNum/$Runs] СТАРТ ПРОГРЕВА: $modeTag (${warmInt}s -> $($armed.Duration)s / $($armed.Cycles) кругов). F12 = отмена") -ForegroundColor Green

        # 2. Wait for RUNNING (after warmup) or ABORTED with live 1-second countdown
        $running = $null
        $warmSw = [Diagnostics.Stopwatch]::StartNew()
        $lastWarmSec = -1
        while ($true) {
            $st = Read-BenchState
            if ($st -and $st.Seq -gt $lastSeq) {
                $lastSeq = $st.Seq
                if ($st.State -eq 'RUNNING') {
                    Write-Host ''
                    $running = $st
                    break
                } elseif ($st.State -eq 'ABORTED') {
                    Write-Host ''
                    Write-Host "[$nextNum/$Runs] Прогрев отменён в игре (F12)." -ForegroundColor DarkYellow
                    Play-Tone 330 280
                    break
                }
            }
            $remSec = [math]::Max(0, [int][math]::Ceiling($armed.Warmup - $warmSw.Elapsed.TotalSeconds))
            if ($remSec -ne $lastWarmSec) {
                $lastWarmSec = $remSec
                Write-StatusLine ("  [WARMUP] $modeTag | До старта теста: ${remSec}s / ${warmInt}s (F12 = отмена)")
            }
            Start-Sleep -Milliseconds 50
        }

        if (-not $running) { continue }

        # 3. Launch PresentMon v2 immediately at capture start
        $stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
        $safeLabel = ($Label -replace '[^A-Za-z0-9._-]', '_')
        $csvPath = Join-Path $resolvedOut "${safeLabel}_$($running.Mode)_${stamp}.csv"
        $durInt = [int][math]::Ceiling($running.Duration)

        $pmArgs = @(
            '--process_name', 'Stalker2-Win64-Shipping.exe',
            '--output_file', "`"$csvPath`"",
            '--v2_metrics',
            '--no_console_stats',
            '--stop_existing_session',
            '--timed', "$durInt",
            '--terminate_after_timed'
        )

        Play-Tone 1046 90
        Play-Tone 1318 110
        Write-Host "[$nextNum/$Runs] ЗАПИСЬ $($running.Mode) ($($running.Cycles) кругов, ${durInt}s) -> $csvPath" -ForegroundColor Cyan

        $pmProc = Start-Process -FilePath $pmCmd.Source -ArgumentList ($pmArgs -join ' ') -NoNewWindow -PassThru
        $runSw = [Diagnostics.Stopwatch]::StartNew()
        $moveAndRest = $running.LegSec + $running.RestSec
        $slotSec = $moveAndRest + $running.TurnSec
        $sweepSecEff = if ($running.Mode -eq 'sweep' -and $running.Cycles -gt 0) { $running.Duration / $running.Cycles } else { [double]$SweepSec }
        $finalState = 'UNKNOWN'
        $lastUiSec = -1

        try {
            while ($true) {
                $elapsed = $runSw.Elapsed.TotalSeconds

                $st = Read-BenchState
                if ($st -and $st.Seq -gt $lastSeq) {
                    $lastSeq = $st.Seq
                    if ($st.State -eq 'DONE' -or $st.State -eq 'ABORTED') {
                        $finalState = $st.State
                        break
                    }
                }

                if (-not (Get-Process -Name 'Stalker2-Win64-Shipping' -ErrorAction SilentlyContinue)) {
                    $finalState = 'ABORTED'
                    break
                }

                if ($pmProc.HasExited -and $elapsed -gt ($running.Duration + 2.0)) {
                    $finalState = 'DONE'
                    break
                }

                $fg = [S2BenchInput]::IsProcessForeground('Stalker2-Win64-Shipping')
                $phaseTag = ''
                if ($running.Mode -eq 'run') {
                    $cyclePos = $elapsed % $slotSec
                    $wantW = ($elapsed -lt $running.Duration) -and ($cyclePos -ge 0.08) -and ($cyclePos -lt ($running.LegSec - 0.05))
                    $wantShift = $wantW -and ($cyclePos -ge 0.13)
                    if ($fg) {
                        [S2BenchInput]::SetKeys($wantW, $wantShift)
                        if ($cyclePos -lt $running.LegSec) {
                            $phaseTag = 'БЕГ W+Shift'
                        } elseif ($cyclePos -lt $moveAndRest) {
                            $phaseTag = 'ОТДЫХ (стамина)'
                        } else {
                            $phaseTag = 'ПОВОРОТ 180'
                        }
                    } else {
                        [S2BenchInput]::ReleaseAll()
                        $phaseTag = 'ПАУЗА: окно не в фокусе!'
                    }
                }

                $elInt = [int][math]::Floor($elapsed)
                if ($elInt -ne $lastUiSec) {
                    $lastUiSec = $elInt
                    $pct = [math]::Min(100, [int](($elapsed / $running.Duration) * 100))
                    if ($running.Mode -eq 'sweep') {
                        $curCycle = [math]::Min($running.Cycles, [int][math]::Floor($elapsed / $sweepSecEff) + 1)
                        $curDeg = [math]::Min($running.Cycles * 360, [int][math]::Floor(($elapsed / $sweepSecEff) * 360.0))
                        Write-StatusLine ("  [SWEEP] Круг $curCycle/$($running.Cycles) | Поворот: ${curDeg}/$($running.Cycles * 360) deg | Время: ${elInt}s / ${durInt}s ($pct%)")
                    } else {
                        $totalLegs = $running.Cycles * 2
                        $legIdx = [math]::Min($totalLegs, [int][math]::Floor($elapsed / $slotSec) + 1)
                        $curCycle = [math]::Min($running.Cycles, [int][math]::Ceiling($legIdx / 2.0))
                        Write-StatusLine ("  [RUN] Круг $curCycle/$($running.Cycles) (этап $legIdx/$totalLegs | $phaseTag) | Время: ${elInt}s / ${durInt}s ($pct%)")
                    }
                }

                Start-Sleep -Milliseconds 25
            }
        } finally {
            [S2BenchInput]::ReleaseAll()
            Write-Host ''
        }

        if ($finalState -eq 'ABORTED') {
            Write-Host "[$nextNum/$Runs] Прогон отменён (ABORTED)." -ForegroundColor Red
            if (-not $pmProc.HasExited) {
                try { $pmProc.Kill() } catch { }
            }
            if (Test-Path -LiteralPath $csvPath) {
                Remove-Item -LiteralPath $csvPath -Force -ErrorAction SilentlyContinue
            }
            Play-Tone 330 300
            continue
        }

        if (-not $pmProc.HasExited) {
            [void]$pmProc.WaitForExit(15000)
        }

        $actualCsv = $null
        if (Test-Path -LiteralPath $csvPath) {
            $actualCsv = $csvPath
        } else {
            $fallback = Get-ChildItem -LiteralPath $resolvedOut -Filter "${safeLabel}_$($running.Mode)_${stamp}-*.csv" -File -ErrorAction SilentlyContinue |
                Sort-Object LastWriteTime |
                Select-Object -First 1 -ExpandProperty FullName
            if ($fallback) { $actualCsv = $fallback }
        }

        if (-not $actualCsv) {
            Write-Host "[$nextNum/$Runs] WARNING: PresentMon CSV не найден: $csvPath" -ForegroundColor Red
            Play-Tone 330 300
            continue
        }

        $completedRuns.Add([pscustomobject]@{ Mode = $running.Mode; Csv = $actualCsv })
        $runIdx++

        Play-Tone 880 160
        Play-Tone 1175 160
        Play-Tone 1568 350

        Write-Host "[$runIdx/$Runs] ГОТОВО! Файл: $actualCsv" -ForegroundColor Green
        & $pyExe $analyzePy $actualCsv
    }

    if ($completedRuns.Count -gt 0) {
        Write-Host "`n================ Итоги сессии ($($completedRuns.Count) прогон(а)) ================" -ForegroundColor Cyan
        foreach ($r in $completedRuns) {
            Write-Host "  [$($r.Mode)] $($r.Csv)"
        }
        $sweepCsvs = @($completedRuns | Where-Object { $_.Mode -eq 'sweep' } | ForEach-Object Csv)
        $runCsvs   = @($completedRuns | Where-Object { $_.Mode -eq 'run' }   | ForEach-Object Csv)
        if ($sweepCsvs.Count -gt 1) {
            Write-Host "`n--- Сводка Sweep ($($sweepCsvs.Count) шт.) ---" -ForegroundColor Cyan
            & $pyExe $analyzePy --per-run @($sweepCsvs)
        }
        if ($runCsvs.Count -gt 1) {
            Write-Host "`n--- Сводка Run ($($runCsvs.Count) шт.) ---" -ForegroundColor Cyan
            & $pyExe $analyzePy --per-run @($runCsvs)
        }
    }
} finally {
    [S2BenchInput]::ReleaseAll()
}

if ($ElevatedChild) {
    Write-Host ''
    Read-Host 'Все прогоны завершены. Нажми Enter чтобы закрыть окно'
}

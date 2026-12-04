<#
.SYNOPSIS
  Captures one canonical stock baseline run (Enabled=0) into bench\stock_baseline\ (Sweep=F10, Walk=10s delay).
#>
[CmdletBinding()]
param(
    [ValidateSet('Sweep', 'Walk')]
    [string]$Mode = 'Sweep',
    [int]$Duration = 0,
    [int]$Delay = 0,
    [string]$Hotkey = 'F10',
    [switch]$AllowEnabled,
    [switch]$WaitForGame,
    [switch]$NoBeep
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$stockDir = Join-Path $repoRoot 'bench\stock_baseline'
New-Item -ItemType Directory -Force $stockDir | Out-Null

. (Join-Path $PSScriptRoot 'GamePaths.ps1')
$game = Get-Stalker2Game
$iniPath = $game.IniTarget

if (-not $AllowEnabled) {
    if (-not (Test-Path -LiteralPath $iniPath)) {
        throw "Game INI not found at $iniPath. Run Install-PerfFix.ps1 first or pass -AllowEnabled."
    }
    $section = ''
    $enabledVal = $null
    foreach ($rawLine in (Get-Content -LiteralPath $iniPath)) {
        $line = ($rawLine -replace '[;#].*$', '').Trim()
        if (-not $line) { continue }
        if ($line -match '^\[(.+)\]$') {
            $section = $Matches[1].Trim().ToLowerInvariant()
            continue
        }
        if (($section -eq 'general' -or $section -eq '') -and $line -match '^enabled\s*=\s*(.+)$') {
            $enabledVal = $Matches[1].Trim().ToLowerInvariant()
        }
    }
    if ($enabledVal -notin @('0', 'false', 'no', 'off')) {
        throw "Refused: [General] Enabled is not 0 in '$iniPath' (found '$enabledVal'). Set Enabled=0 before recording stock_baseline runs, or pass -AllowEnabled."
    }
}

$resolvedDuration = if ($Duration -gt 0) { $Duration } elseif ($Mode -eq 'Sweep') { 31 } else { 45 }
$resolvedDelay = if ($Delay -gt 0) { $Delay } elseif ($Mode -eq 'Sweep') { 5 } else { 10 }
$label = if ($Mode -eq 'Sweep') { 'stock_sweep' } else { 'stock_walk' }

if ($Mode -eq 'Sweep') {
    $measureParams = @{
        Label    = $label
        Duration = $resolvedDuration
        Delay    = $resolvedDelay
        Hotkey   = $Hotkey
        OutDir   = $stockDir
    }
    if ($WaitForGame) { $measureParams.WaitForGame = $true }
    & (Join-Path $PSScriptRoot 'Bench-Measure.ps1') @measureParams
} else {
    $walkParams = @{
        Label    = $label
        Duration = $resolvedDuration
        Delay    = $resolvedDelay
        OutDir   = $stockDir
    }
    if ($WaitForGame) { $walkParams.WaitForGame = $true }
    if ($NoBeep) { $walkParams.NoBeep = $true }
    & (Join-Path $PSScriptRoot 'Bench-Walk.ps1') @walkParams
}

$allCsv = @(
    Get-ChildItem -LiteralPath $stockDir -Filter "${label}_*.csv" -File -ErrorAction SilentlyContinue |
        Sort-Object LastWriteTime |
        Select-Object -ExpandProperty FullName
)

if ($allCsv.Count -gt 1) {
    $pyCmd = Get-Command python -ErrorAction SilentlyContinue
    $pyExe = if ($pyCmd -and $pyCmd.Source -notlike '*\WindowsApps\python.exe') {
        $pyCmd.Source
    } elseif (Test-Path -LiteralPath 'C:\Users\Giinkie\AppData\Local\Programs\Python\Python312\python.exe') {
        'C:\Users\Giinkie\AppData\Local\Programs\Python\Python312\python.exe'
    } else {
        throw 'Usable Python 3 executable not found for analyze_bench.py.'
    }
    Write-Host "`n=== Combined Stock Baseline ($($allCsv.Count) $Mode runs in $stockDir) ==="
    & $pyExe (Join-Path $PSScriptRoot 'analyze_bench.py') @allCsv
}

<#
.SYNOPSIS
  15-minute Sweep (F9) + 15-minute Run (F10) wrapper around Bench-Auto.ps1 for fast one-by-one candidate screening.
#>
[CmdletBinding()]
param(
    [string]$Label = 'auto',
    [int]$Runs = 2,
    [int]$Warmup = 120,
    [int]$SweepCycles = 30,
    [int]$RunCycles = 15,
    [int]$SweepSec = 30,
    [double]$LegSec = 15.0,
    [double]$RestSec = 12.5,
    [double]$TurnSec = 2.5,
    [string]$OutDir,
    [string]$GameDir,
    [switch]$NoBeep
)

$ErrorActionPreference = 'Stop'

$benchAuto = Join-Path $PSScriptRoot 'Bench-Auto.ps1'
if (-not (Test-Path -LiteralPath $benchAuto)) {
    throw "Bench-Auto.ps1 not found at $benchAuto"
}

$fwd = @{
    Label       = $Label
    Runs        = $Runs
    Warmup      = $Warmup
    SweepCycles = $SweepCycles
    RunCycles   = $RunCycles
    SweepSec    = $SweepSec
    LegSec      = $LegSec
    RestSec     = $RestSec
    TurnSec     = $TurnSec
}
if ($OutDir)  { $fwd['OutDir']  = $OutDir }
if ($GameDir) { $fwd['GameDir'] = $GameDir }
if ($NoBeep)  { $fwd['NoBeep']  = $true }

& $benchAuto @fwd
exit $LASTEXITCODE

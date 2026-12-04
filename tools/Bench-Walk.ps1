<#
.SYNOPSIS
  Captures PresentMon v2 frametimes for walking/running traversal tests after a 10s startup delay (without triggering F10 camera sweep).
#>
[CmdletBinding()]
param(
    [string]$Label = 'walk',
    [int]$Duration = 30,
    [int]$Delay = 10,
    [string]$OutDir,
    [switch]$WaitForGame,
    [switch]$NoBeep
)

$ErrorActionPreference = 'Stop'

Write-Host "Traversal benchmark: capturing ${Duration}s after ${Delay}s delay (no F10 camera sweep)."
Write-Host "Switch to the game window and begin walking/running; capture starts automatically after ${Delay}s."

$benchArgs = @{
    Label    = $Label
    Duration = $Duration
    Delay    = $Delay
}
if ($OutDir) { $benchArgs.OutDir = $OutDir }
if ($WaitForGame) { $benchArgs.WaitForGame = $true }

& (Join-Path $PSScriptRoot 'Bench-Measure.ps1') @benchArgs

if (-not $NoBeep) {
    try { [Console]::Beep(660, 200) } catch { }
}

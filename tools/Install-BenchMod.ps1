<#
.SYNOPSIS
  Installs or uninstalls the Stalker2Bench UE4SS Lua mod for deterministic A/B benchmarking.
#>
[CmdletBinding()]
param(
    [switch]$Uninstall,
    [string]$GameDir
)

$ErrorActionPreference = 'Stop'

if (Get-Process -Name 'Stalker2-Win64-Shipping' -ErrorAction SilentlyContinue) {
    throw 'Stalker2-Win64-Shipping is running. Close the game before installing or uninstalling Stalker2Bench.'
}

$repoRoot = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'GamePaths.ps1')
$game = Get-Stalker2Game -GameDir $GameDir

$modsRoot = Join-Path $game.UE4SSDir 'Mods'
if (-not (Test-Path -LiteralPath $modsRoot)) {
    throw "UE4SS Mods directory not found at $modsRoot"
}

$dstMod = Join-Path $modsRoot 'Stalker2Bench'
$modsTxt = Join-Path $modsRoot 'mods.txt'
$enabledTxt = Join-Path $modsRoot 'enabled.txt'

function Update-ModList([string]$FilePath, [bool]$Enable) {
    if (-not (Test-Path -LiteralPath $FilePath)) { return }
    $lines = [System.Collections.Generic.List[string]](Get-Content -LiteralPath $FilePath)
    $filtered = [System.Collections.Generic.List[string]]::new()
    foreach ($l in $lines) {
        if ($l -notmatch '^\s*Stalker2Bench\s*:') { $filtered.Add($l) }
    }
    if ($Enable) {
        $filtered.Add('Stalker2Bench : 1')
    }
    [IO.File]::WriteAllLines($FilePath, $filtered.ToArray(), [Text.UTF8Encoding]::new($false))
}

if ($Uninstall) {
    if (Test-Path -LiteralPath $dstMod) {
        Remove-Item -LiteralPath $dstMod -Recurse -Force
        Write-Host "Removed $dstMod"
    }
    Update-ModList $modsTxt $false
    Update-ModList $enabledTxt $false
    exit 0
}

$srcMod = Join-Path $repoRoot 'mods\ue4ss\Stalker2Bench'
if (-not (Test-Path -LiteralPath (Join-Path $srcMod 'Scripts\main.lua'))) {
    throw "Source mod not found at $srcMod"
}

if (Test-Path -LiteralPath $dstMod) {
    Remove-Item -LiteralPath $dstMod -Recurse -Force
}
Copy-Item -Path $srcMod -Destination $dstMod -Recurse -Force
Update-ModList $modsTxt $true
Update-ModList $enabledTxt $true
Write-Host "Installed Stalker2Bench -> $dstMod"

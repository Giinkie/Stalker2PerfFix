<#
.SYNOPSIS
  Captures PresentMon v2 frametime CSV for Stalker2-Win64-Shipping.exe and prints summary metrics.
#>
[CmdletBinding()]
param(
    [string]$Label = 'run',
    [int]$Duration = 30,
    [int]$Delay = 5,
    [string]$Hotkey,
    [string]$OutDir,
    [switch]$WaitForGame
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$resolvedOut = if ($OutDir) { $OutDir } else { Join-Path $repoRoot 'bench\results' }
New-Item -ItemType Directory -Force $resolvedOut | Out-Null

$env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User')
$pmCmd = Get-Command presentmon -ErrorAction SilentlyContinue
if (-not $pmCmd) {
    throw 'presentmon.exe not found in PATH. Install Intel.PresentMon.Console first.'
}

if (-not (Get-Process -Name 'Stalker2-Win64-Shipping' -ErrorAction SilentlyContinue)) {
    if (-not $WaitForGame) {
        throw 'Stalker2-Win64-Shipping.exe is not running. Launch the game first or pass -WaitForGame.'
    }
    Write-Host 'Waiting for Stalker2-Win64-Shipping.exe...'
    while (-not (Get-Process -Name 'Stalker2-Win64-Shipping' -ErrorAction SilentlyContinue)) {
        Start-Sleep -Seconds 2
    }
}

$stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
$safeLabel = ($Label -replace '[^A-Za-z0-9._-]', '_')
$csvPath = Join-Path $resolvedOut "${safeLabel}_${stamp}.csv"

$pmArgs = @(
    '--process_name', 'Stalker2-Win64-Shipping.exe',
    '--output_file', "`"$csvPath`"",
    '--v2_metrics',
    '--no_console_stats',
    '--stop_existing_session'
)

if ($Hotkey) {
    $pmArgs += @('--hotkey', $Hotkey, '--delay', "$Delay", '--timed', "$Duration", '--terminate_after_timed')
    Write-Host "PresentMon armed (hotkey: $Hotkey, delay: ${Delay}s, duration: ${Duration}s) -> $csvPath"
} else {
    $pmArgs += @('--delay', "$Delay", '--timed', "$Duration", '--terminate_after_timed')
    Write-Host "PresentMon capturing in ${Delay}s for ${Duration}s -> $csvPath"
}

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)

if ($isAdmin) {
    & $pmCmd.Source @pmArgs
    if ($LASTEXITCODE -ne 0) { throw "PresentMon exited with code $LASTEXITCODE" }
} else {
    Write-Host 'Requesting elevation (UAC) for PresentMon ETW capture...'
    $proc = Start-Process -FilePath $pmCmd.Source -ArgumentList ($pmArgs -join ' ') -Verb RunAs -Wait -PassThru
    if ($proc.ExitCode -ne 0) { throw "PresentMon exited with code $($proc.ExitCode)" }
}

$resolvedFiles = @()
if (Test-Path -LiteralPath $csvPath) {
    $resolvedFiles = @($csvPath)
} else {
    $pattern = "${safeLabel}_${stamp}-*.csv"
    $resolvedFiles = @(
        Get-ChildItem -LiteralPath $resolvedOut -Filter $pattern -File -ErrorAction SilentlyContinue |
            Sort-Object LastWriteTime |
            Select-Object -ExpandProperty FullName
    )
}

if ($resolvedFiles.Count -eq 0) {
    throw "Expected output CSV not found: $csvPath"
}

python (Join-Path $PSScriptRoot 'analyze_bench.py') @resolvedFiles

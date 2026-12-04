<#
.SYNOPSIS
  Captures a Windows Performance Recorder (WPR) ETW CPU trace for Stalker2-Win64-Shipping.exe.
#>
[CmdletBinding()]
param(
    [string]$Label = 'cpu',
    [int]$Duration = 25,
    [int]$Delay = 5,
    [string]$Profile = 'CPU',
    [string]$OutDir,
    [switch]$Elevate
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$resolvedOut = if ($OutDir) { $OutDir } else { Join-Path $repoRoot 'bench\results' }
New-Item -ItemType Directory -Force $resolvedOut | Out-Null

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)

if (-not $isAdmin) {
    $argStr = "-ExecutionPolicy Bypass -File `"$PSCommandPath`" -Label `"$Label`" -Duration $Duration -Delay $Delay -Profile `"$Profile`" -OutDir `"$resolvedOut`""
    if ($Elevate) {
        Start-Process powershell -ArgumentList $argStr -Verb RunAs -Wait
        exit 0
    }
    throw "WPR requires Administrator privileges. Run an elevated PowerShell and execute:`n  powershell $argStr`nOr re-run with -Elevate."
}

$stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
$safeLabel = ($Label -replace '[^A-Za-z0-9._-]', '_')
$etlPath = Join-Path $resolvedOut "${safeLabel}_${stamp}.etl"

if ($Delay -gt 0) {
    Write-Host "Starting WPR ($Profile) in ${Delay}s..."
    Start-Sleep -Seconds $Delay
}

Write-Host "Recording WPR ($Profile) for ${Duration}s -> $etlPath"
& wpr -start $Profile -filemode
if ($LASTEXITCODE -ne 0) { throw "wpr -start failed ($LASTEXITCODE)" }

try {
    Start-Sleep -Seconds $Duration
} finally {
    Write-Host "Stopping WPR -> $etlPath"
    & wpr -stop $etlPath
}

if ($LASTEXITCODE -ne 0) { throw "wpr -stop failed ($LASTEXITCODE)" }
Get-Item -LiteralPath $etlPath | Select-Object Name, Length, LastWriteTime

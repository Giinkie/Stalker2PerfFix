<#
.SYNOPSIS
  Safely deploys or uninstalls Stalker2PerfFix (version.dll + Stalker2PerfFix.ini, or -Asi Stalker2PerfFix.asi) in the game's Win64 folder.
#>
[CmdletBinding()]
param(
    [switch]$Uninstall,
    [switch]$ForceIni,
    [switch]$Asi,
    [string]$AsiDir = 'plugins',
    [string]$BuildDir,
    [string]$GameDir
)

$ErrorActionPreference = 'Stop'

if (Get-Process -Name 'Stalker2-Win64-Shipping' -ErrorAction SilentlyContinue) {
    throw 'Stalker2-Win64-Shipping is running. Close the game before installing or uninstalling.'
}

$repoRoot = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'GamePaths.ps1')
$game = Get-Stalker2Game -GameDir $GameDir

$proxyDst = $game.ProxyTarget
$proxyBak = "$proxyDst.bak"
$iniDst = $game.IniTarget

if ($Asi) {
    $targetAsiDir = if ([IO.Path]::IsPathRooted($AsiDir)) { $AsiDir } else { Join-Path $game.BinDir $AsiDir }
    $asiDst = Join-Path $targetAsiDir 'Stalker2PerfFix.asi'
    $asiIniDst = Join-Path $targetAsiDir 'Stalker2PerfFix.ini'

    if ($Uninstall) {
        if (Test-Path -LiteralPath $asiDst) {
            Remove-Item -LiteralPath $asiDst -Force
            Write-Host "Removed $asiDst"
        }
        if (Test-Path -LiteralPath $asiIniDst) {
            Remove-Item -LiteralPath $asiIniDst -Force
            Write-Host "Removed $asiIniDst"
        }
        exit 0
    }

    $resolvedBuild = if ($BuildDir) { $BuildDir } else { Join-Path $repoRoot 'src\Stalker2PerfFix\build' }
    $asiSrc = Join-Path $resolvedBuild 'Stalker2PerfFix.asi'
    $iniSrc = Join-Path $repoRoot 'src\Stalker2PerfFix\Stalker2PerfFix.ini'

    if (-not (Test-Path -LiteralPath $asiSrc)) {
        throw "Built ASI not found at $asiSrc. Run src\Stalker2PerfFix\build.ps1 first."
    }
    if (-not (Test-Path -LiteralPath $iniSrc)) {
        throw "Default INI not found at $iniSrc."
    }

    New-Item -ItemType Directory -Force $targetAsiDir | Out-Null
    Copy-Item -LiteralPath $asiSrc -Destination $asiDst -Force
    Write-Host "Deployed $asiSrc -> $asiDst"

    if ($ForceIni -or -not (Test-Path -LiteralPath $asiIniDst)) {
        Copy-Item -LiteralPath $iniSrc -Destination $asiIniDst -Force
        Write-Host "Deployed $iniSrc -> $asiIniDst"
    } else {
        Write-Host "Preserved existing $asiIniDst (pass -ForceIni to overwrite)"
    }

    if (Test-Path -LiteralPath $proxyDst) {
        $info = (Get-Item -LiteralPath $proxyDst).VersionInfo
        if ($info.InternalName -eq 'Stalker2PerfFix') {
            Write-Warning "Stalker2PerfFix is ALSO installed as $proxyDst. Remove one copy so only a single instance loads."
        }
    }
    exit 0
}

if ($Uninstall) {
    if (Test-Path -LiteralPath $proxyDst) {
        Remove-Item -LiteralPath $proxyDst -Force
        Write-Host "Removed $proxyDst"
    }
    if (Test-Path -LiteralPath $proxyBak) {
        Move-Item -LiteralPath $proxyBak -Destination $proxyDst -Force
        Write-Host "Restored backup $proxyBak -> $proxyDst"
    }
    if (Test-Path -LiteralPath $iniDst) {
        Remove-Item -LiteralPath $iniDst -Force
        Write-Host "Removed $iniDst"
    }
    exit 0
}

$resolvedBuild = if ($BuildDir) { $BuildDir } else { Join-Path $repoRoot 'src\Stalker2PerfFix\build' }
$dllSrc = Join-Path $resolvedBuild 'Stalker2PerfFix.dll'
$iniSrc = Join-Path $repoRoot 'src\Stalker2PerfFix\Stalker2PerfFix.ini'

if (-not (Test-Path -LiteralPath $dllSrc)) {
    throw "Built DLL not found at $dllSrc. Run src\Stalker2PerfFix\build.ps1 first."
}
if (-not (Test-Path -LiteralPath $iniSrc)) {
    throw "Default INI not found at $iniSrc."
}

if ((Test-Path -LiteralPath $proxyDst) -and -not (Test-Path -LiteralPath $proxyBak)) {
    $info = (Get-Item -LiteralPath $proxyDst).VersionInfo
    if ($info.InternalName -ne 'Stalker2PerfFix') {
        Copy-Item -LiteralPath $proxyDst -Destination $proxyBak -Force
        Write-Host "Backed up pre-existing version.dll -> $proxyBak"
    }
}

Copy-Item -LiteralPath $dllSrc -Destination $proxyDst -Force
Write-Host "Deployed $dllSrc -> $proxyDst"

if ($ForceIni -or -not (Test-Path -LiteralPath $iniDst)) {
    Copy-Item -LiteralPath $iniSrc -Destination $iniDst -Force
    Write-Host "Deployed $iniSrc -> $iniDst"
} else {
    Write-Host "Preserved existing $iniDst (pass -ForceIni to overwrite)"
}

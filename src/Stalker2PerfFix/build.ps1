<#
.SYNOPSIS
  Builds Stalker2PerfFix.dll (version.dll proxy) and Stalker2PerfFix.asi (ASI plugin), and optionally compiles + runs the offline self-test.
#>
param(
    [switch]$Debug,
    [switch]$SelfTest,
    [string]$Exe,
    [string]$OutDir,
    [switch]$WaitForGame,
    [switch]$IgnoreRunningGame
)

$ErrorActionPreference = 'Continue'

function Test-PlayerGameRunning {
    return [bool](Get-Process -Name 'Stalker2-Win64-Shipping' -ErrorAction SilentlyContinue)
}

if (-not ($IgnoreRunningGame -or $env:S2PF_BUILD_IGNORE_GAME -eq '1') -and (Test-PlayerGameRunning)) {
    if (-not $WaitForGame) {
        Write-Host 'build: refused: Stalker2-Win64-Shipping is running. Close the game or pass -WaitForGame / -IgnoreRunningGame.'
        exit 3
    }
    Write-Host 'build: waiting for Stalker2-Win64-Shipping to close (-WaitForGame)...'
    while (Test-PlayerGameRunning) { Start-Sleep -Seconds 10 }
}

function Invoke-BelowNormal([scriptblock]$Block) {
    $me = [Diagnostics.Process]::GetCurrentProcess()
    $was = $me.PriorityClass
    $want = if ($env:S2PF_BUILD_PRIORITY) { $env:S2PF_BUILD_PRIORITY } else { 'BelowNormal' }
    try { $me.PriorityClass = $want } catch { }
    try { & $Block } finally { try { $me.PriorityClass = $was } catch { } }
}

function Find-VcVars {
    if ($env:S2PF_VCVARS) { return $env:S2PF_VCVARS }
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        $paths = & $vswhere -latest -products * -version '[17.0,' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        foreach ($p in @($paths)) {
            if (-not $p) { continue }
            $bat = Join-Path $p 'VC\Auxiliary\Build\vcvars64.bat'
            if (Test-Path -LiteralPath $bat) { return $bat }
        }
    }
    $fallback = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
    if (Test-Path -LiteralPath $fallback) { return $fallback }
    throw 'VS 2022+ C++ x64 build tools not found. Install Build Tools or set $env:S2PF_VCVARS.'
}

function Get-Sources([string[]]$Skip) {
    $srcRoot = Join-Path $PSScriptRoot 'src'
    $dirs = @(Get-ChildItem -LiteralPath $srcRoot -Directory | Where-Object { $_.Name -ne 'lab' } | Sort-Object Name)
    $list = New-Object System.Collections.Generic.List[string]
    foreach ($d in $dirs) {
        $files = Get-ChildItem -LiteralPath $d.FullName -Filter '*.cpp' -File | Sort-Object Name
        foreach ($f in $files) {
            $rel = 'src\' + $d.Name + '\' + $f.Name
            if ($Skip -contains $rel) { continue }
            $list.Add($rel)
        }
    }
    return $list.ToArray()
}

function New-VersionResource([string]$RcPath, [string]$Description, [string]$OriginalFilename) {
    $common = Join-Path $PSScriptRoot 'src\core\common.h'
    $commonText = Get-Content -LiteralPath $common -Raw
    $ver = ([regex]::Match($commonText, '#define\s+S2PF_VERSION\s+"([^"]+)"')).Groups[1].Value
    $sfx = ([regex]::Match($commonText, '#define\s+S2PF_RELEASE_SUFFIX\s+"([^"]*)"')).Groups[1].Value
    if ($ver -notmatch '^\d+\.\d+\.\d+$') { throw "S2PF_VERSION '$ver' is not major.minor.patch" }
    $num = ($ver -replace '\.', ',') + ',0'
    $lines = @(
        '1 VERSIONINFO',
        "FILEVERSION $num",
        "PRODUCTVERSION $num",
        'FILEFLAGSMASK 0x3fL',
        'FILEFLAGS 0x0L',
        'FILEOS 0x40004L',
        'FILETYPE 0x2L',
        'FILESUBTYPE 0x0L',
        'BEGIN',
        '  BLOCK "StringFileInfo"',
        '  BEGIN',
        '    BLOCK "040904b0"',
        '    BEGIN',
        '      VALUE "CompanyName", "Stalker2HoCPerformanceFix"',
        "      VALUE `"FileDescription`", `"$Description`"",
        "      VALUE `"FileVersion`", `"$ver$sfx`"",
        '      VALUE "InternalName", "Stalker2PerfFix"',
        "      VALUE `"OriginalFilename`", `"$OriginalFilename`"",
        '      VALUE "ProductName", "S.T.A.L.K.E.R. 2 HoC Performance Fix"',
        "      VALUE `"ProductVersion`", `"$ver$sfx`"",
        '    END',
        '  END',
        '  BLOCK "VarFileInfo"',
        '  BEGIN',
        '    VALUE "Translation", 0x409, 1200',
        '  END',
        'END'
    )
    [IO.File]::WriteAllLines($RcPath, [string[]]$lines, [Text.Encoding]::ASCII)
}

$vcvars = Find-VcVars
$out = if ($OutDir) { $OutDir } else { Join-Path $PSScriptRoot 'build' }
$obj = Join-Path $out 'obj'
$objAsi = Join-Path $out 'obj_asi'
New-Item -ItemType Directory -Force $out, $obj, $objAsi | Out-Null

$opt = if ($Debug) { '/Od /MTd /D_DEBUG' } else { '/O2 /GL /MT /DNDEBUG' }
$ltcg = if ($Debug) { '' } else { '/LTCG' }

$sources = Get-Sources @()
$proxyObjs = @("$obj\proxy_stubs.obj", "$obj\version.res") + ($sources | ForEach-Object {
    "$obj\" + [IO.Path]::GetFileNameWithoutExtension($_) + '.obj'
})
$sharedObjs = @($sources | Where-Object { $_ -ne 'src\core\main.cpp' -and $_ -ne 'src\core\proxy.cpp' } | ForEach-Object {
    "$obj\" + [IO.Path]::GetFileNameWithoutExtension($_) + '.obj'
})
$asiObjs = @("$objAsi\main.obj", "$objAsi\version_asi.res") + $sharedObjs

New-VersionResource (Join-Path $obj 'version.rc') 'S.T.A.L.K.E.R. 2 Performance Fix (version.dll proxy)' 'version.dll'
New-VersionResource (Join-Path $objAsi 'version_asi.rc') 'S.T.A.L.K.E.R. 2 Performance Fix (ASI plugin)' 'Stalker2PerfFix.asi'
$srcRsp = Join-Path $obj 'sources.rsp'
$objRsp = Join-Path $obj 'objects.rsp'
$asiObjRsp = Join-Path $objAsi 'objects_asi.rsp'
[IO.File]::WriteAllLines($srcRsp, [string[]]$sources)
[IO.File]::WriteAllLines($objRsp, [string[]]$proxyObjs)
[IO.File]::WriteAllLines($asiObjRsp, [string[]]$asiObjs)

$buildCmd = @(
    "call `"$vcvars`" >nul",
    "cd /d `"$PSScriptRoot`"",
    "ml64 /nologo /c /Fo`"$obj\proxy_stubs.obj`" src\core\proxy_stubs.asm",
    "rc /nologo /fo `"$obj\version.res`" `"$obj\version.rc`"",
    "rc /nologo /fo `"$objAsi\version_asi.res`" `"$objAsi\version_asi.rc`"",
    "cl /nologo /MP /std:c++20 $opt /EHsc /W4 /WX /permissive- /Zi /DUNICODE /D_UNICODE /Isrc\core /c `"@$srcRsp`" /Fo`"$obj\\`" /Fd`"$obj\\`"",
    "cl /nologo /std:c++20 $opt /EHsc /W4 /WX /permissive- /Zi /DUNICODE /D_UNICODE /DS2PF_ASI_BUILD /Isrc\core /c src\core\main.cpp /Fo`"$objAsi\main.obj`" /Fd`"$objAsi\\`"",
    "link /nologo /DLL $ltcg /DEF:Stalker2PerfFix.def /OUT:`"$out\Stalker2PerfFix.dll`" /PDB:`"$out\Stalker2PerfFix.pdb`" /DEBUG /OPT:REF /OPT:ICF `"@$objRsp`" kernel32.lib",
    "link /nologo /DLL $ltcg /OUT:`"$out\Stalker2PerfFix.asi`" /PDB:`"$out\Stalker2PerfFix_asi.pdb`" /DEBUG /OPT:REF /OPT:ICF `"@$asiObjRsp`" kernel32.lib"
) -join ' && '

Invoke-BelowNormal { cmd /c $buildCmd }
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }

Get-Item (Join-Path $out 'Stalker2PerfFix.dll'), (Join-Path $out 'Stalker2PerfFix.asi') | Select-Object Name, Length, LastWriteTime

if ($SelfTest) {
    if (-not $Exe) {
        $pathsScript = Join-Path $PSScriptRoot '..\..\tools\GamePaths.ps1'
        if (Test-Path -LiteralPath $pathsScript) {
            . $pathsScript
            $Exe = (Get-Stalker2Game).Exe
        }
    }

    $testDir = Join-Path $out 'test'
    New-Item -ItemType Directory -Force $testDir | Out-Null
    $skip = @('src\core\main.cpp', 'src\core\proxy.cpp')
    $testSources = @('tests\selftest.cpp') + (Get-Sources $skip)
    $testRsp = Join-Path $testDir 'sources.rsp'
    [IO.File]::WriteAllLines($testRsp, [string[]]$testSources)

    $testCmd = @(
        "call `"$vcvars`" >nul",
        "cd /d `"$PSScriptRoot`"",
        "cl /nologo /MP /std:c++20 /O2 /MT /EHsc /W4 /WX /permissive- /DUNICODE /D_UNICODE /DS2PF_SELFTEST /Isrc\core `"@$testRsp`" /Fo`"$testDir\\`" /Fe`"$testDir\selftest.exe`" /link /DYNAMICBASE kernel32.lib"
    ) -join ' && '

    Invoke-BelowNormal { cmd /c $testCmd }
    if ($LASTEXITCODE -ne 0) { throw "selftest build failed ($LASTEXITCODE)" }

    Write-Host "Running self-test against $Exe"
    & (Join-Path $testDir 'selftest.exe') $Exe
    if ($LASTEXITCODE -ne 0) { throw "selftest failed ($LASTEXITCODE)" }
}

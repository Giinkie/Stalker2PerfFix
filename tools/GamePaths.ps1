function Get-Stalker2Game {
    [CmdletBinding()]
    param(
        [string]$GameDir
    )

    $candidates = New-Object System.Collections.Generic.List[string]
    if ($GameDir) { $candidates.Add($GameDir) }
    if ($env:S2PF_GAME_DIR) { $candidates.Add($env:S2PF_GAME_DIR) }

    # Resolve Steam libraries via registry + libraryfolders.vdf
    try {
        $steamPath = (Get-ItemProperty -Path 'HKCU:\Software\Valve\Steam' -Name 'SteamPath' -ErrorAction Stop).SteamPath
        if ($steamPath) {
            $libs = New-Object System.Collections.Generic.List[string]
            $libs.Add($steamPath)
            $vdf = Join-Path $steamPath 'steamapps\libraryfolders.vdf'
            if (Test-Path -LiteralPath $vdf) {
                $vdfText = Get-Content -LiteralPath $vdf -Raw -ErrorAction SilentlyContinue
                foreach ($m in [regex]::Matches($vdfText, '"path"\s+"([^"]+)"')) {
                    $libs.Add(($m.Groups[1].Value -replace '\\\\', '\'))
                }
            }
            foreach ($lib in ($libs | Select-Object -Unique)) {
                $candidates.Add((Join-Path $lib 'steamapps\common\S.T.A.L.K.E.R. 2 Heart of Chornobyl'))
            }
        }
    } catch { }

    foreach ($root in ($candidates | Select-Object -Unique)) {
        if (-not $root) { continue }
        $binDir = Join-Path $root 'Stalker2\Binaries\Win64'
        $exe = Join-Path $binDir 'Stalker2-Win64-Shipping.exe'
        if (Test-Path -LiteralPath $exe) {
            return [pscustomobject]@{
                Root        = $root
                BinDir      = $binDir
                Exe         = $exe
                UE4SSDir    = (Join-Path $binDir 'ue4ss')
                ProxyTarget = (Join-Path $binDir 'version.dll')
                IniTarget   = (Join-Path $binDir 'Stalker2PerfFix.ini')
            }
        }
    }

    throw 'Could not locate Stalker2-Win64-Shipping.exe. Pass -Exe / -GameDir or set $env:S2PF_GAME_DIR.'
}

#Requires -Version 5.1
# flash-host.ps1 -- host-side flashing for XIAO ESP32-C5 (VM only builds).
# Offsets: bootloader 0x2000 / partition-table 0x8000 / app 0x10000 / anim 0x311000
#
# Modes: probe | app | full | anim | erase
#   .\flash-host.ps1 -Mode probe
#   .\flash-host.ps1 -Mode full  -BuildDir ..\build
#   .\flash-host.ps1 -Mode app
#   .\flash-host.ps1 -Mode anim  -File ..\build\anim.bin
[CmdletBinding()]
param(
    [ValidateSet('probe', 'app', 'full', 'anim', 'erase')]
    [string]$Mode = 'app',
    [string]$Port = '',   # 留空则自动选第一个串口
    [int]$Baud = 460800,
    [string]$BuildDir = '',
    [string]$AppBin = '',
    [string]$File = ''
)

$ErrorActionPreference = 'Stop'

$OFF_BOOTLOADER = '0x2000'
$OFF_PARTTABLE = '0x8000'
$OFF_APP = '0x10000'
$OFF_ANIM = '0x311000'
$ANIM_CAP = 0x4EF000

if ([string]::IsNullOrEmpty($BuildDir)) {
    $BuildDir = Join-Path (Split-Path -Parent $PSScriptRoot) 'build'
}

function Say([string]$msg) { Write-Host ('[flash] ' + $msg) -ForegroundColor Cyan }
function Fail([string]$msg) { Write-Host ('[flash] FAIL: ' + $msg) -ForegroundColor Red; exit 1 }

function Resolve-AppBin([string]$dir, [string]$explicit) {
    if (-not [string]::IsNullOrEmpty($explicit)) { return $explicit }
    if (-not (Test-Path $dir)) { Fail ('build dir not found: ' + $dir) }
    # 只认工程主镜像，绝不按"最大 bin"猜（build/ 里可能有 anim.bin 等素材包，量大得多）
    $preferred = Join-Path $dir 'round_display_switch_ha.bin'
    if (Test-Path $preferred) { return $preferred }
    $cand = Get-ChildItem -Path $dir -Filter '*.bin' -File -ErrorAction SilentlyContinue
    $keep = @()
    foreach ($c in $cand) {
        if ($c.Name -like '*bootloader*') { continue }
        if ($c.Name -like '*partition*') { continue }
        if ($c.Name -like '*ota_data*') { continue }
        if ($c.Name -like 'anim*') { continue }
        $keep += $c
    }
    if ($keep.Count -ne 1) { Fail ('cannot pick app bin in ' + $dir + ' (found ' + $keep.Count + ' candidates; pass -AppBin)') }
    return $keep[0].FullName
}

$esptoolCmd = Get-Command esptool -ErrorAction SilentlyContinue
if (-not $esptoolCmd) { Fail 'esptool not found in PATH' }
$esptool = $esptoolCmd.Source

$ports = [System.IO.Ports.SerialPort]::GetPortNames()
if (-not $Port) {
    if (-not $ports) { Fail 'no serial port found; pass -Port COMx' }
    $Port = $ports[0]
    Say ('no -Port given, using ' + $Port)
}
if (-not ($ports -contains $Port)) {
    Fail ('port ' + $Port + ' not available; have: ' + ($ports -join ', '))
}
# native tools write progress to stderr; keep it informational, not terminating
$ErrorActionPreference = 'Continue'
$PSNativeCommandUseErrorActionPreference = $false
$common = @('--chip', 'esp32c5', '-p', $Port, '-b', "$Baud")
$afterReset = @('--before', 'default-reset', '--after', 'hard-reset', 'write-flash', '-z')

switch ($Mode) {
    'probe' {
        Say ('probing ' + $Port)
        & $esptool @common 'flash-id'
        exit $LASTEXITCODE
    }
    'erase' {
        Say ('erasing ' + $Port)
        & $esptool @common 'erase-flash'
        exit $LASTEXITCODE
    }
    'anim' {
        if ([string]::IsNullOrEmpty($File)) { Fail 'anim mode requires -File' }
        if (-not (Test-Path $File)) { Fail ('file not found: ' + $File) }
        $len = (Get-Item $File).Length
        if ($len -gt $ANIM_CAP) { Fail ('anim.bin ' + $len + ' B exceeds partition ' + $ANIM_CAP + ' B') }
        Say ('writing anim ' + $File + ' -> ' + $OFF_ANIM)
        & $esptool @common @afterReset $OFF_ANIM $File
        exit $LASTEXITCODE
    }
    'app' {
        $app = Resolve-AppBin $BuildDir $AppBin
        $mb = (Get-Item $app).Length / 1MB
        if ($mb -gt 2.5) {
            Fail ('refusing to flash "' + (Split-Path -Leaf $app) + '" as app: ' + [math]::Round($mb, 2) +
                  ' MB exceeds app partition (3 MB) sanity limit; pass -AppBin explicitly if intentional')
        }
        Say ('writing app ' + $app + ' (' + [math]::Round($mb, 2) + ' MB) -> ' + $OFF_APP)
        & $esptool @common @afterReset $OFF_APP $app
        exit $LASTEXITCODE
    }
    'full' {
        $bl = Join-Path $BuildDir 'bootloader\bootloader.bin'
        $pt = Join-Path $BuildDir 'partition_table\partition-table.bin'
        $app = Resolve-AppBin $BuildDir $AppBin
        $mb = (Get-Item $app).Length / 1MB
        if ($mb -gt 2.5) {
            Fail ('refusing to flash "' + (Split-Path -Leaf $app) + '" as app: ' + [math]::Round($mb, 2) +
                  ' MB exceeds app partition (3 MB) sanity limit')
        }
        foreach ($f in @($bl, $pt, $app)) {
            if (-not (Test-Path $f)) { Fail ('missing: ' + $f) }
        }
        Say 'writing bootloader + partition table + app'
        & $esptool @common @afterReset $OFF_BOOTLOADER $bl $OFF_PARTTABLE $pt $OFF_APP $app
        exit $LASTEXITCODE
    }
}

Fail ('unknown mode: ' + $Mode)
#Requires -Version 5.1
<#
.SYNOPSIS
    Pre-fetch espressif/esp-zigbee-sdk on the Windows host (for offline build machines).

.DESCRIPTION
    Downloads the esp-zigbee-sdk source tree into a local folder, so an offline
    build machine (or a VM without internet) can vendor the prebuilt Zigbee
    stack into components/esp-zigbee-lib/.

    Default destination: <repo>/third_party/esp-zigbee-sdk
    Skip if it already exists (use -Force to refresh).

.EXAMPLE
    .\tools\fetch-sdk.ps1
    .\tools\fetch-sdk.ps1 -Force
    .\tools\fetch-sdk.ps1 -Dest D:\deps\esp-zigbee-sdk
    .\tools\fetch-sdk.ps1 -Proxy ''          # direct connection, no mirror
#>
[CmdletBinding()]
param(
    [string]$Dest = '',
    [string]$Repo = 'espressif/esp-zigbee-sdk',
    [string]$Proxy = 'https://ghfast.top/https://github.com',
    [switch]$Force
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
if (-not $Dest) {
    $Dest = Join-Path $repoRoot 'third_party\esp-zigbee-sdk'
}

if ((Test-Path $Dest) -and -not $Force) {
    Write-Host "[fetch] already present: $Dest (use -Force to refresh)"
    exit 0
}
if ($Force -and (Test-Path $Dest)) {
    Remove-Item $Dest -Recurse -Force
}

$base = if ($Proxy) { "$Proxy/$Repo" } else { "https://github.com/$Repo" }
$zip = Join-Path $env:TEMP 'esp-zigbee-sdk.zip'
$url = "$base/archive/refs/heads/master.zip"

Write-Host "[fetch] downloading $url"
Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing
Write-Host '[fetch] extracting...'
$tmp = Join-Path $env:TEMP ('zb-sdk-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
Expand-Archive -Path $zip -DestinationPath $tmp -Force
$inner = Get-ChildItem $tmp -Directory | Select-Object -First 1
if (-not $inner) { throw 'unexpected archive layout' }

New-Item -ItemType Directory -Path (Split-Path -Parent $Dest) -Force | Out-Null
Move-Item $inner.FullName $Dest -Force
Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item $zip -Force -ErrorAction SilentlyContinue

Write-Host "[fetch] done: $Dest"
Write-Host '[fetch] next: copy components/esp-zigbee-lib into the project:'
Write-Host "    robocopy `"$Dest\components\esp-zigbee-lib`" `"$repoRoot\components\esp-zigbee-lib`" /E"
Write-Host "    Remove-Item `"$repoRoot\components\esp-zigbee-lib\idf_component.yml`" -Force -ErrorAction SilentlyContinue"
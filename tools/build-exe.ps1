# build-exe.ps1 - package the host panel into a single-file exe (PyInstaller)
#
# Usage:
#   .\tools\build-exe.ps1              # console build (log window, easier to debug)
#   .\tools\build-exe.ps1 -Windowed    # no console window (double-click friendly)
#
# Output: dist\rds-host.exe or dist\rds-host-gui.exe (~37MB)
# Note: this file is ASCII-only on purpose - Windows PowerShell 5.1 reads
#       .ps1 as ANSI and non-ASCII literals break parsing.
param(
    [switch]$Windowed,
    [string]$Name = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
    if (-not $Name) {
        $Name = if ($Windowed) { 'rds-host-gui' } else { 'rds-host' }
    }

    Write-Host '[exe] checking PyInstaller...'
    python -c "import PyInstaller" 2>$null
    if ($LASTEXITCODE -ne 0) {
        Write-Host '[exe] installing PyInstaller'
        python -m pip install --quiet pyinstaller
    }

    $pyArgs = @(
        '--noconfirm', '--clean', '--onefile',
        '--name', $Name,
        '--paths', 'tools',
        '--hidden-import', 'anim_tab',
        '--hidden-import', 'i18n',
        '--hidden-import', 'anim_apply',
        '--hidden-import', 'pack_anim_v3',
        '--hidden-import', 'version',
        '--collect-submodules', 'esptool',
        '--version-file', 'tools\version_info.txt'
    )
    if ($Windowed) { $pyArgs += '--windowed' }
    $pyArgs += 'tools\host_panel.py'

    Write-Host "[exe] building $Name ... (first run 1-2 min)"
    $prev = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    python -m PyInstaller @pyArgs
    $rc = $LASTEXITCODE
    $ErrorActionPreference = $prev
    if ($rc -ne 0) { throw "PyInstaller failed (exit $rc)" }

    $exe = Join-Path $root "dist\$Name.exe"
    if (-not (Test-Path $exe)) { throw "missing output: $exe" }
    $mb = [math]::Round((Get-Item $exe).Length / 1MB, 1)
    Write-Host "[exe] done: $exe ($mb MB)"

    # smoke test for the console build: frozen in-process packing, no flashing
    if (-not $Windowed) {
        $img = Get-ChildItem 'docs' -Filter '*.gif' -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($img) {
            Write-Host '[exe] smoke test (frozen in-process packing)...'
            $prev = $ErrorActionPreference
            $ErrorActionPreference = 'Continue'
            & $exe --selftest-anim $img.FullName | Select-Object -Last 2 | Write-Host
            $rc = $LASTEXITCODE
            $ErrorActionPreference = $prev
            if ($rc -ne 0) { throw "selftest failed (exit $rc)" }
            Write-Host '[exe] smoke test passed'
        }
    }
}
finally {
    Pop-Location
}
# Make the Sideband bridge start with Windows.
#
# Drops a shortcut into the per-user Startup folder that launches the bridge
# with pythonw.exe - the console-less Python host - so nothing appears on
# screen at logon. Output goes to bridge.log next to this script.
#
# The panel is found by USB VID, not a fixed COM number, so the shortcut keeps
# working if Windows renumbers the port.
#
#   .\install_autostart.ps1            install (or refresh) the shortcut
#   .\install_autostart.ps1 -Remove    take it out again

param([switch]$Remove)

$ErrorActionPreference = 'Stop'

$startup  = [Environment]::GetFolderPath('Startup')
$linkPath = Join-Path $startup 'Sideband Bridge.lnk'

if ($Remove) {
    if (Test-Path $linkPath) {
        Remove-Item $linkPath
        Write-Host "Otomatik baslatma kaldirildi." -ForegroundColor Yellow
    } else {
        Write-Host "Zaten kurulu degil."
    }
    return
}

# pythonw.exe sits next to python.exe in every standard install.
$python = (Get-Command python -ErrorAction SilentlyContinue).Source
if (-not $python) { throw "python.exe PATH uzerinde bulunamadi." }
$pythonw = Join-Path (Split-Path $python) 'pythonw.exe'
if (-not (Test-Path $pythonw)) { throw "pythonw.exe bulunamadi: $pythonw" }

$here   = $PSScriptRoot
$script = Join-Path $here 'sideband_bridge.py'
$log    = Join-Path $here 'bridge.log'
if (-not (Test-Path $script)) { throw "sideband_bridge.py bulunamadi: $script" }

$shell = New-Object -ComObject WScript.Shell
$link  = $shell.CreateShortcut($linkPath)
$link.TargetPath       = $pythonw
$link.Arguments        = "`"$script`" --log `"$log`""
$link.WorkingDirectory = $here
$link.WindowStyle      = 7          # minimised; pythonw shows nothing anyway
$link.Description      = 'Sideband desktop bridge'
$link.Save()

Write-Host "Otomatik baslatma kuruldu." -ForegroundColor Green
Write-Host "  kisayol : $linkPath"
Write-Host "  calisan : $pythonw"
Write-Host "  kayit   : $log"
Write-Host ""
Write-Host "Kaldirmak icin: .\install_autostart.ps1 -Remove"

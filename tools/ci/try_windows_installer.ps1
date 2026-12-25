# Installs an NSIS package without its window, starts the command-line program, and removes it again.
#
# Usage: try_windows_installer.ps1 <installer.exe>
param([Parameter(Mandatory)][string]$Installer)
$ErrorActionPreference = 'Stop'

$identity = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if (-not $identity.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host '::warning::not an administrator, thus the installer was not tried.'
    exit 0
}

$directory = Join-Path $env:RUNNER_TEMP 'iclforge-installer-test'

# NSIS takes /D last and without quotes, also when the path has spaces.
$install = Start-Process $Installer -ArgumentList '/S', "/D=$directory" -PassThru -Wait
if ($install.ExitCode -ne 0) {
    throw "the installer ended with $($install.ExitCode)"
}

try {
    $forge = Join-Path $directory 'bin/forge.exe'
    $version = & $forge --version
    if ($LASTEXITCODE -ne 0) {
        throw "forge --version ended with $LASTEXITCODE"
    }
    Write-Host "installed: $version"
    $links = @(Get-ChildItem "$env:ProgramData/Microsoft/Windows/Start Menu", "$env:APPDATA/Microsoft/Windows/Start Menu" `
            -Recurse -Filter '*orge*.lnk' -ErrorAction SilentlyContinue)
    Write-Host "Start menu: $($links.Count) links ($($links.Name -join ', '))"
}
finally {
    # _?= keeps the uninstaller in its directory, so that -Wait waits for the removal and not for a
    # copy of it. It cannot then remove itself or the directory.
    Start-Process (Join-Path $directory 'Uninstall.exe') -ArgumentList '/S', "_?=$directory" -Wait
}

$left = @(Get-ChildItem $directory -Recurse -File -ErrorAction SilentlyContinue |
        Where-Object Name -NE 'Uninstall.exe')
Remove-Item $directory -Recurse -Force -ErrorAction SilentlyContinue
if ($left.Count -ne 0) {
    throw "the uninstaller left $($left.Count) files, among them $($left[0].FullName)"
}
Write-Host 'removed: no file is left'

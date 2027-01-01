# Opens the Windows packages, starts each program of them, and lets each window make a picture of
# itself.
#
# The programs start with only the directories of Windows on PATH. Thus a Qt or runtime file that is
# not in the package is found here, and not on the computer of a user.
#
# Usage: start_windows_packages.ps1 -Packages <directory> -Pictures <directory> -Wav <file.wav>
param(
    [Parameter(Mandatory)][string]$Packages,
    [Parameter(Mandatory)][string]$Pictures,
    [Parameter(Mandatory)][string]$Wav
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$work = Join-Path ([IO.Path]::GetTempPath()) "iclforge-packages-$PID"
New-Item -ItemType Directory -Force $work, $Pictures | Out-Null
$Pictures = (Resolve-Path $Pictures).Path
$Wav = (Resolve-Path $Wav).Path
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
foreach ($name in 'QT_ROOT_DIR', 'QT_PLUGIN_PATH', 'QML2_IMPORT_PATH', 'QML_IMPORT_PATH', 'QT_QPA_PLATFORM') {
    Remove-Item "env:$name" -ErrorAction SilentlyContinue
}
$env:QT_FORCE_STDERR_LOGGING = '1'

function Test-Picture([string]$path) {
    if (-not (Test-Path $path)) { return 'made no picture' }
    $bitmap = [Drawing.Bitmap]::new($path)
    try {
        $colours = [Collections.Generic.HashSet[int]]::new()
        for ($x = 0; $x -lt $bitmap.Width; $x += 7) {
            for ($y = 0; $y -lt $bitmap.Height; $y += 7) {
                [void]$colours.Add($bitmap.GetPixel($x, $y).ToArgb())
            }
        }
        Write-Host "  picture: $($bitmap.Width) x $($bitmap.Height), $($colours.Count) colours"
        # A window that drew nothing has one or two.
        if ($colours.Count -lt 10) { return "made a picture with only $($colours.Count) colours" }
    }
    finally { $bitmap.Dispose() }
    return $null
}

$programs = @(
    @{ Archive = 'iclforge-[0-9]*-windows-*.zip'; Program = 'forge.exe'; Arguments = @('--version') }
    @{ Archive = 'iclforge-[0-9]*-windows-*.zip'; Program = 'forge-gui.exe'; Picture = 'forge-gui.png'
        Arguments = @('--smoke', $Wav, (Join-Path $work 'forge-gui.ac3'), (Join-Path $Pictures 'forge-gui.png')) }
    @{ Archive = 'iclforge-hearth-[0-9]*-windows-*.zip'; Program = 'hearth.exe'; Picture = 'hearth.png'
        Arguments = @('--smoke-shot', (Join-Path $Pictures 'hearth.png')) }
    @{ Archive = 'iclforge-hearth-player-*-windows-*.zip'; Program = 'hearth-player.exe'; Arguments = @('--help') }
    @{ Archive = 'iclforge-crucible-*-windows-*.zip'; Program = 'crucible.exe'; Picture = 'crucible.png'
        Arguments = @('--shot', (Join-Path $Pictures 'crucible.png'), '--app', 'Music') }
    # The view that needs Qt Quick 3D.
    @{ Archive = 'iclforge-crucible-*-windows-*.zip'; Program = 'crucible.exe'; Picture = 'crucible-3d.png'
        Arguments = @('--shot', (Join-Path $Pictures 'crucible-3d.png'), '--app', 'Music', '--page', 'room3d') }
)

$failed = $false
$opened = @{}
foreach ($entry in $programs) {
    $label = "$($entry.Program) $($entry.Arguments[0])"
    $problem = $null
    $archives = @(Get-ChildItem $Packages -Filter '*.zip' | Where-Object Name -Like $entry.Archive)
    if ($archives.Count -ne 1) {
        Write-Host "::error::${label}: $($archives.Count) archives match $($entry.Archive), not 1"
        $failed = $true
        continue
    }
    $archive = $archives[0]
    if (-not $opened.ContainsKey($archive.Name)) {
        $opened[$archive.Name] = Join-Path $work $archive.BaseName
        Expand-Archive $archive.FullName $opened[$archive.Name]
    }
    $program = Get-ChildItem $opened[$archive.Name] -Recurse -Filter $entry.Program | Select-Object -First 1
    if (-not $program) {
        Write-Host "::error::${label}: $($entry.Program) is not in $($archive.Name)"
        $failed = $true
        continue
    }
    Write-Host "$label ($($archive.Name))"
    $out = Join-Path $work 'out.txt'
    $err = Join-Path $work 'err.txt'
    $quoted = $entry.Arguments | ForEach-Object { if ($_ -match '\s') { "`"$_`"" } else { $_ } }
    $process = Start-Process $program.FullName -ArgumentList $quoted -WorkingDirectory $work `
        -RedirectStandardOutput $out -RedirectStandardError $err -PassThru
    # Without a read of the handle, ExitCode is empty after the end of the process.
    $null = $process.Handle
    if (-not $process.WaitForExit(120000)) {
        $process.Kill($true)
        $process.WaitForExit()
        $problem = 'did not end in 2 minutes'
    }
    elseif ($process.ExitCode -ne 0) {
        $problem = 'ended with 0x{0:X8}' -f $process.ExitCode
    }
    Get-Content $out, $err -ErrorAction SilentlyContinue | Select-Object -First 25 | ForEach-Object { Write-Host "  $_" }
    if (-not $problem -and $entry.Picture) {
        $problem = Test-Picture (Join-Path $Pictures $entry.Picture)
    }
    if ($problem) {
        Write-Host "::error::$label $problem"
        $failed = $true
    }
}
Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
if ($failed) { exit 1 }
Write-Host 'each program of the packages starts'

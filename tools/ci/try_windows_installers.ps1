# Installs the NSIS packages of the applications without their windows, looks at what each one put on
# the computer, and removes them again.
#
# All of them are on the computer at the same time, as they can be for a user: an installer that
# takes a file type or a directory of another one is found here.
#
# Usage: try_windows_installers.ps1 -Packages <directory>
param([Parameter(Mandatory)][string]$Packages)
$ErrorActionPreference = 'Stop'

$identity = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if (-not $identity.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host '::warning::not an administrator, thus the installers were not tried.'
    exit 0
}

$applications = @(
    @{ File = 'iclforge'; Name = 'ICL Forge'; Shortcuts = @('Forge', 'Forge command prompt')
        Programs = @('forge.exe', 'forge-gui.exe'); Command = @('forge.exe', '--version') }
    @{ File = 'iclforge-hearth'; Name = 'ICL Hearth'; Shortcuts = @('Hearth')
        Programs = @('hearth.exe', 'hearth-player.exe'); Command = @('hearth-player.exe', '--help') }
    @{ File = 'iclforge-crucible'; Name = 'ICL Crucible'; Shortcuts = @('Crucible')
        Programs = @('crucible.exe', 'crucible-run.exe') }
)
$root = Join-Path ([IO.Path]::GetTempPath()) "iclforge-installers-$PID"
$startMenu = Join-Path $env:ProgramData 'Microsoft\Windows\Start Menu\Programs'
# An NSIS installer is a 32-bit program, so Windows keeps its key with those of such programs.
$uninstallKeys = 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall',
    'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall'

function Assert([bool]$condition, [string]$message) {
    if (-not $condition) { throw $message }
}

function Get-InstalledEntry([string]$name) {
    $uninstallKeys | ForEach-Object { Get-ItemProperty (Join-Path $_ $name) -ErrorAction SilentlyContinue } |
        Select-Object -First 1
}

function Get-DefaultValue([string]$key) {
    $item = Get-Item "Registry::HKEY_CLASSES_ROOT\$key" -ErrorAction SilentlyContinue
    if ($item) { $item.GetValue('') }
}

function Install($application) {
    $pattern = "$($application.File)-[0-9]*-windows-*.exe"
    $installers = @(Get-ChildItem $Packages -Filter '*.exe' | Where-Object Name -Like $pattern)
    Assert ($installers.Count -eq 1) "$($installers.Count) files match $pattern, not 1"
    # NSIS takes /D last and without quotes, also when the path has spaces.
    $install = Start-Process $installers[0].FullName -PassThru -Wait `
        -ArgumentList '/S', "/D=$(Join-Path $root $application.Name)"
    Assert ($install.ExitCode -eq 0) "$($installers[0].Name) ended with $($install.ExitCode)"
    return $installers[0]
}

function Uninstall($application) {
    $directory = Join-Path $root $application.Name
    $uninstaller = Join-Path $directory 'Uninstall.exe'
    if (-not (Test-Path $uninstaller)) { return }
    # _?= keeps the uninstaller in its directory, so that -Wait waits for the removal and not for a
    # copy of it. It cannot then remove itself or the directory.
    Start-Process $uninstaller -ArgumentList '/S', "_?=$directory" -Wait
}

try {
    foreach ($application in $applications) {
        $name = $application.Name
        $installer = Install $application
        $bin = Join-Path $root "$name\bin"
        foreach ($program in $application.Programs) {
            Assert (Test-Path (Join-Path $bin $program)) "${name}: $program is not installed"
        }
        if ($application.Command) {
            $output = & (Join-Path $bin $application.Command[0]) $application.Command[1]
            Assert ($LASTEXITCODE -eq 0) "$($application.Command[0]) ended with $LASTEXITCODE"
            Write-Host "$($application.Command[0]): $($output | Select-Object -First 1)"
        }
        $entry = Get-InstalledEntry $name
        Assert ($null -ne $entry) "${name}: no entry in Installed apps"
        Assert ($installer.Name.StartsWith("$($application.File)-$($entry.DisplayVersion)-windows-")) `
            "$($installer.Name) says that its version is $($entry.DisplayVersion)"
        foreach ($shortcut in $application.Shortcuts) {
            Assert ([bool](Get-ChildItem $startMenu -Recurse -Filter "$shortcut.lnk")) `
                "${name}: '$shortcut' is not in the Start menu"
        }
        Write-Host "installed: $name $($entry.DisplayVersion), from $($installer.Name)"
    }

    # Hearth opens the files, whatever was installed after it, and Forge is one of the others.
    foreach ($type in '.ac3', '.ec3') {
        Assert ((Get-DefaultValue $type) -eq 'IclForge.Stream') "$type does not open with Hearth"
        Assert ((Get-Item "Registry::HKEY_CLASSES_ROOT\$type\OpenWithProgids").Property -contains 'IclForge.ForgeStream') `
            "Forge is not in the 'Open with' list of $type"
    }

    # A second installation replaces the first one.
    [void](Install $applications[0])
    Assert (Test-Path (Join-Path $root 'ICL Forge\bin\forge.exe')) 'an upgrade left no forge.exe'

    Uninstall $applications[0]
    Assert ((Get-DefaultValue '.ac3') -eq 'IclForge.Stream') 'the removal of Forge took .ac3 from Hearth'
}
finally {
    foreach ($application in $applications) { Uninstall $application }
}

$left = @(Get-ChildItem $root -Recurse -File -ErrorAction SilentlyContinue | Where-Object Name -NE 'Uninstall.exe')
Remove-Item $root -Recurse -Force -ErrorAction SilentlyContinue
Assert ($left.Count -eq 0) "the uninstallers left $($left.Count) files, among them $($left | Select-Object -First 1)"
foreach ($application in $applications) {
    Assert ($null -eq (Get-InstalledEntry $application.Name)) "$($application.Name) is still in Installed apps"
    foreach ($shortcut in $application.Shortcuts) {
        Assert (-not (Get-ChildItem $startMenu -Recurse -Filter "$shortcut.lnk")) "'$shortcut' is still in the Start menu"
    }
}
foreach ($key in 'IclForge.Stream', 'IclForge.ForgeStream') {
    Assert (-not (Test-Path "Registry::HKEY_CLASSES_ROOT\$key")) "$key is still in the registry"
}
foreach ($type in '.ac3', '.ec3') {
    Assert (-not (Get-DefaultValue $type)) "$type still opens with $(Get-DefaultValue $type)"
}
Write-Host 'removed: nothing is left'

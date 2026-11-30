# Installs the MSI for the current user without a UI, checks the files,
# shortcuts and registry key, runs the installed application's smoke test,
# then uninstalls (with REMOVEPROFILE=1) and checks that nothing is left, and
# that uninstalling never empties a folder that is not its own.
#
#   packaging/windows/test-msi.ps1 -Msi build/jellyfin-desktop-next.msi -Logs build/msi-logs
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string]$Msi,
    [Parameter(Mandatory)] [string]$Logs,
    [string]$ExeName = 'jellyfin-desktop.exe',
    [string]$ProductName = 'Jellyfin Desktop Next'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$Msi = (Resolve-Path $Msi).Path
New-Item -ItemType Directory -Force -Path $Logs | Out-Null
$Logs = (Resolve-Path $Logs).Path
$installFolder = Join-Path $env:LOCALAPPDATA "Programs\$ProductName"
$exe = Join-Path $installFolder $ExeName
$startMenu = Join-Path ([Environment]::GetFolderPath('Programs')) "$ProductName.lnk"
$desktop = Join-Path ([Environment]::GetFolderPath('DesktopDirectory')) "$ProductName.lnk"
$registryKey = "HKCU:\Software\$ProductName"
$localProfile = Join-Path $env:LOCALAPPDATA $ProductName
$roamingProfile = Join-Path $env:APPDATA $ProductName

function Invoke-Msiexec([string[]]$Arguments, [string]$Log) {
    $process = Start-Process -FilePath 'msiexec.exe' -Wait -PassThru -ArgumentList ($Arguments + @('/qn', '/l*v', "`"$Log`""))
    if ($process.ExitCode -ne 0) {
        Get-Content $Log | Select-String -Pattern 'error|failed|Return value 3' | Select-Object -Last 30 | ForEach-Object Line
        throw "msiexec $($Arguments[0]) failed with exit code $($process.ExitCode)"
    }
}

function Assert([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
    Write-Host "ok: $Message"
}

# No administrator rights: the package says it needs no elevation (word count
# bit 8) and does not set ALLUSERS.
$installer = New-Object -ComObject WindowsInstaller.Installer
$database = $installer.GetType().InvokeMember('OpenDatabase', 'InvokeMethod', $null, $installer, @($Msi, 0))
$summary = $database.GetType().InvokeMember('SummaryInformation', 'GetProperty', $null, $database, @(0))
$wordCount = [int]$summary.GetType().InvokeMember('Property', 'GetProperty', $null, $summary, @(15))
Assert (($wordCount -band 8) -ne 0) "package needs no elevation (word count $wordCount)"
$view = $database.GetType().InvokeMember('OpenView', 'InvokeMethod', $null, $database, @("SELECT ``Value`` FROM ``Property`` WHERE ``Property``='ALLUSERS'"))
$view.GetType().InvokeMember('Execute', 'InvokeMethod', $null, $view, $null) | Out-Null
$record = $view.GetType().InvokeMember('Fetch', 'InvokeMethod', $null, $view, $null)
Assert ($null -eq $record) 'ALLUSERS is not set'
$view.GetType().InvokeMember('Close', 'InvokeMethod', $null, $view, $null) | Out-Null
[void][Runtime.InteropServices.Marshal]::ReleaseComObject($database)

Invoke-Msiexec @('/i', "`"$Msi`"") (Join-Path $Logs 'install.log')
Assert (Test-Path -LiteralPath $exe) "installed $exe"
# SDL3 (gamepads) is linked into the executable; its licence ships beside it.
Assert (Test-Path -LiteralPath (Join-Path $installFolder 'licenses\SDL3.txt')) 'third-party licences installed'
# libmpv-2.dll links about ninety libraries; their licences ship beside it.
Assert (Test-Path -LiteralPath (Join-Path $installFolder 'licenses\libmpv-windows.txt')) 'libmpv licences installed'
Assert (Test-Path -LiteralPath $startMenu) 'Start menu shortcut'
Assert (Test-Path -LiteralPath $desktop) 'desktop shortcut'
Assert ((Get-ItemProperty -Path $registryKey -Name InstallFolder).InstallFolder.TrimEnd('\') -eq $installFolder) 'install folder remembered'
$protocolKey = 'HKCU:\Software\Classes\jellyfin-desktop-next'
Assert ($null -ne (Get-ItemProperty -Path $protocolKey -Name 'URL Protocol' -ErrorAction SilentlyContinue)) 'join link scheme registered'
Assert ((Get-ItemProperty -Path "$protocolKey\shell\open\command").'(default)' -eq "`"$exe`" `"%1`"") 'join link opens the installed app'
# Per-user: nothing under Program Files.
Assert (-not (Test-Path -LiteralPath (Join-Path $env:ProgramFiles $ProductName))) 'nothing in Program Files'

# The installed copy must run on its own, with only Windows on PATH.
$savedPath = $env:PATH
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
$env:QT_OPENGL = 'software'
try {
    $out = Join-Path $Logs 'smoke.out'
    $err = Join-Path $Logs 'smoke.err'
    $process = Start-Process -FilePath $exe -PassThru -Wait -ArgumentList @('--smoke') `
        -RedirectStandardOutput $out -RedirectStandardError $err
    Get-Content $out, $err
    Assert ($process.ExitCode -eq 0) 'installed app smoke test'
} finally {
    $env:PATH = $savedPath
}

# Something the application could have written: files the installer does not
# know about must go too.
New-Item -ItemType File -Force -Path (Join-Path $installFolder 'written-later.log') | Out-Null
foreach ($folder in @($localProfile, $roamingProfile)) {
    New-Item -ItemType Directory -Force -Path (Join-Path $folder 'cache') | Out-Null
    Set-Content -Path (Join-Path $folder 'settings.ini') -Value 'x=1'
}

# A second install of the same version upgrades in place.
Invoke-Msiexec @('/i', "`"$Msi`"") (Join-Path $Logs 'reinstall.log')
Assert (Test-Path -LiteralPath $exe) 'same-version reinstall keeps the application'
Assert (Test-Path -LiteralPath (Join-Path $localProfile 'settings.ini')) 'reinstall keeps the profile'

# Default uninstall keeps the profile.
Invoke-Msiexec @('/x', "`"$Msi`"") (Join-Path $Logs 'uninstall.log')
Assert (-not (Test-Path -LiteralPath $installFolder)) 'install folder removed'
Assert (-not (Test-Path -LiteralPath $startMenu)) 'Start menu shortcut removed'
Assert (-not (Test-Path -LiteralPath $desktop)) 'desktop shortcut removed'
Assert (-not (Test-Path -LiteralPath $registryKey)) 'registry key removed'
Assert (-not (Test-Path -LiteralPath $protocolKey)) 'join link scheme removed'
Assert (Test-Path -LiteralPath (Join-Path $localProfile 'settings.ini')) 'profile kept without REMOVEPROFILE'

# With REMOVEPROFILE=1 the profile goes too.
Invoke-Msiexec @('/i', "`"$Msi`"") (Join-Path $Logs 'install-2.log')
Invoke-Msiexec @('/x', "`"$Msi`"", 'REMOVEPROFILE=1') (Join-Path $Logs 'uninstall-profile.log')
Assert (-not (Test-Path -LiteralPath $installFolder)) 'install folder removed again'
Assert (-not (Test-Path -LiteralPath $localProfile)) 'local profile removed with REMOVEPROFILE=1'
Assert (-not (Test-Path -LiteralPath $roamingProfile)) 'roaming profile removed with REMOVEPROFILE=1'

# Uninstalling never empties a folder that is not our own: neither one the
# remembered registry value was changed to point at, nor a folder chosen with
# INSTALLFOLDER that held other files before.
$decoy = Join-Path $env:TEMP 'jfd-msi-decoy'
$custom = Join-Path $env:TEMP 'jfd-msi-custom'
foreach ($folder in @($decoy, $custom)) {
    Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    Set-Content -Path (Join-Path $folder 'keep-me.txt') -Value 'not the installer''s'
}
try {
    Invoke-Msiexec @('/i', "`"$Msi`"") (Join-Path $Logs 'install-decoy.log')
    Set-ItemProperty -Path $registryKey -Name InstallFolder -Value "$decoy\"
    Invoke-Msiexec @('/x', "`"$Msi`"") (Join-Path $Logs 'uninstall-decoy.log')
    Assert (Test-Path -LiteralPath (Join-Path $decoy 'keep-me.txt')) 'a changed remembered folder is not emptied'
    Assert (-not (Test-Path -LiteralPath $exe)) 'the installed files are removed anyway'

    Invoke-Msiexec @('/i', "`"$Msi`"", "INSTALLFOLDER=`"$custom`"") (Join-Path $Logs 'install-custom.log')
    Assert (Test-Path -LiteralPath (Join-Path $custom $ExeName)) 'installed into the chosen folder'
    Invoke-Msiexec @('/x', "`"$Msi`"") (Join-Path $Logs 'uninstall-custom.log')
    Assert (Test-Path -LiteralPath (Join-Path $custom 'keep-me.txt')) 'files already in a chosen folder are kept'
    Assert (-not (Test-Path -LiteralPath (Join-Path $custom $ExeName))) 'the installed files leave the chosen folder'
} finally {
    Remove-Item -LiteralPath $decoy, $custom -Recurse -Force -ErrorAction SilentlyContinue
}

# Removes the HidDrivr driver, its device and its certificate, and checks that all are gone.
# Asks for administrator rights by itself. Safe to run again. Touches nothing of any other program.
param([string]$Log, [switch]$Pause) # Log is only for the setup, in a folder that is safe
if ($PSVersionTable.PSVersion.Major -eq 5) { $env:PSModulePath = "$PSHOME\Modules" } # only Windows' own modules
$system = [Environment]::SystemDirectory # not from the environment, which a normal program can change
$windowsPowerShell = "$system\WindowsPowerShell\v1.0\powershell.exe"
$self = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if (-not $self.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    try {
        $p = Start-Process $windowsPowerShell -Verb RunAs -Wait -PassThru `
            -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -Pause" -ErrorAction Stop
    } catch { Write-Host "Nothing was removed: $($_.Exception.Message)"; exit 1 }
    Write-Host $(if ($p.ExitCode -notin 0, 3010) { 'HidDrivr was not removed completely.' } else { 'HidDrivr is removed.' })
    exit $p.ExitCode
}

$subject = 'CN=HidDrivr (made on this PC)'
$ids = @('HidDrivr\Pad')
$lines = New-Object System.Collections.Generic.List[string]
function Say($t) { $lines.Add($t); if (-not $Log) { Write-Host $t } }
function Find-Devices { @(foreach ($e in 'ROOT', 'SWD') {
    Get-ChildItem "HKLM:\SYSTEM\CurrentControlSet\Enum\$e" -ErrorAction SilentlyContinue |
    Get-ChildItem -ErrorAction SilentlyContinue |
    Where-Object { @($_.GetValue('HardwareID')) | Where-Object { $_ -in $ids } } |
    ForEach-Object { "$e\" + ($_.Name -split "\\$e\\", 2)[1] } }) }
function Find-Packages { @(Get-ChildItem "$(Split-Path $system)\INF\oem*.inf" |
    Where-Object { Select-String -LiteralPath $_.FullName -SimpleMatch $ids -Quiet } | ForEach-Object Name) }
function Find-Stored { @(Get-ChildItem "$system\DriverStore\FileRepository" -Directory -Filter 'hiddrivr.inf_*' | ForEach-Object FullName) }
function Find-Certificates { @('LocalMachine\Root', 'LocalMachine\TrustedPublisher', 'LocalMachine\My', 'LocalMachine\CA', 'CurrentUser\My', 'CurrentUser\CA' |
    ForEach-Object { Get-ChildItem "Cert:\$_" } | Where-Object Subject -eq $subject) }
$service = 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\WUDF\Services\HidDrivr'

$inUse = $false
foreach ($d in Find-Devices) {
    Say "removing device $d"; Say ((& "$system\pnputil.exe" /remove-device $d | Out-String).Trim())
    if ($LASTEXITCODE -eq 3010) { $inUse = $true } # a program still has it open
}
foreach ($i in Find-Packages) { Say "removing driver $i"; Say ((& "$system\pnputil.exe" /delete-driver $i /uninstall /force | Out-String).Trim()) }
foreach ($c in Find-Certificates) { Say "removing certificate $($c.Thumbprint) from $(Split-Path $c.PSParentPath -Leaf)"; Remove-Item $c.PSPath -DeleteKey:($c.PSParentPath -like '*\My') }
if (Test-Path $service) { Say 'removing the driver''s framework settings'; Remove-Item $service -Recurse }

$bad = 0
foreach ($check in @(
        @('device', (Find-Devices)), @('driver package', (Find-Packages)), @('driver files', (Find-Stored)),
        @('certificate', (Find-Certificates)), @('framework settings', @(if (Test-Path $service) { $service })))) {
    $n = @($check[1]).Count
    if ($n) { $bad++; Say "STILL THERE: $($check[0]): $($check[1] -join ', ')" } else { Say "gone: $($check[0])" }
}
Say $(if ($bad) { 'NOT everything was removed.' }
    elseif ($inUse) { 'HidDrivr is uninstalled, but a program still had it open, so it stays in memory until Windows restarts.' }
    else { 'HidDrivr is completely removed.' })
if ($Log) { $lines | Set-Content $Log -Encoding UTF8 }
if ($Pause) { Read-Host 'Press Enter to close' | Out-Null }
exit $(if ($bad) { 1 } elseif ($inUse) { 3010 } else { 0 }) # 3010: Windows has to restart

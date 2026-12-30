# Installs HidDrivr on this PC. Asks for administrator rights by itself. If anything fails, it takes
# everything out again. uninstall.ps1 removes it.
#
# Windows only installs signed drivers. So this makes a certificate on this PC that can only sign code,
# signs this one driver with it, and destroys its private key at once: nothing else can be signed with it.
param([string]$Feeder, [string]$Log, [switch]$Pause) # Log is only for the setup, in a folder that is safe
if ($PSVersionTable.PSVersion.Major -eq 5) { $env:PSModulePath = "$PSHOME\Modules" } # only Windows' own modules
$self = [Security.Principal.WindowsIdentity]::GetCurrent()
$system = [Environment]::SystemDirectory # not from the environment, which a normal program can change
$windowsPowerShell = "$system\WindowsPowerShell\v1.0\powershell.exe"
# The only user who may feed the controller: the one at this desktop, who may not be the administrator.
if (-not $Feeder) {
    $session = (Get-Process -Id $PID).SessionId
    $Feeder = Get-CimInstance Win32_Process -Filter "Name = 'explorer.exe' AND SessionId = $session" -ErrorAction SilentlyContinue |
        Select-Object -First 1 | Invoke-CimMethod -MethodName GetOwnerSid -ErrorAction SilentlyContinue | ForEach-Object Sid
    if (-not $Feeder) { $Feeder = $self.User.Value }
}
if ($Feeder -notmatch '^S-1-[\d-]+$') { Write-Host "Feeder has to be a user's SID."; exit 1 }
if (-not ([Security.Principal.WindowsPrincipal]$self).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    try {
        $p = Start-Process $windowsPowerShell -Verb RunAs -Wait -PassThru `
            -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -Feeder $Feeder -Pause" -ErrorAction Stop
    } catch { Write-Host "Nothing was installed: $($_.Exception.Message)"; exit 1 }
    Write-Host $(if ($p.ExitCode) { 'HidDrivr was not installed.' } else { 'HidDrivr is installed.' })
    exit $p.ExitCode
}

$lines = New-Object System.Collections.Generic.List[string]
function Say($t) { $lines.Add("$t"); if ($Log) { $lines | Set-Content $Log -Encoding UTF8 } else { Write-Host $t } }
function Remove-Everything {
    $text = & $windowsPowerShell -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\uninstall.ps1" | Out-String
    $script:removed = $LASTEXITCODE
    Say $text.Trim()
}
$id = 'SWD\HidDrivr\pad'
$registry = 'HKLM:\SYSTEM\CurrentControlSet\Enum\SWD\HidDrivr'
$changed = $inUse = $false
$safe = $null
try {
    # As built, in out\, or as released, next to this file.
    $from = if (Test-Path "$PSScriptRoot\out\package") { "$PSScriptRoot\out" } else { $PSScriptRoot }
    $files = 'package\hiddrivr.dll', 'package\hiddrivr.inf', 'package\hiddrivr.cat', 'device.exe' | ForEach-Object { "$from\$_" }
    foreach ($f in $files) { if (-not (Test-Path -LiteralPath $f)) { throw "$f is missing" } }
    $machine = Get-ItemPropertyValue 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager\Environment' PROCESSOR_ARCHITECTURE
    if ([Environment]::OSVersion.Version.Build -lt 22000 -or $machine -ne 'AMD64') { throw 'it needs 64-bit Windows 11 on an x64 PC' }

    if (Test-Path $registry) {
        Say 'Removing the version that is installed...'
        Remove-Everything
        $inUse = $removed -eq 3010 # usually the new one can start anyway
        if ($removed -and -not $inUse) { throw 'the old version could not be removed' }
    }

    # A copy that only administrators can change.
    $safe = "$(Split-Path $system)\Temp\HidDrivr-$([guid]::NewGuid())"
    New-Item -ItemType Directory $safe -ErrorAction Stop | Out-Null
    & "$system\icacls.exe" $safe /inheritance:r /grant '*S-1-5-18:(OI)(CI)F' '*S-1-5-32-544:(OI)(CI)F' | Out-Null
    if ($LASTEXITCODE) { throw 'the temporary folder could not be protected' }
    if (Get-ChildItem $safe -Force) { throw 'another program put something in the temporary folder' }
    Copy-Item -LiteralPath $files $safe -ErrorAction Stop

    $changed = $true
    # The machine's store: only administrators can use a key in it, even for the moment that it exists.
    $made = New-SelfSignedCertificate -Subject 'CN=HidDrivr (made on this PC)' -CertStoreLocation Cert:\LocalMachine\My `
        -KeyAlgorithm RSA -KeyLength 3072 -HashAlgorithm SHA256 -KeyExportPolicy NonExportable -KeyUsage DigitalSignature `
        -NotAfter (Get-Date).AddYears(10) -ErrorAction Stop `
        -TextExtension '2.5.29.37={critical}{text}1.3.6.1.5.5.7.3.3', '2.5.29.19={critical}{text}ca=false'
    $mine = "Cert:\LocalMachine\My\$($made.Thumbprint)"
    try {
        $cert = Get-Item $mine -ErrorAction Stop
        $key = [Security.Cryptography.X509Certificates.RSACertificateExtensions]::GetRSAPrivateKey($cert)
        $keyName = $key.Key.KeyName
        if (-not $key.Key.IsMachineKey) { throw 'the key is not where only administrators can use it' }
        $key.Dispose()
        if (-not $keyName) { throw "the certificate's key has no name, so its removal could not be checked" }
        [IO.File]::WriteAllBytes("$safe\hiddrivr.cer", $cert.RawData)
        foreach ($s in 'Root', 'TrustedPublisher') { Import-Certificate "$safe\hiddrivr.cer" -CertStoreLocation "Cert:\LocalMachine\$s" -ErrorAction Stop | Out-Null }
        $signed = Set-AuthenticodeSignature "$safe\hiddrivr.cat" -Certificate $cert -HashAlgorithm SHA256 -ErrorAction Stop
        if ($signed.Status -ne 'Valid') { throw "signing failed: $($signed.StatusMessage)" }
    } finally {
        Remove-Item $mine -DeleteKey
        Get-ChildItem Cert:\LocalMachine\CA, Cert:\CurrentUser\CA | Where-Object Thumbprint -eq $made.Thumbprint | Remove-Item # Windows files a copy here
    }
    if ([Security.Cryptography.CngKey]::Exists($keyName, [Security.Cryptography.CngProvider]::MicrosoftSoftwareKeyStorageProvider, 'MachineKey')) { throw 'the private key could not be destroyed' }
    Say 'Signed on this PC, and the private key is destroyed.'

    $text = & "$system\pnputil.exe" /add-driver "$safe\hiddrivr.inf" 2>&1 | Out-String
    if ($LASTEXITCODE) { throw "Windows did not take the driver: $($text.Trim())" }
    $text = & "$safe\device.exe" 2>&1 | Out-String
    if ($LASTEXITCODE) { throw "the device could not be made: $($text.Trim())" }
    for ($i = 0; $i -lt 40; $i++) {
        $d = Get-PnpDevice -InstanceId $id -ErrorAction SilentlyContinue
        if ($d.Status -eq 'OK') { break }
        Start-Sleep -Milliseconds 500
    }
    if ($d.Status -ne 'OK') { throw "the device did not start: $($d.Problem)" }
    # The driver reads this, and only administrators can change it.
    Set-ItemProperty "$registry\pad\Device Parameters" Feeder $Feeder -Type String -ErrorAction Stop
    Say 'HidDrivr is installed and running.'
    $code = 0
} catch {
    Say "FAILED: $($_.Exception.Message)"
    if ($inUse) { Say 'The old version was still in use. Restart Windows, then install again.' }
    if ($changed) { Say 'Taking everything out again...'; Remove-Everything } else { Say 'Nothing new was installed.' }
    $code = 1
} finally {
    if ($safe -and (Test-Path $safe)) { Remove-Item $safe -Recurse -Force }
}
if ($Pause) { Read-Host 'Press Enter to close' | Out-Null }
exit $code

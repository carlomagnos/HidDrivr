# Gets Microsoft's Windows Driver Kit into wdk\, for building only. It is unpacked there and not installed.
# Its license is Microsoft's: https://www.nuget.org/packages/Microsoft.Windows.WDK.x64
param([string]$Package) # one that is already downloaded
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$version = '10.0.26100.6584'
$expected = 'C393D03DFB640B5C92F546B32F6770EF68CD3AAF691956E7D66D8E2C28A1B55E'
$wdk = Join-Path (Split-Path $PSScriptRoot) 'wdk'
New-Item -ItemType Directory -Force $wdk | Out-Null
$zip = Join-Path $wdk 'wdk.zip'
if ($Package) { Copy-Item -LiteralPath $Package $zip }
else { Invoke-WebRequest "https://www.nuget.org/api/v2/package/Microsoft.Windows.WDK.x64/$version" -OutFile $zip -UseBasicParsing }
if ((Get-FileHash $zip).Hash -ne $expected) { Remove-Item $zip; throw 'the download is not the expected file' }
Expand-Archive $zip $wdk -Force
Remove-Item $zip
Write-Host "The driver kit is in $wdk"

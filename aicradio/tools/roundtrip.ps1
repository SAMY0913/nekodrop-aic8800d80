#Requires -Version 7.2
# Custom desktop edition only. Run through the UI; -CheckOnly is read-only.
param([switch]$CheckOnly,[Parameter(Mandatory)][string]$ExeSha256,
      [Parameter(Mandatory)][ValidateSet('cn-phone149','cn-home6')][string]$Mode,
      [int]$LauncherId,[switch]$Mtu1500,[switch]$Custom)
if(!$Custom){throw 'Only the custom controller is supported'}
$ErrorActionPreference='Stop'
. "$PSScriptRoot\restore.ps1" -Library
$build=[IO.Path]::GetFullPath("$PSScriptRoot\..\build")
$inf="$build\package\aic-lab.inf"
$cat="$build\package\aic-lab.cat"
$exe="$build\nekodrop-radio-aic.exe"
$worker="$build\service\nekodrop-engine.exe"
$backup=[IO.Path]::GetFullPath("$PSScriptRoot\..\vendor")
function Assert-Prereq {
    $store=Get-AicStore
    $env:AIC_OWL_DIR=[IO.Path]::GetFullPath("$PSScriptRoot\..\..\awdl")
    Assert-FileDigest "$env:AIC_OWL_DIR\awdld.exe" 'E91EA214FCA017D2D0A71BE065C1AFA265C42000479D1F27159AD24C8CDE3765'
    if(Get-Process -Name awdld -ErrorAction SilentlyContinue){throw 'Another engine is active'}
    Assert-FileDigest $worker '8550A3C47BDF12553789994AAB798B8511CC10F7D20A2F6128780D93DA36D0D9'
    if(Get-NetAdapter -Name awdl0 -IncludeHidden -ErrorAction SilentlyContinue){throw 'Existing AWDL adapter'}
    if((Get-AuthenticodeSignature "$env:AIC_OWL_DIR\wintun.dll").Status -ne 'Valid'){throw 'Invalid Wintun signature'}
    Assert-AicRestored
    if(@(Get-LabPackages).Count) {throw 'Lab package exists. Restore first.'}
    Assert-FileDigest $inf $infDigest
    foreach($n in 'aicusbwifi.inf','aicusbwifi.sys','aicusbwifi.cat') {
        Assert-FileDigest "$backup\$n" (Get-FileHash "$store\$n").Hash
    }
    if((Get-AuthenticodeSignature "$backup\aicusbwifi.cat").Status -ne 'Valid') {throw 'Vendor catalog not valid'}
    $net=@(Get-NetAdapter -Physical)
    $eth=@($net | Where-Object { $_.InterfaceType -eq 6 -and $_.Status -eq 'Up' })
    $w=@($net | Where-Object { $_.InterfaceDescription -eq 'AIC8800D80 USB WiFi' -and $_.Status -eq 'Disconnected' })
    if($eth.Count -ne 1 -or $w.Count -ne 1 -or !(Get-NetRoute -InterfaceIndex $eth[0].InterfaceIndex -DestinationPrefix '0.0.0.0/0')) {
        throw 'Need the wired default route and idle AIC Wi-Fi'
    }
    Assert-FileDigest $exe $ExeSha256
    & $exe --self-test
    if($LASTEXITCODE) {throw 'Self-test failed'}
    Write-Host 'PRECHECK: vendor backup, target interface, wired default route, idle WLAN verified'
}
if($CheckOnly) {Assert-Prereq;return}
if($Custom -or $Mode -in 'cn-phone149','cn-wide149'){
    $controller=Get-Process -Id $LauncherId -ErrorAction Stop
    if($controller.ProcessName -ne 'pwsh' -or $controller.SessionId -ne (Get-Process -Id $PID).SessionId){throw 'Missing local controller'}
    $env:AIC_LAUNCH_PID=[string]$LauncherId
    $env:AIC_CUSTOM_SESSION=if($Custom){'1'}else{'0'}
    $env:AIC_MTU=if($Mtu1500){"1500"}else{"1450"}
}
if(!([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {throw 'Requires Administrator'}
function Set-AicRunIdentity {
    # A random, non-secret token for this PC boot. Do not use the machine's
    # hardware IDs or the user's name. No private keys are stored here.
    $path=Join-Path $build 'session.id'
    $boot=(Get-CimInstance Win32_OperatingSystem).LastBootUpTime.ToUniversalTime().Ticks
    $token=$null
    if(Test-Path -LiteralPath $path) {
        $item=Get-Item -LiteralPath $path -Force
        if($item.Length -gt 200 -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)){throw 'Invalid session record'}
        $saved=[IO.File]::ReadAllText($path).Trim()
        if($saved -cmatch "^$boot/([0-9A-F]{48})$"){$token=$Matches[1]}
    }
    if(!$token) {
        $token=[Convert]::ToHexString([Security.Cryptography.RandomNumberGenerator]::GetBytes(24))
        $tmp=Join-Path $build ([guid]::NewGuid().ToString('N')+'.tmp')
        [IO.File]::WriteAllText($tmp,"$boot/$token",[Text.Encoding]::ASCII)
        [IO.File]::Move($tmp,$path,$true)
    }
    $env:AIC_RUN_ID=$token
}
Start-Transcript -Path "$build\last-session.txt" -Force | Out-Null
try {
    Clear-AicTrust
    Assert-Prereq
    Set-AicRunIdentity
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class AicDevice {
    [DllImport("newdev.dll",CharSet=CharSet.Unicode,SetLastError=true)]
    public static extern bool UpdateDriverForPlugAndPlayDevicesW(IntPtr parent, string id, string inf, uint flags, out bool reboot);
}
'@
    $cert=New-SelfSignedCertificate -Type CodeSigningCert -Subject "CN=AIC368B ephemeral $([Guid]::NewGuid())" -CertStoreLocation Cert:\CurrentUser\My -KeyExportPolicy NonExportable -HashAlgorithm SHA256 -NotAfter (Get-Date).AddHours(1)
    $thumb=$cert.Thumbprint
    try {
        Set-Content -LiteralPath $receipt -Value $thumb -Encoding ascii
        $signed=Set-AuthenticodeSignature -FilePath $cat -Certificate $cert -HashAlgorithm SHA256
        if($signed.SignerCertificate.Thumbprint -ne $thumb){throw 'Signing failed'}
        $public=[Security.Cryptography.X509Certificates.X509Certificate2]::new($cert.RawData)
    } finally {
        Remove-Item -LiteralPath "Cert:\CurrentUser\My\$thumb" -DeleteKey -Force
    }
    $changed=$false
    try {
        try {
            foreach($name in 'Root','TrustedPublisher') {
                $s=[Security.Cryptography.X509Certificates.X509Store]::new($name,'LocalMachine')
                try {$s.Open('ReadWrite'); $s.Add($public)} finally {$s.Close()}
            }
            $ok=Get-AuthenticodeSignature $cat
            if ($ok.Status -ne 'Valid' -or $ok.SignerCertificate.Thumbprint -ne $thumb){throw "Signature: $($ok.Status)"}
            Assert-FileDigest $inf $infDigest
            $null=Get-AicDevice $wifiId
            $reboot=$false
            $changed=$true
            if(![AicDevice]::UpdateDriverForPlugAndPlayDevicesW([IntPtr]::Zero,$wifiId,$inf,5,[ref]$reboot)) {
                $code=[Runtime.InteropServices.Marshal]::GetLastWin32Error()
                throw "Binding failed $code"
            }
            if($reboot) {throw 'Restart requested. No reboot performed.'}
        } finally {
            Clear-AicTrust
        }
        Start-Sleep -Milliseconds 700
        $dev=Get-AicDevice $wifiId
        if($dev.Service -ne 'WinUSB' -or $dev.ConfigManagerErrorCode -ne 0 -or (Get-AicDevice $btId).Service -ne 'BTHUSB') {throw 'Unexpected device binding'}
        Assert-FileDigest $exe $ExeSha256
        $p=Start-Process -FilePath $exe -ArgumentList "--$Mode" -WindowStyle Hidden -RedirectStandardOutput "$build\probe.out" -RedirectStandardError "$build\probe.err" -PassThru
        try {
            while(!$p.WaitForExit(2000)){
                if($controller.HasExited){
                    if(!$p.WaitForExit(12000)){throw 'Controller closed unexpectedly'}
                    break
                }
                if(Test-Path -LiteralPath "$build\end-session.flag"){
                    if(!$p.WaitForExit(30000)){throw 'Radio stop timed out'}
                    break
                }
            }
        } finally {
            if(!$p.HasExited){$p.Kill($true);$p.WaitForExit()}
        }
        $p.Refresh()
        Get-Content "$build\probe.out","$build\probe.err"
        if($p.ExitCode -ne 0){throw "Probe failed: $($p.ExitCode)"}
    } finally {
        if($changed){Restore-AicDevice}
    }
} finally {Stop-Transcript | Out-Null}

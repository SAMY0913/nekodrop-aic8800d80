# Only remove our exact Wi-Fi-only package. Keep the original in the driver store.
param([switch]$Library)
$ErrorActionPreference='Stop'
$receipt="$PSScriptRoot\..\build\signer.txt"
function Clear-AicTrust {
    if(!(Test-Path -LiteralPath $receipt)){return}
    $fingerprint=(Get-Content -LiteralPath $receipt -Raw).Trim()
    if($fingerprint -notmatch '^[a-fA-F0-9]{40}$'){throw 'Invalid signing receipt'}
    $issues=@()
    foreach($name in 'LocalMachine\TrustedPublisher','LocalMachine\Root','CurrentUser\My') {
        try {
            $path="Cert:\$name\$fingerprint"
            if(Test-Path -LiteralPath $path){
                $s=Get-Item -LiteralPath $path
                if($s.Subject -notmatch '^CN=AIC368B ephemeral [a-fA-F0-9-]{36}$'){throw 'Not a lab certificate'}
                if($s.HasPrivateKey){Remove-Item -LiteralPath $path -DeleteKey -Force}
                else {Remove-Item -LiteralPath $path -Force}
                if(Test-Path -LiteralPath $path){throw "Still present in $name"}
            }
        } catch {$issues+=$_.Exception.Message}
    }
    if($issues.Count){throw ($issues -join ', ')}
    Write-Host "No temporary signing material remains: $fingerprint"
}
$wifiId='USB\VID_368B&PID_8D81&REV_0100&MI_02'
$btId='USB\VID_368B&PID_8D81&REV_0100&MI_00'
$infDigest='4486C5F707F9D2D139A60875A56D5FFE4443F900E05795E34CF006F4D8159DFE'
$vendorDigest='264C85A40E62764522F102011682D6038276982F7B19104D05E16ABF7C6587BC'
# Match the installed, signed driver package by its contents, not an OEM slot.
function Get-AicStore {
    $base="$env:windir\System32\DriverStore\FileRepository"
    $hit=@(Get-ChildItem -LiteralPath $base -Directory -Filter 'aicusbwifi.inf_amd64_*' | Where-Object {
        $file=Join-Path $_.FullName 'aicusbwifi.inf'
        (Test-Path -LiteralPath $file) -and (Get-FileHash -LiteralPath $file).Hash -eq $vendorDigest
    })
    if($hit.Count -ne 1){throw 'Expected exactly one matching AIC vendor package (6.40.60.312).'}
    $hit[0].FullName
}
function Assert-FileDigest([string]$Path,[string]$Digest) {
    if ((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -ne $Digest) { throw "File mismatch: $Path" }
}
function Get-AicDevice([string]$Id) {
    $list=@(Get-CimInstance Win32_PnPEntity -Filter "PNPDeviceID LIKE 'USB%VID_368B&PID_8D81%'" | Where-Object { $_.Present -and $_.HardwareID -contains $Id })
    if ($list.Count -ne 1) { throw "Expected one $Id, got $($list.Count)" }
    $list[0]
}
function Get-LabPackages {
    Get-ChildItem -LiteralPath "$env:windir\INF" -Filter 'oem*.inf' -File | Where-Object {
        $_.Name -match '^oem\d+\.inf$' -and $_.Length -eq 793 -and (Get-FileHash -LiteralPath $_.FullName).Hash -eq $infDigest
    }
}
function Assert-AicRestored {
    $wifi=Get-AicDevice $wifiId
    $bt=Get-AicDevice $btId
    if($wifi.Service -ne 'aicusbwifi' -or $wifi.ConfigManagerErrorCode -ne 0 -or $bt.Service -ne 'BTHUSB' -or $bt.ConfigManagerErrorCode -ne 0) {
        throw "Wi-Fi=$($wifi.Service)/$($wifi.ConfigManagerErrorCode), Bluetooth=$($bt.Service)/$($bt.ConfigManagerErrorCode)"
    }
    $active=Get-PnpDeviceProperty -InstanceId $wifi.PNPDeviceID -KeyName DEVPKEY_Device_DriverInfPath
    if($active.Data -notmatch '^oem[0-9]+\.inf$'){throw 'Original OEM driver not active'}
    Assert-FileDigest "$env:windir\INF\$($active.Data)" $vendorDigest
}
function Restore-AicDevice {
    $store=Get-AicStore
    Assert-FileDigest "$store\aicusbwifi.inf" $vendorDigest
    $pkgs=@(Get-LabPackages)
    if(!([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){
        Assert-AicRestored
        if($pkgs.Count){throw 'Lab driver removal pending. Wait for the administrator session to finish.'}
        Write-Host 'Verified original Wi-Fi and Bluetooth. No temporary package.'
        return
    }
    if ($pkgs.Count -gt 1) {throw 'Unexpected duplicate lab packages'}
    foreach ($pkg in $pkgs) {
        Write-Host "Uninstalling temporary $($pkg.Name)"
        & "$env:windir\System32\pnputil.exe" /delete-driver $pkg.Name /uninstall | Out-Host
        if ($LASTEXITCODE -ne 0) {Write-Warning "Removal result $LASTEXITCODE"}
    }
    for($k=0;$k -lt 12;$k++) {
        try {
            Assert-AicRestored
            if(@(Get-LabPackages).Count) {throw 'Lab package still present'}
            Write-Host 'RESTORED: aicusbwifi + BTHUSB OK. No temporary package.'
            return
        } catch {
            if($k -eq 3) {
                if($pkgs.Count -eq 1 -and (Test-Path -LiteralPath $pkgs[0].FullName)) {
                    Assert-FileDigest $pkgs[0].FullName $infDigest
                    & "$env:windir\System32\pnputil.exe" /delete-driver $pkgs[0].Name /uninstall | Out-Host
                }
                & "$env:windir\System32\pnputil.exe" /scan-devices | Out-Host
            }
            if($k -eq 7) {
                & "$env:windir\System32\pnputil.exe" /add-driver "$store\aicusbwifi.inf" /install | Out-Host
            }
            if($k -eq 11) {throw}
            Start-Sleep -Milliseconds 850
        }
    }
}
if(!$Library) { try { Clear-AicTrust } finally { Restore-AicDevice } }

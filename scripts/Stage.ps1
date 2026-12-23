#Requires -Version 7.2
# Prepare a separate local build, never overwrite an existing installation.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Checkout,
      [Parameter(Mandatory)][string]$StockApp,
      [Parameter(Mandatory)][string]$Destination,
      [ValidateSet('debug','release')][string]$Profile='release')
$ErrorActionPreference='Stop'
$repo=(Resolve-Path -LiteralPath $Checkout).Path
$src=(Resolve-Path -LiteralPath $StockApp).Path
$dst=[IO.Path]::GetFullPath($Destination)
if(!( [IO.Path]::IsPathFullyQualified($Destination)) -or (Test-Path -LiteralPath $dst) -or
   $dst.StartsWith("$repo\",[StringComparison]::OrdinalIgnoreCase) -or
   $dst.StartsWith("$src\",[StringComparison]::OrdinalIgnoreCase)){throw 'Use a new absolute path outside the source and original app'}
$radio="$repo\aicradio"
. "$radio\tools\restore.ps1" -Library
$store=Get-AicStore
Assert-AicRestored
Assert-FileDigest "$src\nekodrop-engine.exe" '8550A3C47BDF12553789994AAB798B8511CC10F7D20A2F6128780D93DA36D0D9'
Assert-FileDigest "$src\awdl\awdld.exe" 'E91EA214FCA017D2D0A71BE065C1AFA265C42000479D1F27159AD24C8CDE3765'
Assert-FileDigest "$src\awdl\wintun.dll" 'E5DA8447DC2C320EDC0FC52FA01885C103DE8C118481F683643CACC3220DAFCE'
Assert-FileDigest "$radio\build\package\aic-lab.inf" $infDigest
$target=if($env:CARGO_TARGET_DIR){$env:CARGO_TARGET_DIR}else{"$repo\rust\target"}
$gui="$target\$Profile\nekodrop-gpui.exe"
foreach($file in $gui,"$radio\build\nekodrop-radio-aic.exe","$radio\build\package\aic-lab.cat"){
    if(!(Test-Path -LiteralPath $file -PathType Leaf)){throw "Missing build output: $file"}
}
$root="$dst\aic"
[void](New-Item -ItemType Directory -Path $dst)
foreach($n in 'aic\tools','aic\build\package','aic\build\service','aic\driver','aic\vendor','awdl','plugins','licenses'){
    [void][IO.Directory]::CreateDirectory("$dst\$n")
}
& rustc --edition=2021 -D warnings -O "$radio\custom\control.rs" -o "$root\aic-control.exe"
if($LASTEXITCODE){throw 'Controller build failed'}
(Get-Process -Id $PID).Path | Set-Content "$root\pwsh.path" -Encoding utf8NoBOM
Copy-Item -LiteralPath "$radio\custom\control.ps1" -Destination $root
foreach($n in 'nekodrop-engine.exe','nekodrop-plugin-host.exe','nekodrop-huaweishare.exe','modules.json'){
    Copy-Item -LiteralPath "$src\$n" -Destination $dst
}
Copy-Item -LiteralPath "$src\nekodrop-engine.exe" -Destination "$root\build\service"
foreach($n in 'awdld.exe','wintun.dll'){Copy-Item -LiteralPath "$src\awdl\$n" -Destination "$dst\awdl"}
Copy-Item "$src\licenses\*" -Destination "$dst\licenses" -Recurse
Get-ChildItem -LiteralPath $src -File | Where-Object Name -Match 'LICENSE|NOTICE' | Copy-Item -Destination $dst
Copy-Item -LiteralPath "$repo\LICENSE" -Destination $dst
foreach($n in 'aic-lab.cat','aic-lab.inf'){
    Copy-Item -LiteralPath "$radio\build\package\$n" -Destination "$root\driver"
    Copy-Item -LiteralPath "$root\driver\$n" -Destination "$root\build\package"
}
foreach($n in 'aicusbwifi.inf','aicusbwifi.cat','aicusbwifi.sys'){
    Copy-Item -LiteralPath "$store\$n" -Destination "$root\vendor"
}
foreach($n in 'restore.ps1','roundtrip.ps1'){Copy-Item -LiteralPath "$radio\tools\$n" -Destination "$root\tools"}
Copy-Item -LiteralPath "$radio\build\nekodrop-radio-aic.exe" -Destination "$root\build"
$files=@('tools\roundtrip.ps1','tools\restore.ps1','driver\aic-lab.inf','driver\aic-lab.cat','build\service\nekodrop-engine.exe','build\nekodrop-radio-aic.exe','control.ps1','aic-control.exe')
$files | ForEach-Object {[pscustomobject]@{file=$_;sha256=(Get-FileHash -LiteralPath "$root\$_").Hash}} | ConvertTo-Json | Set-Content "$root\files.json" -Encoding ascii
foreach($mode in 'cn-phone149','cn-home6'){
    & "$root\tools\roundtrip.ps1" -Custom -CheckOnly -Mode $mode -ExeSha256 (Get-FileHash "$root\build\nekodrop-radio-aic.exe").Hash
}
Copy-Item -LiteralPath $gui -Destination "$dst\nekodrop-aic.exe"
Write-Host 'Staged. No system driver was installed or changed. Do not redistribute this local folder.'

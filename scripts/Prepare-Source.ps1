#Requires -Version 7.2
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Upstream)
$ErrorActionPreference='Stop'
$base='b76a14a213b7e0ec2b9244f556be1680fc9c2b76'
$root=(Resolve-Path -LiteralPath "$PSScriptRoot\..").Path
$checkout=(Resolve-Path -LiteralPath $Upstream).Path
$patch="$root\patches\nekodrop-aic.patch"
if((git -C $checkout rev-parse HEAD) -ne $base){throw "Expected upstream commit $base"}
if((git -C $checkout status --porcelain) -or $LASTEXITCODE){throw 'Use a fresh, clean checkout'}
if(Test-Path "$checkout\aicradio"){throw 'Existing aicradio folder. Nothing changed.'}
git -C $checkout apply --check $patch
if($LASTEXITCODE){throw 'Patch check failed'}
git -C $checkout apply $patch
if($LASTEXITCODE){throw 'Patch failed'}
# Copy only published sources; never pick up local build outputs.
foreach($file in Get-ChildItem "$root\aicradio" -File -Recurse){
    if($file.Extension -notin '.rs','.ps1','.py','.inf','.h','.c'){continue}
    $rel=[IO.Path]::GetRelativePath($root,$file.FullName)
    if($rel -notmatch '^aicradio[\\/](?:(?:driver|tools|custom)[\\/])?[^\\/]+$'){continue}
    $out=Join-Path $checkout $rel
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($out))
    Copy-Item -LiteralPath $file.FullName -Destination $out
}
Write-Host "Patched $checkout. No driver or application was started."

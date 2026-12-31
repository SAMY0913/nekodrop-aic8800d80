#Requires -Version 7.2
# Offline replay. No radio, driver or application is launched.
$ErrorActionPreference='Stop'
$scratch=Join-Path ([IO.Path]::GetTempPath()) ('nekodrop-test-'+[guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($scratch)
try {
foreach($path in 'tools/roundtrip.ps1','custom/control.ps1'){
 $errors=$null
 $ast=[Management.Automation.Language.Parser]::ParseFile("$PSScriptRoot/../aicradio/$path",[ref]$null,[ref]$errors)
 if($errors){throw $errors[0]}
 foreach($fn in $ast.FindAll({param($n) $n -is [Management.Automation.Language.FunctionDefinitionAst] -and $n.Name -in 'Get-StartupFailure','Wait-WifiBinding','Test-StartupAllowed','Restart-WifiFunction'},$true)){
  . ([scriptblock]::Create($fn.Extent.Text))
 }
}
$usb='USB verified 368B:8D81 REV_0100 MI_02; bulk 01/81/02'
$timeout="MM_VERSION_CFM timeout`nMM_VERSION_CFM timeout"
$write="$usb`nAirDrop client connections=0 owner_mismatch=0`nDiscovery: submitted=0 confirmations=0 fw_done=0 failed=1 peer_references=0"
$runtime="$usb`nrequested=5745 MHz index=0 confirmed=5745 MHz`nDiscovery: submitted=705 confirmations=705 fw_done=705 failed=0 peer_references=0"
$shutdown='no confirmation for 0008'
function Check($ok,$what){if(!$ok){throw $what};"PASS $what"}
Check ((Get-StartupFailure 5 $usb $timeout 6) -eq 'firmware') 'firmware timeout'
Check ((Get-StartupFailure 6 $write '' 2) -eq 'first-write') 'first write'
Check (!(Get-StartupFailure 6 ($write.Replace('submitted=0','submitted=1')) '' 1)) 'previous traffic'
Check (!(Get-StartupFailure 6 ($write.Replace('connections=0','connections=1')) '' 1)) 'client'
Check (!(Get-StartupFailure 6 $write '' 20)) 'late failure'
Check (!(Get-StartupFailure 0 $write '' 1)) 'normal release'
Check (!(Get-StartupFailure 5 $usb 'access denied' 3)) 'unknown error'
Check ((Get-StartupFailure 6 $runtime $shutdown 71) -eq 'radio-lost') 'established radio exited'
Check (!(Get-StartupFailure 0 $runtime $shutdown 71)) 'user stop'
Check (!(Get-StartupFailure 6 $runtime 'other error' 71)) 'unrelated failure'
$wifiId='wifi';$btId='bt';$targetId='same';$btInstance='b';$Custom=$true
$controller=[pscustomobject]@{HasExited=$false};$build=$scratch
$wi=[pscustomobject]@{HardwareID=@('wifi');Present=$true;PNPDeviceID='same';Service='WinUSB';ConfigManagerErrorCode=0}
$bt=[pscustomobject]@{HardwareID=@('bt');Present=$true;PNPDeviceID='b';Service='BTHUSB';ConfigManagerErrorCode=0}
$script:reads=0
function Get-CimInstance {param($ClassName,$Filter) $script:reads++;$bt;if($script:reads -ge 3){$wi}}
Wait-WifiBinding
Check ($script:reads -ge 4) 'temporary disappearance and stable return'
$wi.PNPDeviceID='different'
try {Wait-WifiBinding;throw 'missed'} catch {Check ($_.Exception.Message -match 'identity') 'swapped device'}
$controller.HasExited=$true
Check (!(Test-StartupAllowed)) 'owner exited'
$controller.HasExited=$false
New-Item "$build/end-session.flag" -ItemType File|Out-Null
try{Check (!(Test-StartupAllowed)) 'release during recovery'}finally{Remove-Item -LiteralPath "$build/end-session.flag"}
# Replay only the worker loop, with no real devices, network or driver commands.
$tree=[Management.Automation.Language.Parser]::ParseFile("$PSScriptRoot/../aicradio/tools/roundtrip.ps1",[ref]$null,[ref]$null)
$loop=$tree.Find({param($n) $n -is [Management.Automation.Language.ForStatementAst] -and $n.Extent.Text.StartsWith('for($attempt=')},$true)
if(!$loop){throw 'loop not found'}
$exec=[scriptblock]::Create($loop.Extent.Text)
function Assert-FileDigest {}
function Restart-WifiFunction {$script:resets++}
function Start-Process {
    $script:starts++
    $code=$script:codes[$script:starts-1]
    [IO.File]::WriteAllText("$build/probe.out",$(if($code -eq 6){$write}else{$usb}))
    [IO.File]::WriteAllText("$build/probe.err",$(if($code -eq 5){$timeout}else{''}))
    $fake=[pscustomobject]@{HasExited=$true;ExitCode=$code}
    $fake|Add-Member ScriptMethod WaitForExit {return $true}
    $fake|Add-Member ScriptMethod Refresh {}
    $fake|Add-Member ScriptMethod Dispose {}
    return $fake
}
$Mode='cn-phone149';$TemporaryRules=$false
foreach($case in @(@(5,0),@(6,0),@(5,5),@(4),@(0))){
    $script:codes=$case;$script:starts=0;$script:resets=0
    $failed=$false
    try {& $exec *> $null} catch {if($_.Exception.Message -notmatch '^Probe failed:'){throw};$failed=$true}
    Check ($starts -eq $case.Count -and $resets -eq $case.Count-1 -and $failed -eq ($case[-1] -ne 0)) "worker sequence $case"
}
$watch=$ast.Find({param($n) $n -is [Management.Automation.Language.WhileStatementAst] -and $n.Extent.Text.StartsWith('while ((Get-Request) -eq $channel)')},$true)
if(!$watch){throw 'controller loop missing'}
$monitor=[scriptblock]::Create($watch.Extent.Text)
function Get-Request {if($script:idx -lt $timeline.Count){149}else{0}}
function Test-AwdlLink {
    $step=$timeline[$script:idx++]
    $elapsed.Elapsed=[TimeSpan]::FromSeconds($step[0])
    $elapsed.ElapsedMilliseconds=$step[0]*1000
    return $step[1]
}
function Start-Sleep {param($Milliseconds)}
function Publish-State {param($message,$phase='busy') $script:seen+=$phase}
function Write-ControllerEvent {param($kind,$failure) $script:event=$kind}
$publish=$ast.Find({param($n) $n -is [Management.Automation.Language.FunctionDefinitionAst] -and $n.Name -eq 'Publish-Live'},$true)
. ([scriptblock]::Create($publish.Extent.Text))
& {
 function Publish-State {throw [System.UnauthorizedAccessException]::new()}
 Publish-Live 'ready' 'active'
 Check ($script:event -eq 'state-write') 'status file lock does not kill radio'
}
function Replay($timeline){
    $script:idx=0;$script:seen=@()
    $elapsed=[pscustomobject]@{Elapsed=[TimeSpan]::Zero;ElapsedMilliseconds=0}
    $admin=[pscustomobject]@{HasExited=$false}
    $channel=149;$active=$false;$next=0;$downSince=$null;$upSince=$null
    & $monitor
}
Replay @(@(1,$true),@(6,$true),@(130,$false),@(131,$true))
Check (($seen -join ',') -eq 'busy,active,active') 'short drop after two minutes'
Replay @(@(1,$true),@(6,$true),@(130,$false),@(132,$false),@(140,$true),@(145,$true))
Check (($seen -join ',') -eq 'busy,active,busy,busy,active') 'long session reconnect'
try {Replay @(@(1,$true),@(6,$true),@(130,$false),@(187,$false));throw 'missed'} catch {Check ($_.Exception.Message -eq 'Lost radio') 'bounded wait'}

} finally {
    foreach($file in 'end-session.flag','probe.out','probe.err'){
        [IO.File]::Delete([IO.Path]::Combine($scratch,$file))
    }
    [IO.Directory]::Delete($scratch,$false)
}

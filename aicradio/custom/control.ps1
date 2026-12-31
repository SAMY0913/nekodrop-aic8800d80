#Requires -Version 7.2
param(
    [Parameter(Mandatory,Position=0)][ValidateSet('149','6','release')][string]$Action,
    [Parameter(Mandatory,Position=1)][ValidateRange(1,2147483647)][int]$GuiPid
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$build = "$root\build"
$flag = "$build\end-session.flag"
$status = "$root\status.json"
$hostExe = (Get-Process -Id $PID).Path
$gui = Get-Process -Id $GuiPid -ErrorAction SilentlyContinue
if (!$gui -or $gui.SessionId -ne (Get-Process -Id $PID).SessionId -or
    $gui.Path -ne [IO.Path]::GetFullPath("$root\..\nekodrop-aic.exe")) { exit 2 }
$null = $gui.Handle # Retain this process, even if its PID is recycled.

function Enter-Lock($Mutex, [int]$Timeout) {
    try { return $Mutex.WaitOne($Timeout) }
    catch [Threading.AbandonedMutexException] { return $true }
}

# The UI treats a snapshot older than six seconds as offline. Use one writer,
# including while RunAs is blocked on the secure desktop.
function Publish-State([string]$Message, [string]$Phase = 'busy') {
    $json = [ordered]@{
        active = $Phase -eq 'active'
        channel = $channel
        ownerPid = $GuiPid
        message = $Message
        busy = $Phase -eq 'busy'
        error = $Phase -eq 'error'
    } | ConvertTo-Json -Compress
    $tmp = "$status.$PID.tmp"
    [IO.File]::WriteAllText($tmp, $json, [Text.UTF8Encoding]::new($false))
    for ($i=0; ; $i++) {
        try { [IO.File]::Move($tmp, $status, $true); break }
        catch [IO.IOException] {
            if ($i -ge 8) { throw }
            Start-Sleep -Milliseconds 25
        }
    }
}

function Get-Request {
    if ($gui.HasExited) { return 0 }
    return $view.ReadInt32(0)
}

function Publish-Pulse([string]$Message) {
    # A busy or unavailable status file must not interrupt an in-flight
    # elevation or release the session lock while restoration is pending.
    try { Publish-State $Message } catch { }
}
function Write-ControllerEvent([string]$Kind,$Failure) {
    try {
        $details = if ($Failure) { " $($Failure.Exception.GetBaseException().GetType().Name) code=$($Failure.Exception.GetBaseException().HResult) line=$($Failure.InvocationInfo.ScriptLineNumber)" } else { '' }
        [IO.File]::AppendAllText("$build\controller.log","$([DateTime]::Now.ToString('s')) $Kind$details`r`n")
    } catch {}
}
function Publish-Live([string]$Message,[string]$Phase='busy') {
    try { Publish-State $Message $Phase }
    catch { Write-ControllerEvent 'state-write' $_ }
}

# Run bounded checks and the UAC prompt on a separate PowerShell runspace.
# No child services, protocol workers or independent heartbeat processes.
function Invoke-Phase([string]$Message, [scriptblock]$Work, [object[]]$Values) {
    Publish-State $Message
    $ps = [PowerShell]::Create()
    try {
        $null = $ps.AddScript('$ErrorActionPreference = "Stop"; & {' + $Work.ToString() + '} @args')
        foreach ($v in $Values) { $null = $ps.AddArgument($v) }
        $async = $ps.BeginInvoke()
        while (!$async.AsyncWaitHandle.WaitOne(900)) {
            Publish-Pulse $Message
        }
        $output = $ps.EndInvoke($async)
        # EndInvoke rethrows terminating errors. Suppressed "not found" errors
        # from the conflict probes are expected and must not fail the phase.
        $output
    } finally { $ps.Dispose() }
}

function Test-AwdlLink {
    foreach ($nic in [Net.NetworkInformation.NetworkInterface]::GetAllNetworkInterfaces()) {
        if ($nic.Name -ne 'awdl0' -or $nic.OperationalStatus -ne 'Up') { continue }
        foreach ($addr in $nic.GetIPProperties().UnicastAddresses) {
            if ($addr.Address.IsIPv6LinkLocal -and $addr.DuplicateAddressDetectionState -eq 'Preferred') {
                return $true
            }
        }
    }
    return $false
}

function Invoke-Session {
    $mode = if ($channel -eq 6) { 'cn-home6' } else { 'cn-phone149' }
    $script:problem = '检查未通过。请确认有线网络可用、AIC Wi-Fi 已断开、其他无线会话已退出，且安装文件完整。'
    $hash = Invoke-Phase '正在校验无线组件和原厂驱动' {
        param($base, $mode)
        $required = @('driver\aic-lab.inf','driver\aic-lab.cat','tools\roundtrip.ps1',
            'tools\restore.ps1','build\service\nekodrop-engine.exe','build\nekodrop-radio-aic.exe')
        $files = @{}
        foreach ($item in (Get-Content -LiteralPath "$base\files.json" -Raw | ConvertFrom-Json)) {
            $name = ([string]$item.file).Replace('/','\')
            if ($name -in $required) { $files[$name] = [string]$item.sha256 }
        }
        foreach ($name in $required) {
            if ($files[$name] -notmatch '^[A-Fa-f0-9]{64}$' -or
                (Get-FileHash -LiteralPath "$base\$name" -Algorithm SHA256).Hash -ne $files[$name]) {
                throw 'Package mismatch'
            }
        }
        if (Get-Process -Name 'nekodrop-radio-aic','nekodrop-radio-pad','awdld' -ErrorAction SilentlyContinue) {
            throw 'Radio already in use'
        }
        $build = "$base\build"
        if (Test-Path -LiteralPath "$build\nekodrop-radio-pad.exe") { throw 'Unexpected alternate radio' }
        $null = [IO.Directory]::CreateDirectory("$build\package")
        foreach ($name in 'aic-lab.inf','aic-lab.cat') {
            Copy-Item -LiteralPath "$base\driver\$name" -Destination "$build\package\$name" -Force
        }
        $digest = $files['build\nekodrop-radio-aic.exe']
        & "$base\tools\roundtrip.ps1" -CheckOnly -Custom -LauncherId $PID -Mode $mode -ExeSha256 $digest | Out-Null
        [IO.File]::Delete("$build\end-session.flag")
        return $digest
    } @($root, $mode)
    if ((Get-Request) -ne $channel) { return }
    if ($hash -isnot [string] -or $hash -notmatch '^[A-Fa-f0-9]{64}$') { throw 'Invalid digest' }
    $line = '-NoProfile -NonInteractive -File "' + $root + '\tools\roundtrip.ps1" -Mode ' + $mode +
        ' -LauncherId ' + $PID + ' -ExeSha256 ' + $hash + ' -Custom'
    if ($channel -eq 149) { $line += ' -Mtu1500' }
    $script:problem = '未获得管理员授权，未启动无线后端。'
    $admin = Invoke-Phase '等待管理员确认临时切换 AIC 无线网卡' {
        param($exe, $line)
        Start-Process -FilePath $exe -Verb RunAs -WindowStyle Hidden -ArgumentList $line -PassThru
    } @($hostExe, $line)
    $script:problem = '无线接口未就绪，请检查网卡、原厂驱动和有线连接。'
    try {
        try { [IO.File]::WriteAllText("$build\controller.log",'') } catch {}
        Write-ControllerEvent 'start'
        $elapsed = [Diagnostics.Stopwatch]::StartNew()
        $active = $false
        $upSince = $null
        $downSince = $null
        $next = 0
        while ((Get-Request) -eq $channel) {
            if ($admin.HasExited) { throw 'Unexpected shutdown' }
            try { $up = Test-AwdlLink }
            catch {
                Write-ControllerEvent 'link-query' $_
                $up = $false
            }
            if ($up -and $active) { $downSince = $null }
            if (!$up -and $active) {
                if ($null -eq $downSince) { $downSince = $elapsed.Elapsed.TotalSeconds }
                if ($elapsed.Elapsed.TotalSeconds - $downSince -lt 1.5) {
                    Start-Sleep -Milliseconds 180
                    continue
                }
            }
            if (!$up) { $upSince = $null }
            if ($up -and !$active) {
                if ($null -eq $upSince) { $upSince = $elapsed.Elapsed.TotalSeconds }
                $up = ($elapsed.Elapsed.TotalSeconds - $upSince) -ge 4
            }
            if (!$up -and $null -ne $downSince -and $elapsed.Elapsed.TotalSeconds - $downSince -ge 55) { throw 'Lost radio' }
            if (!$up -and $null -eq $downSince -and $elapsed.Elapsed.TotalSeconds -ge 85) { throw 'Timeout' }
            if ($up -ne $active -or $elapsed.ElapsedMilliseconds -ge $next) {
                if($up -ne $active){Write-ControllerEvent "link=$up"}
                $active = $up
                if ($up) {
                    $downSince = $null
                    $script:problem = '无线连接意外中断，请重新启用。'
                    Publish-Live "AIC 无线已就绪，信道 $channel" 'active'
                } elseif ($null -ne $downSince) {
                    Publish-Live '无线连接中断，正在等待网卡恢复'
                } elseif ($elapsed.Elapsed.TotalSeconds -ge 18) {
                    Publish-Live '正在等待网卡就绪或自动重试，请勿拔卡'
                } else { Publish-Live "正在建立信道 $channel 的无线接口" }
                $next = $elapsed.ElapsedMilliseconds + 850
            }
            Start-Sleep -Milliseconds 180
        }
        Write-ControllerEvent 'requested-stop'
    } catch {
        Write-ControllerEvent 'monitor-error' $_
        throw
    } finally {
        $previous = $script:problem
        $script:problem = '未确认原厂 Wi-Fi 和蓝牙已恢复，请检查 build\last-session.txt。'
        if (!$admin.HasExited) { [IO.File]::WriteAllText($flag, '') }
        Publish-Pulse '正在恢复原厂 Wi-Fi 和蓝牙'
        $wait = [Diagnostics.Stopwatch]::StartNew()
        while (!$admin.WaitForExit(900)) {
            if ($wait.Elapsed.TotalSeconds -gt 125) { Publish-Pulse '恢复耗时较长，请勿拔卡或重复启动' }
            else { Publish-Pulse '正在恢复原厂 Wi-Fi 和蓝牙' }
        }
        $exitCode = $admin.ExitCode
        $admin.Dispose()
        Invoke-Phase '正在确认原厂驱动和蓝牙状态' {
            param($base)
            . "$base\tools\restore.ps1" -Library
            Assert-AicRestored
            if (@(Get-LabPackages).Count) { throw 'Temporary package remains' }
        } @($root)
        [IO.File]::Delete($flag)
        $script:problem = $previous
        if ($exitCode -ne 0) {
            $script:problem = '无线后端异常退出，已确认原厂驱动恢复。请检查 build\last-session.txt。'
            throw 'Backend failed'
        }
    }
}

$channel = if ($Action -eq 'release') { 0 } else { [int]$Action }
$gate = [Threading.Mutex]::new($false, 'Local\NekodropAic368BCommand')
$session = [Threading.Mutex]::new($false, 'Local\NekodropAic368BSession')
$mapName = "Local\NekodropAic368BRequest-$GuiPid"
$gateHeld = $own = $false
$map = $view = $null
$problem = '无法初始化无线控制器。'
try {
    $gateHeld = Enter-Lock $gate 5000
    if (!$gateHeld) { exit 3 }
    $own = Enter-Lock $session 0
    if (!$own) {
        # Only the controller for the same live GUI accepts requests. Never
        # signal an older edition via its shared end-session flag.
        try { $map = [IO.MemoryMappedFiles.MemoryMappedFile]::OpenExisting($mapName) }
        catch {
            if ($channel) { Publish-State '另一轮无线会话正在运行或恢复，请稍后重试。' 'error' }
            exit 4
        }
        $view = $map.CreateViewAccessor()
        $view.Write(0, [int]$channel)
        return
    }
    if (!$channel) { return }
    $principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
    if ($principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        $problem = '请使用普通用户权限运行应用，仅切换网卡时请求管理员确认。'
        throw 'Elevated GUI'
    }
    $map = [IO.MemoryMappedFiles.MemoryMappedFile]::CreateNew($mapName, 4)
    $view = $map.CreateViewAccessor()
    $view.Write(0, [int]$channel)
    while ($channel) {
        $gate.ReleaseMutex()
        $gateHeld = $false
        Invoke-Session
        $gateHeld = Enter-Lock $gate 5000
        if (!$gateHeld) { throw 'Command gate unavailable' }
        $channel = Get-Request
        if ($channel -notin 0,6,149) { throw 'Invalid channel' }
    }
    Publish-State '无线会话已结束，原厂 Wi-Fi 和蓝牙已恢复。' 'idle'
} catch {
    if ($own) { Publish-State $problem 'error' }
    exit 1
} finally {
    if ($view) { $view.Dispose() }
    if ($map) { $map.Dispose() }
    if ($own) { $session.ReleaseMutex() }
    if ($gateHeld) { $gate.ReleaseMutex() }
    $session.Dispose()
    $gate.Dispose()
    $gui.Dispose()
}

[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$watcher = (Resolve-Path (Join-Path $PSScriptRoot 'Watch-CodexSession.ps1')).Path
$build = Join-Path $PSScriptRoot '..\build-hidapi'
$hostExe = Join-Path $build 'codex_monitor.exe'
$mutex = [Threading.Mutex]::new($false, 'Local\CodexMonitorLauncher')
$locked = $false
try {
    $locked = $mutex.WaitOne(5000)
    if (-not $locked) { throw 'Another launcher is still starting the monitor.' }
    # Any watcher may control the same HID device, including one launched manually.
    $processes = @(Get-CimInstance Win32_Process -Filter "Name = 'pwsh.exe' OR Name = 'powershell.exe'" |
        Where-Object { $_.ProcessId -ne $PID -and $_.CommandLine -match '(?i)(?:^|\s)-file\s+"?[^"\r\n]*[\\/]Watch-CodexSession\.ps1"?(?:\s|$)' })
    if ($processes.Count -gt 0) {
        foreach ($existing in $processes) {
            $mode = if ($existing.CommandLine -match '(?i)\s-(ThreadId|SessionFile)\b') { 'fixed session' } else { 'automatic' }
            Write-Output "Codex Monitor is already running (PID $($existing.ProcessId), $mode)."
        }
        return
    }
    if (-not (Test-Path -LiteralPath $hostExe -PathType Leaf)) {
        throw 'Host executable not found. Build build-hidapi first.'
    }
    $shell = Get-Command pwsh.exe -ErrorAction SilentlyContinue
    $shellPath = if ($shell) { $shell.Source } else { (Get-Process -Id $PID).Path }
    $outLog = Join-Path $build 'watch-launch.out.log'
    $errLog = Join-Path $build 'watch-launch.err.log'
    $arguments = '-NoProfile -ExecutionPolicy Bypass -File "' + $watcher + '" -FollowLatest'
    $process = Start-Process -FilePath $shellPath -ArgumentList $arguments -WindowStyle Hidden `
        -RedirectStandardOutput $outLog -RedirectStandardError $errLog -PassThru
    Start-Sleep -Seconds 1
    $process.Refresh()
    if ($process.HasExited) { throw "Monitor exited during startup. See $errLog" }
    Write-Output "Codex Monitor started in automatic mode (PID $($process.Id))."
    Write-Output "Logs: $outLog and $errLog"
} finally {
    if ($locked) { $mutex.ReleaseMutex() }
    $mutex.Dispose()
}

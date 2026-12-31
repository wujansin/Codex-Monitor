[CmdletBinding(SupportsShouldProcess = $true)]
param()

$ErrorActionPreference = 'Stop'
$watcher = (Resolve-Path (Join-Path $PSScriptRoot 'Watch-CodexSession.ps1')).Path
$pattern = '(?i)(?:^|\s)-file\s+"?' + [regex]::Escape($watcher) + '"?(?:\s|$)'
$processes = @(Get-CimInstance Win32_Process -Filter "Name = 'pwsh.exe' OR Name = 'powershell.exe'" |
    Where-Object { $_.ProcessId -ne $PID -and $_.CommandLine -match $pattern })
if ($processes.Count -eq 0) {
    Write-Output 'Codex Monitor is not running for this project.'
    return
}
foreach ($process in $processes) {
    if ($PSCmdlet.ShouldProcess("Codex Monitor PID $($process.ProcessId)", 'Stop')) {
        Stop-Process -Id $process.ProcessId -ErrorAction Stop
        Write-Output "Stopped Codex Monitor (PID $($process.ProcessId))."
    }
}

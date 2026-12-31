$ErrorActionPreference = 'Stop'
$fixtureHome = Join-Path $PSScriptRoot ('.follow-test-' + [Guid]::NewGuid().ToString('N').Substring(0, 8))
$watcher = (Resolve-Path (Join-Path $PSScriptRoot '..\Tools\Watch-CodexSession.ps1')).Path
$job = $null
try {
    $sessionRoot = Join-Path $fixtureHome 'sessions'
    $null = [IO.Directory]::CreateDirectory($sessionRoot)
    function Write-TestRollout($Name, $Source, $Events) {
        $path = Join-Path $sessionRoot $Name
        $lines = @('{"type":"session_meta","payload":{"id":"test","source":' + ($Source | ConvertTo-Json -Compress) + '}}')
        $lines += $Events
        [IO.File]::WriteAllText($path, ($lines -join [char]10) + [char]10)
        return $path
    }
    function Wait-TestOutput($Pattern) {
        $deadline = [DateTime]::UtcNow.AddSeconds(15)
        do {
            $output = @(Receive-Job -Job $job -Keep)
            if (($output -join [char]10) -match [regex]::Escape($Pattern)) { return }
            if ($job.State -eq 'Failed') { throw "Watcher failed: $($job.ChildJobs[0].JobStateInfo.Reason)" }
            Start-Sleep -Milliseconds 200
        } while ([DateTime]::UtcNow -lt $deadline)
        throw "Timed out waiting for $Pattern"
    }
    $id = '00000000-0000-0000-0000-000000000001'
    $firstName = "rollout-2026-12-31T10-00-00-$id.jsonl"
    $secondName = "rollout-2026-12-31T11-00-00-${id}_00000000-0000-0000-0000-000000000002.jsonl"
    $first = Write-TestRollout $firstName 'vscode' '{"type":"event_msg","payload":{"type":"task_started"}}'
    $job = Start-Job -ScriptBlock {
        param($ScriptPath, $HomePath)
        $env:CODEX_HOME = $HomePath
        & $ScriptPath -FollowLatest -NoDevice
    } -ArgumentList $watcher, $fixtureHome
    Wait-TestOutput "Selected Codex session: $firstName"
    Wait-TestOutput 'State: THINKING'
    $second = Write-TestRollout $secondName 'vscode' @(
        '{"type":"event_msg","payload":{"type":"task_started"}}',
        '{"type":"event_msg","payload":{"type":"item_completed","item":{"type":"FileChange"}}}'
    )
    $null = Write-TestRollout "rollout-2026-12-31T12-00-00-$id.jsonl" @{ subagent = @{ other = 'guardian' } } @()
    Wait-TestOutput "Selected Codex session: $secondName"
    Wait-TestOutput 'State: CODING'
    [IO.File]::AppendAllText($first, '{"type":"event_msg","payload":{"type":"task_complete"}}' + [char]10)
    [IO.File]::AppendAllText($second, '{"type":"event_msg","payload":{"type":"task_complete"}}' + [char]10)
    Wait-TestOutput 'State: COMPLETED'
    [IO.File]::AppendAllText($second, '{"type":"event_msg","payload":{"type":"task_started"}}' + [char]10 +
        '{"type":"event_msg","payload":{"type":"turn_aborted","reason":"interrupted"}}' + [char]10)
    Wait-TestOutput 'State: ABORTED'
    $output = @(Receive-Job -Job $job -Keep) -join [char]10
    if ([regex]::Matches($output, 'Selected Codex session:').Count -ne 2) {
        throw 'Watcher switched to a subagent or an older session'
    }
    Write-Output 'test_session_follow: PASS'
} finally {
    if ($job) {
        Stop-Job -Job $job -ErrorAction SilentlyContinue
        Remove-Job -Job $job -ErrorAction SilentlyContinue
    }
    if ([IO.Directory]::Exists($fixtureHome)) { [IO.Directory]::Delete($fixtureHome, $true) }
}

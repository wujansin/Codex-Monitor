$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\Tools\Watch-CodexSession.ps1') -LibraryOnly

function Assert-Signal($Json, $Expected) {
    $actual = Get-CodexSessionSignal $Json
    if ($actual -ne $Expected) { throw "Expected [$Expected], got [$actual]" }
}

Assert-Signal '{"type":"event_msg","payload":{"type":"task_started"}}' 'THINKING'
Assert-Signal '{"type":"event_msg","payload":{"type":"item_completed","item":{"type":"FileChange"}}}' 'CODING'
Assert-Signal '{"type":"event_msg","payload":{"type":"item_completed","item":{"type":"CommandExecution","command":"ctest --output-on-failure"}}}' 'TESTING'
Assert-Signal '{"type":"event_msg","payload":{"type":"item_completed","item":{"type":"CommandExecution","command":"cmake --build build"}}}' 'CODING'
Assert-Signal '{"type":"event_msg","payload":{"type":"task_complete"}}' 'COMPLETED'
Assert-Signal '{"type":"event_msg","payload":{"type":"turn_aborted","reason":"interrupted"}}' 'ABORTED'
Assert-Signal '{"type":"event_msg","payload":{"type":"task_failed"}}' 'ERROR'
Assert-Signal '{"type":"response_item","payload":{"type":"task_started"}}' $null
Assert-Signal '{malformed' $null
$state = @{ Active = $false; Display = 'READY' }
Update-CodexSessionState $state 'COMPLETED'
if ($state.Display -ne 'READY') { throw 'Historical completion must be ignored' }
Update-CodexSessionState $state 'THINKING'
Update-CodexSessionState $state 'TESTING'
Update-CodexSessionState $state 'COMPLETED'
if ($state.Active -or $state.Display -ne 'COMPLETED') { throw 'Turn did not finish' }
Update-CodexSessionState $state 'THINKING'
Update-CodexSessionState $state 'ABORTED'
if ($state.Active -or $state.Display -ne 'ABORTED') { throw 'Turn did not abort' }
Update-CodexSessionState $state 'CODING'
if ($state.Display -ne 'ABORTED') { throw 'Late events must not override an aborted turn' }

$fixtureRoot = Join-Path ([IO.Path]::GetTempPath()) ('codex-watch-test-' + [Guid]::NewGuid().ToString('N'))
try {
    $null = [IO.Directory]::CreateDirectory($fixtureRoot)
    function New-TestSession($Name, $Source, $Parent) {
        $path = Join-Path $fixtureRoot $Name
        $record = @{
            type = 'session_meta'
            payload = @{ id = 'test'; source = $Source; parent_thread_id = $Parent }
        } | ConvertTo-Json -Depth 6 -Compress
        [IO.File]::WriteAllText($path, $record + [Environment]::NewLine)
        return $path
    }
    $id = '00000000-0000-0000-0000-000000000001'
    $old = New-TestSession "rollout-2026-12-31T10-00-00-$id.jsonl" 'vscode' $null
    $latest = New-TestSession "rollout-2026-12-31T11-00-00-$id.jsonl" 'vscode' $null
    $null = New-TestSession "rollout-2026-12-31T12-00-00-$id.jsonl" @{ subagent = @{ other = 'guardian' } } $null
    $null = New-TestSession "rollout-2026-12-31T13-00-00-$id.jsonl" 'vscode' 'parent'
    [IO.File]::SetLastWriteTimeUtc($old, [DateTime]::UtcNow.AddDays(1))
    $cache = @{}
    if ((Find-LatestCodexSessionFile $fixtureRoot $cache) -ne $latest) {
        throw 'Latest top-level session must be selected by creation time'
    }
    $partial = Join-Path $fixtureRoot "rollout-2026-12-31T14-00-00-$id.jsonl"
    [IO.File]::WriteAllText($partial, '{')
    if ((Find-LatestCodexSessionFile $fixtureRoot $cache) -ne $latest) {
        throw 'Incomplete session metadata must be skipped'
    }
    $new = New-TestSession "rollout-2026-12-31T14-00-00-$id.jsonl" 'vscode' $null
    if ((Find-LatestCodexSessionFile $fixtureRoot $cache) -ne $new) {
        throw 'New top-level session must be selected after metadata is available'
    }
} finally {
    if ([IO.Directory]::Exists($fixtureRoot)) { [IO.Directory]::Delete($fixtureRoot, $true) }
}
Write-Output 'test_session_watch: PASS'

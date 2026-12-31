[CmdletBinding()]
param(
    [string]$ThreadId,
    [string]$SessionFile,
    [switch]$FollowLatest,
    [string]$HostExe,
    [switch]$NoDevice,
    [int]$DurationSeconds = 0,
    [switch]$LibraryOnly
)

# Local Codex desktop session records contain private content. Only use event
# names and command classification, and never print or forward record contents.
function Get-CodexSessionSignal {
    param([string]$Line)
    if (-not $Line.Contains('"event_msg"')) { return $null }
    try { $record = $Line | ConvertFrom-Json -ErrorAction Stop } catch { return $null }
    if ($record.type -ne 'event_msg') { return $null }
    $event = $record.payload
    switch -CaseSensitive ($event.type) {
        'task_started' { return 'THINKING' }
        'task_complete' { return 'COMPLETED' }
        'task_failed' { return 'ERROR' }
        'turn_aborted' { return 'ABORTED' }
        'item_started' { }
        'item_completed' { }
        default {
            if ($event.type -match 'approval.*request|request.*approval') { return 'WAIT_APPROVAL' }
            return $null
        }
    }
    switch -CaseSensitive ($event.item.type) {
        'FileChange' { return 'CODING' }
        'CommandExecution' {
            if ([string]$event.item.command -match '(?i)(^|[\s/\\])(?:pytest|ctest|test)(?:\s|$)|\b(?:cargo|go|dotnet|npm|mvn|make)\s+test\b') {
                return 'TESTING'
            }
            return 'CODING'
        }
    }
    return $null
}

function Update-CodexSessionState {
    param([hashtable]$State, [string]$Signal)
    if (-not $Signal) { return }
    if ($Signal -eq 'THINKING') {
        $State.Active = $true
        $State.Display = 'THINKING'
    } elseif ($State.Active) {
        $State.Display = $Signal
        if ($Signal -in @('COMPLETED', 'ERROR', 'ABORTED')) { $State.Active = $false }
    }
}

function Read-CodexSessionAvailable {
    param([System.IO.FileStream]$Stream, [System.IO.MemoryStream]$Pending,
          [hashtable]$State, [hashtable]$ReaderState, [hashtable]$Activity)
    $buffer = [byte[]]::new(65536)
    while (($count = $Stream.Read($buffer, 0, $buffer.Length)) -gt 0) {
        $offset = 0
        while ($offset -lt $count) {
            $newline = [Array]::IndexOf($buffer, [byte]10, $offset, $count - $offset)
            $end = if ($newline -lt 0) { $count } else { $newline }
            if (-not $ReaderState.Skip) {
                if ($Pending.Length + $end - $offset -gt 4194304) {
                    $Pending.SetLength(0)
                    $ReaderState.Skip = $true
                } else {
                    $Pending.Write($buffer, $offset, $end - $offset)
                }
            }
            if ($newline -lt 0) { break }
            if (-not $ReaderState.Skip) {
                $line = [Text.Encoding]::UTF8.GetString($Pending.GetBuffer(), 0, [int]$Pending.Length)
                if ($null -ne $Activity) {
                    if ($line.Contains('"event_msg"') -and $line.Contains('"task_started"')) {
                        try {
                            $record = $line | ConvertFrom-Json -ErrorAction Stop
                            if ($record.type -eq 'event_msg' -and $record.payload.type -eq 'task_started' -and $record.timestamp) {
                                $ticks = ([DateTimeOffset]$record.timestamp).UtcDateTime.Ticks
                                if ($ticks -gt $Activity.LastStartTicks) { $Activity.LastStartTicks = $ticks }
                            }
                        } catch { }
                    }
                } else {
                    $signal = Get-CodexSessionSignal $line
                    Update-CodexSessionState $State $signal
                }
            }
            $Pending.SetLength(0)
            $Pending.Position = 0
            $ReaderState.Skip = $false
            $offset = $newline + 1
        }
    }
}

function Find-CodexSessionFile {
    param([string]$Id)
    if ($Id -notmatch '^[0-9a-fA-F]{8}-(?:[0-9a-fA-F]{4}-){3}[0-9a-fA-F]{12}$') {
        throw 'Provide a valid Codex thread UUID with -ThreadId or -SessionFile.'
    }
    $codexHome = if ($env:CODEX_HOME) { $env:CODEX_HOME } else { Join-Path $env:USERPROFILE '.codex' }
    $root = Join-Path $codexHome 'sessions'
    $namePattern = '-' + [regex]::Escape($Id) + '(?:_[0-9a-fA-F-]{36})?\.jsonl$'
    $files = @(Get-ChildItem -LiteralPath $root -Recurse -File -Filter "*-$Id*.jsonl" -ErrorAction Stop |
        Where-Object { $_.Name -match $namePattern } | Sort-Object Name -Descending)
    if ($files.Count -eq 0) { throw 'No session file found for the supplied thread.' }
    return $files[0].FullName
}

function Find-LatestCodexSessionFile {
    param([string]$Root, [hashtable]$IdentityCache)
    if (-not (Test-Path -LiteralPath $Root -PathType Container)) { return $null }
    # Prefer the latest task start. Other conversations can continue writing
    # tool output after a newer task starts.
    $files = @(Get-ChildItem -LiteralPath $Root -Recurse -File -Filter 'rollout-*.jsonl' -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '^rollout-\d{4}-\d{2}-\d{2}T\d{2}-\d{2}-\d{2}-[0-9a-fA-F-]{36}(?:_[0-9a-fA-F-]{36})?\.jsonl$' } |
        Sort-Object Name -Descending)
    $bestFile = $null
    $bestTicks = -1L
    foreach ($file in $files) {
        if (-not $IdentityCache.ContainsKey($file.FullName)) {
            $reader = $null
            try {
                $shared = [IO.File]::Open($file.FullName, [IO.FileMode]::Open, [IO.FileAccess]::Read,
                    ([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
                $reader = [IO.StreamReader]::new($shared, [Text.Encoding]::UTF8)
                $meta = $reader.ReadLine() | ConvertFrom-Json -ErrorAction Stop
                if ($meta.type -ne 'session_meta' -or -not $meta.payload.id) { continue }
                $isSubagent = [bool]$meta.payload.parent_thread_id -or
                    ($meta.payload.source -isnot [string] -and $null -ne $meta.payload.source.subagent)
                $IdentityCache[$file.FullName] = @{ IsSubagent = $isSubagent }
            } catch {
                # A newly created file may not have its metadata yet. Retry later.
                continue
            } finally {
                if ($null -ne $reader) { $reader.Dispose() }
            }
        }
        $entry = $IdentityCache[$file.FullName]
        if ($entry.IsSubagent) { continue }
        if (-not $entry.ContainsKey('Activity')) {
            $entry.Activity = @{ LastStartTicks = 0L }
            $entry.Offset = 0L
            $entry.Pending = [IO.MemoryStream]::new()
            $entry.ReaderState = @{ Skip = $false }
        }
        if ($file.Length -ne $entry.Offset) {
            $activityStream = $null
            try {
                $activityStream = [IO.File]::Open($file.FullName, [IO.FileMode]::Open, [IO.FileAccess]::Read,
                    ([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
                if ($activityStream.Length -lt $entry.Offset) {
                    $entry.Offset = 0L
                    $entry.Pending.SetLength(0)
                    $entry.Pending.Position = 0
                    $entry.ReaderState.Skip = $false
                    $entry.Activity.LastStartTicks = 0L
                }
                $activityStream.Position = $entry.Offset
                Read-CodexSessionAvailable $activityStream $entry.Pending $null $entry.ReaderState $entry.Activity
                $entry.Offset = $activityStream.Position
            } catch {
                # Retry from a clean position if the file changed during the read.
                $entry.Offset = 0L
                $entry.Pending.SetLength(0)
                $entry.Pending.Position = 0
                $entry.ReaderState.Skip = $false
                $entry.Activity.LastStartTicks = 0L
            } finally {
                if ($activityStream) { $activityStream.Dispose() }
            }
        }
        # Files are already ordered by creation time for ties or missing events.
        if ($entry.Activity.LastStartTicks -gt $bestTicks) {
            $bestTicks = $entry.Activity.LastStartTicks
            $bestFile = $file.FullName
        }
    }
    return $bestFile
}

if ($LibraryOnly) { return }
$ErrorActionPreference = 'Stop'
if (-not $HostExe) {
    $HostExe = Join-Path $PSScriptRoot '..\build-hidapi\codex_monitor.exe'
}
if (($FollowLatest -and ($ThreadId -or $SessionFile)) -or ($ThreadId -and $SessionFile)) {
    throw 'Use only one of -FollowLatest, -ThreadId, or -SessionFile.'
}
$follow = $FollowLatest -or (-not $ThreadId -and -not $SessionFile)
if ($ThreadId) { $SessionFile = Find-CodexSessionFile $ThreadId }
if (-not $NoDevice -and -not (Test-Path -LiteralPath $HostExe -PathType Leaf)) {
    throw 'Host executable not found. Build build-hidapi or supply -HostExe.'
}
$codexHome = if ($env:CODEX_HOME) { $env:CODEX_HOME } else { Join-Path $env:USERPROFILE '.codex' }
$root = Join-Path $codexHome 'sessions'
$identityCache = @{}
$stream = $null
$pending = $null
$currentFile = $null
$state = @{ Active = $false; Display = 'READY' }
$readerState = @{ Skip = $false }
try {
    $sent = ''
    $nextHeartbeat = [DateTime]::UtcNow
    $nextDiscovery = [DateTime]::MinValue
    $started = [DateTime]::UtcNow
    Write-Output 'Watching Codex session events. Press Ctrl+C to stop.'
    while ($true) {
        $now = [DateTime]::UtcNow
        if (-not $currentFile -or ($follow -and $now -ge $nextDiscovery)) {
            $candidate = if ($follow) { Find-LatestCodexSessionFile $root $identityCache } else { $SessionFile }
            $nextDiscovery = $now.AddSeconds(2)
            if ($candidate -and $candidate -ne $currentFile) {
                $newStream = $null
                $newPending = [IO.MemoryStream]::new()
                $newState = @{ Active = $false; Display = 'READY' }
                $newReaderState = @{ Skip = $false }
                try {
                    $newStream = [IO.File]::Open($candidate, [IO.FileMode]::Open, [IO.FileAccess]::Read,
                        ([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
                    # Reconstruct the current turn without replaying old notifications.
                    Read-CodexSessionAvailable $newStream $newPending $newState $newReaderState
                    if (-not $newState.Active) { $newState.Display = 'READY' }
                } catch {
                    if ($newStream) { $newStream.Dispose() }
                    $newPending.Dispose()
                    if (-not $follow) { throw }
                    $newStream = $null
                }
                if ($newStream) {
                    if ($stream) { $stream.Dispose() }
                    if ($pending) { $pending.Dispose() }
                    $stream = $newStream
                    $pending = $newPending
                    $state = $newState
                    $readerState = $newReaderState
                    $currentFile = $candidate
                    $sessionName = [IO.Path]::GetFileName($candidate)
                    Write-Output ("Selected Codex session: {0}" -f $sessionName)
                }
            }
        }
        if ($stream) { Read-CodexSessionAvailable $stream $pending $state $readerState }
        if ($stream -and $state.Display -ne $sent) {
            if ($NoDevice) { $sent = $state.Display }
            else {
                & $HostExe set-state $state.Display 2>$null | Out-Null
                if ($LASTEXITCODE -eq 0) { $sent = $state.Display }
            }
            if ($sent -eq $state.Display) { Write-Output ("State: {0}" -f $sent) }
        }
        if ($now -ge $nextHeartbeat) {
            if (-not $NoDevice -and $sent) {
                & $HostExe heartbeat 2>$null | Out-Null
                if ($LASTEXITCODE -ne 0) { $sent = ''; Write-Output 'HID disconnected; retrying.' }
            }
            $nextHeartbeat = $now.AddSeconds(1)
        }
        if ($DurationSeconds -gt 0 -and ($now - $started).TotalSeconds -ge $DurationSeconds) { break }
        Start-Sleep -Milliseconds 100
    }
} finally {
    if ($pending) { $pending.Dispose() }
    if ($stream) { $stream.Dispose() }
    foreach ($entry in $identityCache.Values) {
        if ($entry.ContainsKey('Pending')) { $entry.Pending.Dispose() }
    }
}

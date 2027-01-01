# SPDX-License-Identifier: MPL-2.0
param([Parameter(ValueFromRemainingArguments = $true)][string[]]$Command)

$ErrorActionPreference = 'Stop'
$lockPath = if ($env:BLOOD_LOCK_FILE) { $env:BLOOD_LOCK_FILE } else { '.blood.lock' }

while ($true) {
    try {
        $stream = [System.IO.File]::Open(
            $lockPath,
            [System.IO.FileMode]::OpenOrCreate,
            [System.IO.FileAccess]::ReadWrite,
            [System.IO.FileShare]::None
        )
        break
    } catch [System.IO.IOException] {
        Start-Sleep -Milliseconds 50
    }
}

try {
    if ($Command.Count -gt 1) {
        & $Command[0] @($Command[1..($Command.Count - 1)])
    } else {
        & $Command[0]
    }
    exit $LASTEXITCODE
} finally {
    $stream.Dispose()
}

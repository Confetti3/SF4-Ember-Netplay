function Assert-NightlyCleanHead([string]$SourceRoot, [string]$Revision = '', [string]$Subject = 'Nightly') {
    $dirty = @(Invoke-NightlyCommand git @('-C', $SourceRoot, 'status', '--porcelain', '--untracked-files=all') 'Could not check worktree cleanliness.')
    if ($dirty.Count) { throw "$Subject requires committed source and no untracked non-ignored files:`n$($dirty -join "`n")" }
    $head = (Invoke-NightlyCommand git @('-C', $SourceRoot, 'rev-parse', 'HEAD') 'Could not resolve HEAD.').Trim()
    if ($head -cnotmatch '^[0-9a-f]{40}$' -or ($Revision -and $head -cne $Revision)) { throw "Source commit changed during the $Subject run." }
    return $head
}

function Get-NightlySourceSnapshot([string]$SourceRoot) {
    $revision = Assert-NightlyCleanHead $SourceRoot
    $fingerprint = Get-SourceFingerprint $SourceRoot
    Assert-NightlyCleanHead $SourceRoot $revision | Out-Null
    return [pscustomobject]@{revision=$revision;fingerprint=$fingerprint}
}

function Assert-NightlySource([string]$SourceRoot, [object]$Snapshot) {
    Assert-NightlyCleanHead $SourceRoot $Snapshot.revision | Out-Null
    if ((Get-SourceFingerprint $SourceRoot) -cne $Snapshot.fingerprint) { throw 'Source fingerprint changed from the clean Nightly snapshot.' }
    Assert-NightlyCleanHead $SourceRoot $Snapshot.revision | Out-Null
}

# Compares a snapshot already taken in this run with the one a pending record was prepared from.
function Assert-NightlyPendingSource([object]$Pending, [object]$Snapshot) {
    if ($Snapshot.revision -cne $Pending.snapshot.revision) { throw 'Source commit changed from the pending Nightly snapshot.' }
    if ($Snapshot.fingerprint -cne $Pending.snapshot.fingerprint) { throw 'Source fingerprint changed from the clean Nightly snapshot.' }
}

function Assert-NightlyBuildSnapshot([string]$SourceRoot, [string]$BuildRoot, [string]$StageRoot,
                                    [object]$Snapshot, [string]$PackageDirectory, [switch]$SkipFingerprint,
                                    [string]$EmberService = '') {
    # The receipt check fingerprints the tree itself; tying the receipt to the snapshot
    # covers the content, so only HEAD is left to compare here. Returns the receipt.
    # -SkipFingerprint drops that fresh fingerprint and keeps every other check: the receipt must still
    # equal the snapshot, the packaged receipt too, the staged binaries must hash as recorded and HEAD
    # must be clean and unmoved. Assert-NightlySource fingerprints again before the pending record.
    $receipt = Assert-BuildReceipt $SourceRoot $BuildRoot $StageRoot -SkipFingerprint:$SkipFingerprint -EmberService $EmberService
    if ($receipt.sourceFingerprint -cne $Snapshot.fingerprint -or $receipt.baseRevision -cne $Snapshot.revision) {
        throw 'Build receipt does not match the clean Nightly snapshot.'
    }
    if ($PackageDirectory) {
        $packaged = Get-Content -LiteralPath (Join-Path $PackageDirectory 'build-provenance.json') -Raw | ConvertFrom-Json
        if ($packaged.sourceFingerprint -cne $Snapshot.fingerprint -or $packaged.baseRevision -cne $Snapshot.revision) {
            throw 'Packaged receipt does not match the clean Nightly snapshot.'
        }
    }
    Assert-NightlyCleanHead $SourceRoot $Snapshot.revision | Out-Null
    $receipt
}

function Get-NightlyArtifact([string]$Path) {
    [pscustomobject]@{path=[IO.Path]::GetFullPath($Path);name=(Split-Path $Path -Leaf);
        sha256=(Get-FileSha256 $Path)}
}

function Assert-NightlyArtifacts([object[]]$Artifacts) {
    foreach ($artifact in @($Artifacts | Where-Object { $_ })) {
        if ((Get-FileSha256 $artifact.path) -cne $artifact.sha256) {
            throw "Prepared artifact changed: $($artifact.path)"
        }
    }
}

# Hashes the bytes it returns, so nothing can change between the check and the use.
function Read-NightlyPinnedText([object]$Artifact) {
    $bytes = [IO.File]::ReadAllBytes($Artifact.path)
    if ([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant() -cne $Artifact.sha256) {
        throw "Prepared artifact changed: $($Artifact.path)"
    }
    return [Text.UTF8Encoding]::new($false, $true).GetString($bytes)
}

function Save-NightlyState([string]$Path, [object]$State) {
    $temporary = "$Path.$([Guid]::NewGuid().ToString('N')).tmp"
    try {
        [IO.File]::WriteAllText($temporary, ($State | ConvertTo-Json -Depth 10), [Text.UTF8Encoding]::new($false))
        [IO.File]::Move($temporary, $Path, $true)
    } finally { if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary } }
}

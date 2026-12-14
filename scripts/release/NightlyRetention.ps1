# Both recorded identities are checked on every read, before any deletion: a replaced
# release or a repointed tag stops the run with nothing deleted.
function Get-NightlyRetentionStep([object]$State, [object]$Target) {
    $release = $State.release
    if ($release -and ($release.id -ne $Target.releaseId -or $release.tag_name -cne $Target.tag -or $release.draft)) {
        throw 'Pending cleanup release identity changed.'
    }
    if ($State.tagSha -and $State.tagSha -cne $Target.tagObjectSha) { throw 'Pending cleanup tag identity changed.' }
    if ($release) { return 'delete-release' }
    if ($State.tagSha) { return 'delete-tag' }
    return 'done'
}

# Read, delete one thing, read back, until the target is confirmed absent.
function Remove-NightlyRetentionTarget([string]$Repository, [object]$Target) {
    if (!(Test-NightlyTag $Target.tag)) { throw 'Refusing to prune a non-Nightly tag.' }
    if ("$($Target.releaseId)" -notmatch '^[1-9][0-9]*$') { throw 'Invalid pending cleanup release ID.' }
    $previous = ''
    for ($pass = 0; $pass -lt 4; $pass++) {
        $step = Get-NightlyRetentionStep (Get-NightlyTagState $Repository $Target.tag) $Target
        if ($step -ceq 'done') { return }
        if ($step -ceq $previous) { throw "Nightly retention $step of $($Target.tag) could not be confirmed by reading it back." }
        if ($step -ceq 'delete-release') {
            # By the recorded ID, never by tag: a release that replaced it is not ours to delete.
            Invoke-NightlyCommand gh @('api', '--method', 'DELETE', "repos/$Repository/releases/$($Target.releaseId)") 'Could not prune Nightly release.' | Out-Null
        } else {
            Invoke-NightlyCommand gh @('api', '--method', 'DELETE', "repos/$Repository/git/refs/tags/$($Target.tag)") 'Could not prune Nightly tag.' | Out-Null
        }
        $previous = $step
    }
    throw "Nightly retention of $($Target.tag) did not settle."
}

# Works only from recorded identities and the remote state, never the local checkout.
# One run finishes one saved plan; releases that arrive meanwhile wait for the next run.
function Invoke-NightlyRetention([string]$Repository, [string]$CleanupPath) {
    Assert-NightlyRepository $Repository
    if (Test-Path -LiteralPath $CleanupPath) {
        # Replay only explicitly recorded targets, including tags whose release is gone.
        $cleanup = Get-Content -LiteralPath $CleanupPath -Raw | ConvertFrom-Json
        if ($cleanup.repository -cne $Repository) { throw 'Pending cleanup repository mismatch.' }
    } else {
        $targets = @(foreach ($item in @(Get-NightlyReleases $Repository | Select-Object -Skip 14)) {
            if (!(Test-NightlyTag $item.tagName)) { throw 'Refusing to prune a non-Nightly tag.' }
            $state = Get-NightlyTagState $Repository $item.tagName
            if (!$state.release -or $state.release.draft) { throw 'Retention candidate changed; retry with a fresh release list.' }
            [pscustomobject]@{tag=$item.tagName;releaseId=$state.release.id;tagObjectSha=$state.tagSha}
        })
        if (!$targets.Count) { return @() }
        # Save the entire narrow deletion intent before the first external deletion.
        $cleanup = [pscustomobject]@{repository=$Repository;targets=$targets}
        Save-NightlyState $CleanupPath $cleanup
    }
    $pruned = @()
    foreach ($target in @($cleanup.targets)) {
        Remove-NightlyRetentionTarget $Repository $target
        # Retired only once the read-back shows neither the release nor the tag.
        $cleanup.targets = @($cleanup.targets | Where-Object tag -CNE $target.tag)
        Save-NightlyState $CleanupPath $cleanup
        $pruned += $target.tag
    }
    Remove-Item -LiteralPath $CleanupPath
    return $pruned
}

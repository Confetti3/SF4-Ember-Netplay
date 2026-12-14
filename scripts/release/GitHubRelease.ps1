function Assert-NightlyRepository([string]$Repository) {
    if ($Repository -ine 'Confetti3/SF4-Ember-Netplay-Nightly') {
        throw 'Nightly operations are confined to Confetti3/SF4-Ember-Netplay-Nightly.'
    }
}

function Test-NightlyTag([string]$Tag) {
    return $Tag -cmatch '^v[0-9]{1,9}\.[0-9]{1,9}\.[0-9]{1,9}-nightly[0-9]{8}(\.[0-9]+)?$'
}

# The channel decides the repository; nothing else does. A channel's build-target.json entry
# and a pending record can only agree with this list, never widen it.
function Get-EmberReleaseRepository([string]$Channel) {
    switch -CaseSensitive ($Channel) {
        'stable' { return 'Confetti3/SF4-Ember-Netplay' }
        'nightly' { return 'Confetti3/SF4-Ember-Netplay-Nightly' }
        default { throw "Unknown release channel: $Channel" }
    }
}

function Get-EmberRepositoryChannel([string]$Repository) {
    foreach ($channel in @('stable', 'nightly')) {
        if ($Repository -ieq (Get-EmberReleaseRepository $channel)) { return $channel }
    }
    throw 'Release operations are confined to the Stable and Nightly repositories.'
}

function Get-EmberChannelName([string]$Channel) {
    if ($Channel -ceq 'nightly') { return 'Nightly' }
    return 'Stable'
}

# Product release tags: v1.4.1, or a pre-release such as v1.5.0-rc1 or v1.5.0-beta2.
function Test-StableTag([string]$Tag) {
    return $Tag -cmatch '^v[0-9]{1,9}\.[0-9]{1,9}\.[0-9]{1,9}(-(rc|beta)[0-9]+)?$'
}

function Test-EmberTag([string]$Repository, [string]$Tag) {
    if ((Get-EmberRepositoryChannel $Repository) -ceq 'nightly') { return Test-NightlyTag $Tag }
    return Test-StableTag $Tag
}


function Select-NightlyReleases([object[]]$Releases) {
    return $Releases | Where-Object { Test-NightlyTag $_.tagName } |
        # A cast, not Parse: ConvertFrom-Json hands a DateTime, and Parse would read
        # its text by the PC's culture, which swaps or refuses day and month where days come first.
        Sort-Object { [DateTimeOffset]$_.createdAt } -Descending
}

# One GraphQL read of the Nightly repository, classified as found, absent or error.
# Absence is decided from the response JSON, never from error text: GraphQL returns null
# fields for a missing tag or release, and a NOT_FOUND error on the repository field
# when the repository itself is missing. Authentication, network and any other
# failures stay errors, so they can never be mistaken for an empty history.
function Invoke-EmberQuery([string]$Repository, [string]$Query, [hashtable]$Variables = @{}) {
    Get-EmberRepositoryChannel $Repository | Out-Null
    $owner, $name = $Repository.Split('/')
    $arguments = @('api', 'graphql', '-f', "query=$Query", '-f', "owner=$owner", '-f', "name=$name")
    foreach ($key in @($Variables.Keys | Sort-Object)) { $arguments += @('-f', "$key=$($Variables[$key])") }
    $result = Invoke-NightlyNative gh $arguments
    $stdout = @($result.output | Where-Object { $_ -isnot [Management.Automation.ErrorRecord] } | ForEach-Object { "$_" }) -join "`n"
    $response = $null
    if ($stdout.Trim()) { try { $response = $stdout | ConvertFrom-Json } catch { $response = $null } }
    $status = 'error'
    if ($response -and $response.data) {
        $errors = @($response.errors | Where-Object { $_ })
        if ($result.exitCode -eq 0 -and !$errors.Count -and $null -ne $response.data.repository) { $status = 'found' }
        elseif ($null -eq $response.data.repository -and $errors.Count -and
                !@($errors | Where-Object { $_.type -cne 'NOT_FOUND' -or "$($_.path)" -cne 'repository' }).Count) { $status = 'absent' }
    }
    return [pscustomobject]@{status=$status;data=$response.data;
        detail="exit $($result.exitCode): $(($result.output | ForEach-Object { "$_" }) -join "`n")"}
}

function Invoke-NightlyQuery([string]$Repository, [string]$Query, [hashtable]$Variables = @{}) {
    Assert-NightlyRepository $Repository
    return Invoke-EmberQuery $Repository $Query $Variables
}

# A repository without a default-branch commit has no history to read and cannot take tags.
function Get-NightlyRepositoryState([string]$Repository) {
    $outcome = Invoke-NightlyQuery $Repository 'query($owner: String!, $name: String!) { repository(owner: $owner, name: $name) { defaultBranchRef { name } } }'
    if ($outcome.status -ceq 'found' -and !$outcome.data.repository.defaultBranchRef) {
        return [pscustomobject]@{status='absent';detail='The repository has no default-branch commit.'}
    }
    return $outcome
}

function Get-NightlyReleases([string]$Repository) {
    Assert-NightlyRepository $Repository
    $json = Invoke-NightlyCommand gh @('release', 'list', '--repo', $Repository,
        '--exclude-drafts', '--limit', '10000', '--json', 'tagName,createdAt') 'Could not list Nightly releases.'
    $releases = @($json | ConvertFrom-Json)
    if ($releases.Count -ge 10000) { throw 'Nightly release list was truncated; refusing to choose or prune from an incomplete list.' }
    Select-NightlyReleases $releases
}

# The release and tag behind one tag of the Stable or Nightly repository. GraphQL finds draft releases
# too (REST's by-tag endpoint only finds published ones), then full REST metadata is read by
# database ID, as gh does: https://github.com/cli/cli/blob/trunk/pkg/cmd/release/shared/fetch.go
function Get-EmberTagState([string]$Repository, [string]$Tag) {
    $name = Get-EmberChannelName (Get-EmberRepositoryChannel $Repository)
    if (!(Test-EmberTag $Repository $Tag)) { throw "Invalid $name tag." }
    $query = 'query($owner: String!, $name: String!, $tag: String!, $ref: String!) { repository(owner: $owner, name: $name) { release(tagName: $tag) { databaseId } ref(qualifiedName: $ref) { target { oid } } } }'
    $outcome = Invoke-EmberQuery $Repository $query @{tag=$Tag;ref="refs/tags/$Tag"}
    if ($outcome.status -cne 'found') { throw "Could not resolve $name release identity ($($outcome.status)): $($outcome.detail)" }
    $release = $null
    $id = $outcome.data.repository.release.databaseId
    if ($id) {
        if ("$id" -notmatch '^[1-9][0-9]*$') { throw "Invalid $name release database ID." }
        $release = Invoke-NightlyCommand gh @('api', "repos/$Repository/releases/$id") "Could not inspect $name release." | ConvertFrom-Json
    }
    return [pscustomobject]@{release=$release;tagSha=[string]$outcome.data.repository.ref.target.oid}
}

# Retention and every other Nightly-only caller stay confined to the Nightly repository.
function Get-NightlyTagState([string]$Repository, [string]$Tag) {
    if (!(Test-NightlyTag $Tag)) { throw 'Invalid Nightly tag.' }
    Assert-NightlyRepository $Repository
    return Get-EmberTagState $Repository $Tag
}

# What a prepared record means for its channel. The repository comes from the channel, never from
# the record: the record must agree with it. Records written before Stable used this machine have
# no channel and are Nightly. Stable's tag already exists on the remote (the draft is made with
# --verify-tag) and it becomes Latest only when it is published; Nightly's tag is created by the
# publication itself and is never Latest.
function Get-EmberReleasePlan([object]$Pending) {
    $channel = [string]$Pending.channel
    if (!$channel) { $channel = 'nightly' }
    $repository = Get-EmberReleaseRepository $channel
    if ([string]$Pending.repository -ine $repository) {
        throw "A $channel release can only be published to $repository."
    }
    $name = Get-EmberChannelName $channel
    if ($channel -ceq 'nightly') {
        return [pscustomobject]@{channel=$channel;name=$name;repository=$repository;prerelease=$true;latest=$false;
            tagMustExist=$false;title="SF4 Ember Netplay Nightly $($Pending.label)"}
    }
    if (!(Test-StableTag $Pending.tag)) { throw 'Invalid Stable tag.' }
    $prerelease = [bool]$Pending.prerelease
    if ($prerelease -ne ($Pending.tag -cmatch '-(rc|beta)[0-9]+$')) { throw 'The Stable tag and its pre-release flag disagree.' }
    return [pscustomobject]@{channel=$channel;name=$name;repository=$repository;prerelease=$prerelease;latest=!$prerelease;
        tagMustExist=$true;title="SF4 Ember Netplay $($Pending.tag)"}
}

# The notes exactly as hashed when the record was prepared, read once per publication.
function Read-NightlyNotes([object]$Pending) {
    return (Read-NightlyPinnedText $Pending.notes).TrimStart([char]0xFEFF).Replace("`r`n", "`n").TrimEnd()
}

function Assert-EmberReleaseIdentity([object]$Release, [object]$Pending, [string]$Notes, [switch]$AllowIncomplete) {
    $plan = Get-EmberReleasePlan $Pending
    if ($Release.tag_name -cne $Pending.tag -or [bool]$Release.prerelease -ne $plan.prerelease -or
        ([string]$Release.body).Replace("`r`n", "`n").TrimEnd() -cne $Notes) { throw "Existing release does not match the prepared $($plan.name) identity." }
    foreach ($asset in $Release.assets) {
        $expected = @($Pending.assets | Where-Object name -CEQ $asset.name)
        if ($expected.Count -ne 1) { throw "Unexpected remote asset: $($asset.name)" }
        if ($AllowIncomplete -and $Release.draft -and $asset.state -ceq 'starter' -and $asset.size -eq 0) { continue }
        if ($asset.digest -cne "sha256:$($expected[0].sha256)") {
            throw "Remote asset identity is missing or different: $($asset.name)"
        }
    }
}

# Decides the one remote step that moves the observed release towards the prepared one.
function Get-EmberNextStep([object]$State, [object]$Pending, [string]$Notes) {
    $plan = Get-EmberReleasePlan $Pending
    $release = $State.release
    if (!$release) {
        if ($plan.tagMustExist) {
            if (!$State.tagSha) { throw "The $($plan.name) release tag is not on the remote; push it before publishing." }
        } elseif ($State.tagSha) {
            # A tag without our release is a collision, never a recovery target.
            throw 'Prepared Nightly tag already exists without its release; refusing to reuse it.'
        }
        return [pscustomobject]@{action='create';target=$Pending.tag}
    }
    Assert-EmberReleaseIdentity $release $Pending $Notes -AllowIncomplete
    # GitHub can leave a zero-byte starter asset when an upload is interrupted.
    # Repair only that incomplete asset in our draft; never replace public bytes.
    foreach ($asset in @($release.assets)) {
        if ($release.draft -and $asset.state -ceq 'starter' -and $asset.size -eq 0) {
            if ("$($asset.id)" -notmatch '^[1-9][0-9]*$') { throw 'Invalid incomplete draft asset ID.' }
            return [pscustomobject]@{action='delete-asset';target="$($asset.id)"}
        }
    }
    foreach ($asset in $Pending.assets) {
        if (@($release.assets | Where-Object name -CEQ $asset.name).Count) { continue }
        if (!$release.draft) { throw "Published $($plan.name) has missing assets; refusing to change public artifacts." }
        return [pscustomobject]@{action='upload';target=$asset.path}
    }
    if (@($release.assets).Count -ne @($Pending.assets).Count) { throw "$($plan.name) draft asset set is incomplete." }
    if ($release.draft) { return [pscustomobject]@{action='publish';target=$Pending.tag} }
    return [pscustomobject]@{action='done';target=$Pending.tag}
}

# Draft, upload, verify every asset digest against the record, then publish: for either channel.
function Publish-EmberRelease([object]$Pending) {
    $plan = Get-EmberReleasePlan $Pending
    $name = $plan.name
    if ($Pending.phase -cne 'staged') { throw "$name publication requires verified staging first." }
    Assert-NightlyArtifacts @($Pending.assets)
    # The draft is created from, and compared with, this verified text; the file is not read again.
    $notes = Read-NightlyNotes $Pending
    $repository = $plan.repository
    $previous = $null
    # Read, take one step, read back. The read after a mutation is its verification:
    # a step that is still due right after it ran was not confirmed.
    for ($pass = 0; $pass -lt 2 * @($Pending.assets).Count + 4; $pass++) {
        $step = Get-EmberNextStep (Get-EmberTagState $repository $Pending.tag) $Pending $notes
        if ($step.action -ceq 'done') { return "https://github.com/$repository/releases/tag/$($Pending.tag)" }
        if ($previous -and $previous.action -ceq $step.action -and $previous.target -ceq $step.target) {
            throw "$name $($step.action) of $($step.target) could not be confirmed by reading the release back."
        }
        switch ($step.action) {
            'create' {
                $arguments = @('release', 'create', $Pending.tag, '--repo', $repository, '--draft')
                if ($plan.prerelease) { $arguments += '--prerelease' }
                if ($plan.tagMustExist) { $arguments += '--verify-tag' }
                $arguments += @('--title', $plan.title)
                if ($plan.channel -ceq 'nightly') {
                    $arguments += @('--notes', $notes)
                    Invoke-NightlyCommand gh $arguments "Could not create the $name draft." | Out-Null
                } else {
                    # Stable notes are long enough to approach the command-line limit, so the verified
                    # text goes through a private file written from it, not from the release-notes file.
                    $notesFile = [IO.Path]::Combine([IO.Path]::GetTempPath(), "release-notes-$([Guid]::NewGuid().ToString('N')).md")
                    try {
                        [IO.File]::WriteAllText($notesFile, $notes, [Text.UTF8Encoding]::new($false))
                        Invoke-NightlyCommand gh ($arguments + @('--notes-file', $notesFile)) "Could not create the $name draft." | Out-Null
                    } finally { if (Test-Path -LiteralPath $notesFile) { Remove-Item -LiteralPath $notesFile } }
                }
            }
            'delete-asset' {
                Invoke-NightlyCommand gh @('api', '--method', 'DELETE',
                    "repos/$repository/releases/assets/$($step.target)") "Could not remove incomplete $name draft upload." | Out-Null
            }
            'upload' {
                Invoke-NightlyCommand gh @('release', 'upload', $Pending.tag, $step.target, '--repo', $repository) "Could not upload $name draft asset." | Out-Null
            }
            'publish' {
                $arguments = @('release', 'edit', $Pending.tag, '--repo', $repository, '--draft=false')
                if ($plan.latest) { $arguments += '--latest' }
                Invoke-NightlyCommand gh $arguments "$name GitHub publication failed." | Out-Null
            }
        }
        $previous = $step
    }
    throw "$name publication did not settle; inspect the draft before retrying."
}

# Complete-NightlyPublication publishes through this wrapper, so it stays Nightly-only.
function Publish-NightlyRelease([object]$Pending) {
    Assert-NightlyRepository $Pending.repository
    if ([string]$Pending.channel -and [string]$Pending.channel -cne 'nightly') { throw 'Nightly publication cannot publish another channel.' }
    return Publish-EmberRelease $Pending
}

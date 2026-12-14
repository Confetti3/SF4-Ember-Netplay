# The manifest is immutable. The separate cursor is bound to its hash and never supplies paths or commands.
function Save-EmberHandoff([object]$Plan, [string]$SourceRoot, [string]$Directory, [switch]$UpdateBridge) {
    $manifest = Join-Path $Directory 'release.json'
    $entry = Join-Path $Directory 'deploy.ps1'
    if ((Test-Path -LiteralPath $manifest) -or (Test-Path -LiteralPath $entry)) { throw 'A prepared release cannot be replaced.' }
    if ($Plan.destinations.hostName -contains 'server1') {
        $config = (Get-Content -LiteralPath (Join-Path (Split-Path $SourceRoot -Parent) 'build-target.json') -Raw | ConvertFrom-Json).deployment
        if ($config.server1Admin -cnotmatch '^[a-zA-Z0-9_][a-zA-Z0-9._-]*@[a-zA-Z0-9._-]+$' -or
            $config.server1Setup -cnotmatch '^/home/[a-zA-Z0-9_-]+/ember-rooms-box/setup-server1\.sh$') {
            throw 'Configure deployment.server1Admin and deployment.server1Setup in the workspace build-target.json.'
        }
        $Plan | Add-Member -NotePropertyName server1 -NotePropertyValue $config
    }
    $services = Join-Path $Directory 'services'
    $receipt = Join-Path $Directory "sf4-ember-netplay-$($Plan.label)/build-provenance.json"
    $Plan | Add-Member -NotePropertyMembers @{
        receipt=(Get-NightlyArtifact $receipt)
        evidence=@(Get-ChildItem -File -LiteralPath $services | Where-Object { $_.Extension -eq '.json' -or $_.Name -eq 'DEPLOY_COMMIT' } | ForEach-Object { Get-NightlyArtifact $_.FullName })
    }
    if ($UpdateBridge) {
        $activation = Join-Path $services 'activate-bridge.sh'
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'activate-bridge.sh') -Destination $activation
        $Plan | Add-Member -NotePropertyMembers @{
            bridge=(Get-NightlyArtifact (Join-Path $services 'ember-bridge')); activation=(Get-NightlyArtifact $activation)
        }
    }
    Save-NightlyState $manifest $Plan
    $hash = Get-FileSha256 $manifest
    $script = (Join-Path $SourceRoot 'scripts/github-release.ps1').Replace("'","''")
    $launcher = @"
#Requires -Version 7
param([switch]`$Check, [ValidateSet('rooms','symbols','source','release','verify')][string]`$From)
`$ErrorActionPreference = 'Stop'
& '$script' -Directory `$PSScriptRoot -ManifestHash '$hash' @PSBoundParameters
"@
    [IO.File]::WriteAllText($entry, $launcher)
    Write-Host "Prepared $($Plan.tag). No deployment has run."
    Write-Host "pwsh -File `"$entry`""
}

function Get-EmberSourceState([object]$Plan, [string]$SourceRoot) {
    $repo = Get-EmberReleaseRepository stable
    $branch = if ($Plan.channel -ceq 'stable') { 'release' } else { 'nightly' }
    $revision = $Plan.snapshot.revision
    $url = "https://github.com/$repo.git"
    $branchRef = "refs/heads/$branch"
    $refs = @($branchRef)
    if ($branch -ceq 'release') { $refs += @("refs/tags/$($Plan.tag)","refs/tags/$($Plan.tag)^{}") }
    $remote = @{}
    foreach ($row in (Invoke-NightlyCommand git (@('-C',$SourceRoot,'ls-remote',$url) + $refs) 'Cannot inspect release source.')) {
        $oid,$ref = $row -split "`t"
        $remote[$ref] = $oid
    }
    $tip = $remote[$branchRef]
    if (!$tip) { throw "Source branch $branch not found." }
    $push = @()
    if ($tip -cne $revision) {
        Invoke-NightlyCommand git @('-C',$SourceRoot,'merge-base','--is-ancestor',$tip,$revision) 'Source would not fast-forward. Fetch and reconcile before deployment.' | Out-Null
        $push += "${revision}:$branchRef"
    }
    if ($branch -ceq 'release') {
        $ref = "refs/tags/$($Plan.tag)"
        $tag = $remote["$ref^{}"] ?? $remote[$ref]
        if ($tag -and $tag -cne $revision) { throw 'Remote tag points at another commit.' }
        $local = Invoke-NightlyNative git @('-C',$SourceRoot,'rev-parse','--verify','--quiet',"$ref^{commit}")
        if ($local.exitCode -notin 0,1 -or (!$local.exitCode -and $local.output[0] -cne $revision)) { throw 'Local tag moved.' }
        if (!$tag) {
            $from = if ($local.exitCode) { $revision } else { $ref }
            $push += "${from}:$ref"
        }
    }
    [pscustomobject]@{url=$url; refs=$push}
}

function Assert-EmberPlan([object]$Plan) {
    if ($Plan.symbols.sha256 -cnotmatch '^[0-9a-f]{64}$') { throw 'Pending work must include its symbol archive.' }
    if ($Plan.binaries.Count) {
        if (@($Plan.destinations | Where-Object { $_.hostName -ceq 'vps' -and $_.root -ceq 'ember-rooms' }).Count -ne 1) {
            throw 'Pending room-host work must include the mandatory VPS destination.'
        }
        if ($Plan.stagingScript.sha256 -cnotmatch '^[0-9a-f]{64}$') { throw 'Missing prepared staging script.' }
    }
    Assert-NightlyArtifacts (@($Plan.assets) + @($Plan.binaries) + @($Plan.notes,$Plan.symbols,$Plan.stagingScript,$Plan.receipt,$Plan.activation,$Plan.bridge) + @($Plan.evidence))
}

function Assert-EmberHandoff([object]$Plan, [string]$SourceRoot) {
    $policy = Get-EmberReleasePlan $Plan
    $target = Get-EmberBuildTarget $SourceRoot
    Assert-EmberChannel $target $policy.channel 'Deployment'
    if ($Plan.phase -cne 'prepared' -or $Plan.tag -cne "v$($Plan.label)" -or !(Test-EmberTag $policy.repository $Plan.tag)) { throw 'Not a prepared release.' }
    $branch = Invoke-NightlyCommand git @('-C',$SourceRoot,'branch','--show-current') 'Cannot check branch.'
    if ($branch -cne $target.branch) { throw 'Wrong deployment branch.' }
    Assert-NightlyPendingSource $Plan (Get-NightlySourceSnapshot $SourceRoot)
    $receipt = Get-Content -LiteralPath $Plan.receipt.path -Raw | ConvertFrom-Json
    $client = @($receipt.binaries | Where-Object path -ieq 'Sidecar.dll')
    if ($receipt.baseRevision -cne $Plan.snapshot.revision -or $receipt.sourceFingerprint -cne $Plan.snapshot.fingerprint -or
        !$receipt.testsPassed -or $receipt.selfTest -or $client.Count -ne 1 -or $client[0].sha256 -ine $Plan.buildId) { throw 'Package receipt does not match release.' }
    Invoke-NightlyCommand gh @('auth','status') 'GitHub sign-in required.' | Out-Null
    if ($Plan.server1) {
        Invoke-NightlyCommand ssh @('-o','BatchMode=yes',$Plan.server1.server1Admin,"test -f $($Plan.server1.server1Setup)") 'Room box admin unavailable.' | Out-Null
    }
    $source = Get-EmberSourceState $Plan $SourceRoot
    $state = Get-EmberTagState $policy.repository $Plan.tag
    if ($state.release) {
        Assert-EmberReleaseIdentity $state.release $Plan (Read-NightlyNotes $Plan) -AllowIncomplete
    } elseif (!$policy.tagMustExist -and $state.tagSha) { throw 'Nightly tag already exists without a release.' }
    Invoke-NightlyCommand ssh @('-o','BatchMode=yes','vps','true') 'VPS unavailable.' | Out-Null
    foreach ($destination in $Plan.destinations) {
        $setup = if ($destination.hostName -ceq 'vps') { 'setup.sh' } else { 'setup-server1.sh' }
        Invoke-NightlyCommand ssh @('-o','BatchMode=yes',$destination.hostName,"test -f ~/$($destination.root)/$setup") 'Room installer unavailable.' | Out-Null
    }
    $source
}

function Invoke-EmberDeployment([object]$Plan, [string]$SourceRoot, [string]$Directory, [string]$ManifestHash,
                                [string]$From, [switch]$Check) {
    $steps = 'rooms','symbols','source','release','verify','done'
    $cursor = Join-Path $Directory 'deployment.json'
    $next = 'rooms'
    if (Test-Path -LiteralPath $cursor) {
        $saved = Get-Content -LiteralPath $cursor -Raw | ConvertFrom-Json
        if ($saved.manifest -cne $ManifestHash -or $saved.next -cnotin $steps) { throw 'Invalid deployment checkpoint.' }
        $next = $saved.next
    }
    $From = $From.ToLowerInvariant()
    if ($From -and ($From -cnotin $steps -or [array]::IndexOf($steps,$From) -gt [array]::IndexOf($steps,$next))) { throw "Cannot skip unfinished step: $next" }
    if ($From) { $next = $From }
    Assert-EmberPlan $Plan
    $source = Assert-EmberHandoff $Plan $SourceRoot
    if ($next -ne 'rooms') { Assert-EmberServices $Plan }
    if ($next -in 'release','verify','done' -and $source.refs.Count) { throw 'Source is not published. Resume from source.' }
    Write-Host "$($Plan.channel) $($Plan.tag) at $($Plan.snapshot.revision); rooms: $($Plan.destinations.hostName -join ', '); update bridge: $([bool]$Plan.bridge); next: $next"
    if ($Check) { Write-Host 'Checks passed. No changes.'; return }
    if ($next -eq 'done') {
        $state = Get-EmberTagState $Plan.repository $Plan.tag
        if ((Get-EmberNextStep $state $Plan (Read-NightlyNotes $Plan)).action -cne 'done') { throw 'Published release differs.' }
        Write-Host 'Already deployed and verified.'
        return
    }
    if ((Read-Host 'Type yes to deploy') -cne 'yes') { Write-Host 'Cancelled.'; return }
    $verifiedNotes = Read-NightlyNotes $Plan
    for ($i=[array]::IndexOf($steps,$next); $i -lt $steps.Count-1; $i++) {
        Write-Host "== $($steps[$i])"
        switch ($steps[$i]) {
            rooms {
                foreach ($destination in $Plan.destinations) { Invoke-NightlyHostStage $destination $Plan.buildId $Plan.binaries $Plan.stagingScript }
                Install-EmberServices $Plan
                Assert-EmberServices $Plan
            }
            symbols { Publish-EmberSymbols $Plan.symbols (Get-EmberReleasePlan $Plan).channel $Plan.label (Get-EmberArchivedSymbolInstaller $Plan.symbols) }
            source {
                if ($source.refs.Count) {
                    Invoke-NightlyCommand git (@('-C',$SourceRoot,'push','--atomic',$source.url) + $source.refs) 'Source publication failed.' | Out-Host
                    if ((Get-EmberSourceState $Plan $SourceRoot).refs.Count) { throw 'Cannot confirm source publication.' }
                }
            }
            release {
                $Plan.phase = 'staged'
                if ((Get-EmberReleasePlan $Plan).channel -ceq 'nightly') { Publish-NightlyRelease $Plan | Out-Host }
                else { Publish-EmberRelease $Plan | Out-Host }
            }
            verify {
                Assert-EmberServices $Plan
                $state = Get-EmberTagState $Plan.repository $Plan.tag
                if ((Get-EmberNextStep $state $Plan $verifiedNotes).action -cne 'done') { throw 'Release verification failed.' }
                if ((Get-EmberReleasePlan $Plan).channel -ceq 'nightly') { Invoke-NightlyRetention $Plan.repository (Join-Path $Directory 'nightly-cleanup.json') | Out-Host }
            }
        }
        Save-NightlyState $cursor @{manifest=$ManifestHash;next=$steps[$i+1]}
    }
    Write-Host "Verified $($Plan.tag). No Discord post sent."
}

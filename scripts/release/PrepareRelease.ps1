function Get-NightlyLabel([string]$BaseLabel, [string[]]$ExistingTags, [string]$OutDirectory) {
    $label = $BaseLabel
    $suffix = 2
    while ($true) {
        $destination = Join-Path $OutDirectory "sf4-ember-netplay-$label"
        $localCollision = Test-Path -LiteralPath (Join-Path $OutDirectory $label)
        foreach ($extension in @('', '.zip', '.zip.sha256', '-setup.exe', '-setup.exe.sha256', '-symbols.zip')) {
            if (Test-Path -LiteralPath "$destination$extension") { $localCollision = $true; break }
        }
        if ($ExistingTags -notcontains "v$label" -and !$localCollision) { return $label }
        $label = "$BaseLabel.$suffix"
        $suffix++
    }
}

function New-EmberArtifacts([hashtable]$Operations, [string]$Directory, [string]$Label, [string]$Revision, [object]$UpgradeBase) {
    $package = & $Operations.Package $Directory $Label
    if ($package.gitRev -cne $Revision) { throw 'Packaged source revision changed.' }
    $assets = @($package.zipPath, "$($package.zipPath).sha256")
    if ($UpgradeBase) {
        $upgrade = & $Operations.Upgrade $UpgradeBase.version $Label $UpgradeBase.path $package.zipPath $Directory
        $assets += @($upgrade, "$upgrade.sha256")
    }
    $installer = & $Operations.Installer $package.folderPath $Label $Directory
    $assets += @($installer, "$installer.sha256")
    [pscustomobject]@{package=$package; paths=$assets}
}

# Resolve labels and package once. No remote writes, including on retries.
function New-NightlyRelease([string]$CheckoutRoot, [string]$OutDirectory, [hashtable]$Operations,
                            [switch]$WhatIf, [switch]$Local, [switch]$Force, [switch]$SkipRoomHosts) {
    $nightlyTarget = & $Operations.Target $CheckoutRoot
    if ($nightlyTarget.channel -ne 'nightly') {
        throw 'Not the Nightly checkout: build-target.json channels.nightly must be the designated target, and this script must run from it.'
    }
    $nightlyBranch = [string]$nightlyTarget.branch
    if ($nightlyBranch -ne 'nightly') { throw 'channels.nightly.branch must be nightly.' }
    $releaseRepository = [string]$nightlyTarget.githubRepo
    # Keep every publication and deletion confined to the assets-only repository.
    if ($releaseRepository -ine 'Confetti3/SF4-Ember-Netplay-Nightly') { throw 'channels.nightly.githubRepo must be Confetti3/SF4-Ember-Netplay-Nightly; refusing to touch another repository.' }
    # Nightly players use the bridge the channel names (the staging bridge), never production by omission: a
    # build-target.json without it stops here, before git, gh or a build step.
    $emberService = [string]$nightlyTarget.emberService
    if (!$emberService) { throw 'channels.nightly.emberService must name the Ember service Nightly builds use, such as https://bridge-staging.embernetplay.link.' }
    $branch = Invoke-NightlyCommand git @('-C', $CheckoutRoot, 'branch', '--show-current') 'Could not read the current branch.'
    if ($branch -ne $nightlyBranch) { throw "Checkout must be on $nightlyBranch, currently: $branch" }
    if (& $Operations.GameRunning) {
        Write-Host 'Skipped: SSFIV.exe is running; close the game before packaging.'
        return
    }
    Assert-NightlyCleanHead $CheckoutRoot | Out-Null
    if ($Local) {
        Write-Host 'Local: using checkout HEAD as-is; no fetch or fast-forward.'
    } else {
        Invoke-NightlyCommand git @('-C', $CheckoutRoot, 'fetch', 'origin', $nightlyBranch) 'Fetching the Nightly branch failed.' | Out-Host
        Invoke-NightlyCommand git @('-C', $CheckoutRoot, 'merge', '--ff-only', "origin/$nightlyBranch") 'Nightly cannot fast-forward; resolve the divergence by hand.' | Out-Host
    }
    # Capture only after synchronization, and check cleanliness around hashing.
    $snapshot = Get-NightlySourceSnapshot $CheckoutRoot
    $sourceRevision = $snapshot.revision
    Write-Host "Nightly source: $sourceRevision"

    # Only a dry run may continue without the repository; it then has no remote
    # history or tags. Authentication and network failures are errors either way.
    $repositoryState = Get-NightlyRepositoryState $releaseRepository
    $repositoryFound = $repositoryState.status -ceq 'found'
    if ($repositoryState.status -ceq 'error') { throw "Could not inspect Nightly repository $releaseRepository. $($repositoryState.detail)" }
    if (!$repositoryFound) {
        if (!$WhatIf) { throw "Nightly repository $releaseRepository must exist with an initial default-branch commit. $($repositoryState.detail)" }
        Write-Host "WhatIf: $releaseRepository is unavailable; continuing without remote history/tags."
    }
    $previousSource = ''
    $publishedReleases = if ($repositoryFound) { @(Get-NightlyReleases $releaseRepository) } else { @() }
    if ($publishedReleases.Count) {
        $previousRelease = $publishedReleases[0]
        $bodyJson = Invoke-NightlyCommand gh @('release', 'view', $previousRelease.tagName, '--repo', $releaseRepository, '--json', 'body') 'Could not read the previous Nightly release.'
        $body = ($bodyJson | ConvertFrom-Json).body
        $sourceLines = [regex]::Matches($body, '(?m)^Source: ([0-9a-fA-F]{40})\r?$')
        if ($sourceLines.Count -ne 1) { throw "Previous Nightly $($previousRelease.tagName) must have one Source: <full sha> line." }
        $previousSource = $sourceLines[0].Groups[1].Value.ToLowerInvariant()
        if ($previousSource -eq $sourceRevision -and !$Force) {
            Write-Host "Skipped build: nothing new since $($previousRelease.tagName) ($sourceRevision)."
            return
        }
    } else { Write-Host 'No previous Nightly release; collecting notes since origin/release.' }

    $nightlyVersion = Get-EmberCMakeVersion @(Get-Content -LiteralPath (Join-Path $CheckoutRoot 'CMakeLists.txt'))
    $baseLabel = "$($nightlyVersion.text)-nightly$((& $Operations.Now).ToUniversalTime().ToString('yyyyMMdd', [cultureinfo]::InvariantCulture))"
    # Include tags without releases as well.
    $existingTags = @()
    if ($repositoryFound) {
        $tagRefs = Invoke-NightlyCommand gh @('api', "repos/$releaseRepository/git/matching-refs/tags/v$baseLabel", '--paginate', '--jq', '.[].ref') 'Could not check existing Nightly tags.'
        $existingTags = @($tagRefs | ForEach-Object { "$_" -replace '^refs/tags/', '' })
    }
    $existingTags += @($publishedReleases | ForEach-Object tagName)
    # Dry runs and failed publication can leave outputs without a remote tag.
    # Select a free label before building; preserve every existing local output.
    $nightlyLabel = Get-NightlyLabel $baseLabel $existingTags $OutDirectory
    # ParseVersion: three numbers (1..9 digits), word nightly, eight-digit
    # prerelease number, optional .N remainder; see github_release_validation.cxx.
    if ($nightlyLabel -cnotmatch '^[0-9]{1,9}\.[0-9]{1,9}\.[0-9]{1,9}-nightly[0-9]{8}(\.[0-9]+)?$') { throw "Invalid Nightly version: $nightlyLabel" }
    $nightlyTag = "v$nightlyLabel"
    $OutDirectory = & $Operations.Output $OutDirectory $nightlyLabel
    $notesPath = Join-Path $OutDirectory "nightly-$nightlyLabel.md"
    $baseline = $previousSource
    $releaseFetched = $false
    if (!$baseline) {
        $baseline = 'origin/release'
        if ($Local) {
            Invoke-NightlyCommand git @('-C', $CheckoutRoot, 'cat-file', '-e', "$baseline^{commit}") 'Local mode requires an existing origin/release ref for the initial changelog baseline; fetch it before running with -Local.' | Out-Null
        } else {
            Invoke-NightlyCommand git @('-C', $CheckoutRoot, 'fetch', 'origin', 'release') 'Could not fetch the initial Stable changelog baseline.' | Out-Host
            $releaseFetched = $true
        }
    } else {
        Invoke-NightlyCommand git @('-C', $CheckoutRoot, 'cat-file', '-e', "$baseline^{commit}") 'Previous Nightly Source commit is unavailable locally; restore its history before publishing.' | Out-Null
    }
    # The ahead-of-Stable rule reads Stable's current version, so a stale origin/release must not be used.
    # -Local does not fetch; it fails closed when the ref or its CMakeLists.txt is missing.
    if (!$Local -and !$releaseFetched) {
        Invoke-NightlyCommand git @('-C', $CheckoutRoot, 'fetch', 'origin', 'release') 'Could not fetch the Stable release branch for the Nightly version check.' | Out-Host
    }
    $stableLines = @(Invoke-NightlyCommand git @('-C', $CheckoutRoot, 'show', 'origin/release:CMakeLists.txt') 'Could not read origin/release:CMakeLists.txt for the Nightly version check; fetch origin release first.')
    Assert-NightlyAhead $nightlyVersion (Get-EmberCMakeVersion ($stableLines | ForEach-Object { "$_" }))
    $commitRange = "$baseline..$sourceRevision"
    $subjects = @(Invoke-NightlyCommand git @('-C', $CheckoutRoot, 'log', '--first-parent', '--max-count=60', '--format=%s', $commitRange) 'Could not collect Nightly commit subjects.')
    $commitCount = [int](Invoke-NightlyCommand git @('-C', $CheckoutRoot, 'rev-list', '--first-parent', '--count', $commitRange) 'Could not count Nightly commits.')
    & $Operations.Build $sourceRevision $emberService $OutDirectory $SkipRoomHosts | Out-Host
    $buildDirectory = Join-Path $CheckoutRoot $nightlyTarget.buildDirectory
    $stageDirectory = Join-Path $CheckoutRoot $nightlyTarget.installDirectory
    $receipt = Assert-NightlyBuildSnapshot $CheckoutRoot $buildDirectory $stageDirectory $snapshot -EmberService $emberService
    # A publication carries its symbols: a build without them stops here, before anything is packaged.
    Assert-ReceiptSymbols $receipt | Out-Null
    $artifacts = New-EmberArtifacts $Operations $OutDirectory $nightlyLabel $sourceRevision
    $package = $artifacts.package
    $releaseAssets = $artifacts.paths
    # Packaging fingerprinted the tree seconds ago and Assert-NightlySource does again before the pending record.
    Assert-NightlyBuildSnapshot $CheckoutRoot $buildDirectory $stageDirectory $snapshot $package.folderPath -SkipFingerprint -EmberService $emberService | Out-Null
    $symbolArchive = Save-EmberSymbolArchive $CheckoutRoot $receipt 'nightly' $nightlyLabel $OutDirectory
    # GetHash reads every on-disk byte through BCrypt SHA256, formatting each
    # digest byte with %02hhx: 64 lowercase hex characters, no prefix or separators.
    $publicBuildId = Get-FileSha256 (Join-Path $stageDirectory 'Sidecar.dll')
    $packagedBuildId = Get-FileSha256 (Join-Path $package.folderPath 'Sidecar.dll')
    if ($publicBuildId -ne $packagedBuildId) { throw 'Staged and packaged Sidecar.dll build ids differ.' }
    if ($publicBuildId -cnotmatch '^[0-9a-f]{64}$') { throw 'Expected a SHA-256 public rooms build id.' }
    Write-Host "Public rooms build: $publicBuildId"
    $notes = @("SF4 Ember Netplay Nightly $nightlyLabel", '', "Source: $sourceRevision", '',
        'Nightly build from the nightly branch. Daily test builds may break; rooms only with other Nightly players.', '',
        "Public rooms build: $publicBuildId", '')
    if ($receipt.testsPassedOnRerun) { $notes += @("Passed only when run once more: $($receipt.testsPassedOnRerun -join ', ')", '') }
    $notes += @($subjects | ForEach-Object { "- $_" })
    if ($commitCount -gt 60) { $notes += "- and $($commitCount - 60) more" }
    if (!$commitCount) { $notes += '- No commits since the changelog baseline.' }
    Set-Content -LiteralPath $notesPath -Encoding utf8 -Value $notes


    # Preparation is complete. This is the one source check before the pending record;
    # from here on only the hashed files recorded in it are used.
    Assert-NightlySource $CheckoutRoot $snapshot
    $releaseUrl = "https://github.com/$releaseRepository/releases/tag/$nightlyTag"
    if (!$WhatIf) {
        $pending = [pscustomobject]@{
            repository=$releaseRepository;channel='nightly';tag=$nightlyTag;label=$nightlyLabel;phase='prepared'
            snapshot=$snapshot;buildId=$publicBuildId
            assets=@($releaseAssets | ForEach-Object { Get-NightlyArtifact $_ })
            notes=(Get-NightlyArtifact $notesPath)
            symbols=$symbolArchive
        }
        if (!$SkipRoomHosts) { Add-EmberServices $pending $CheckoutRoot $OutDirectory }
        else { $pending | Add-Member -NotePropertyMembers @{binaries=@();destinations=@()} }
        return $pending
    } else { Write-Host 'WhatIf: no staging, publication, pruning or pending record; the release URL below is planned.' }

    Write-Host "Nightly label: $nightlyLabel"
    Write-Host "Tag: $nightlyTag"
    Write-Host "Release URL: $releaseUrl"
    Write-Host "Public rooms build: $publicBuildId"
    Write-Host "Notes: $notesPath"
    Write-Host "Symbols (kept locally): $($symbolArchive.path)"
    foreach ($asset in $releaseAssets) {
        Write-Host "Asset: $asset  SHA-256: $(Get-FileSha256 $asset)"
    }
}

function New-StableRelease([string]$SourceRoot, [string]$Tag, [string]$OutDirectory, [string]$NotesFile,
                           [string]$PreviousVersion, [hashtable]$Operations) {
    $target = & $Operations.Target $SourceRoot
    # Before any git or gh call: a Nightly checkout carries a build that trusts the staging bridge.
    Assert-EmberChannel $target 'stable' 'Stable publication'
    $repository = Get-EmberReleaseRepository 'stable'
    if ($target.githubRepo -and [string]$target.githubRepo -ine $repository) {
        throw "build-target.json names $($target.githubRepo); Stable publishes only to $repository."
    }
    # The first git call, before any gh call or build step: a checkout that reads as stable only
    # because it fell back to its own build-target.json is still refused off the release branch.
    $branch = Invoke-NightlyCommand git @('-C', $SourceRoot, 'branch', '--show-current') 'Could not read the current branch.'
    Assert-EmberStableBranch $branch 'Stable publication'
    # A pre-release (v1.1.0-rc1, v1.1.0-beta2) reaches only players on the
    # pre-release update channel and never becomes the latest release.
    if ($Tag -notmatch '^v([0-9]+\.[0-9]+\.[0-9]+)(-(?:rc|beta)[0-9]+)?$') { throw 'Use a full product release tag, such as v0.8.0 or v0.8.0-rc1.' }
    $productVersion = $Matches[1]
    $prerelease = [bool]$Matches[2]
    $version = $productVersion + $Matches[2]
    if (![IO.Path]::IsPathRooted($OutDirectory)) { $OutDirectory = Join-Path $SourceRoot $OutDirectory }
    $revision = Assert-NightlyCleanHead $SourceRoot '' 'Stable publication'
    $tagRevision = Invoke-NightlyNative git @('-C', $SourceRoot, 'rev-parse', '--verify', '--quiet', "refs/tags/$Tag^{commit}")
    if ($tagRevision.exitCode -notin 0,1 -or (!$tagRevision.exitCode -and "$($tagRevision.output)".Trim() -cne $revision)) {
        throw 'The release tag must point at the current source commit.'
    }
    $cmakeVersion = Get-EmberCMakeVersion @(Get-Content -LiteralPath (Join-Path $SourceRoot 'CMakeLists.txt'))
    if ($cmakeVersion.text -cne $productVersion) { throw 'Tag and CMake product version differ.' }
    if (!$NotesFile) { $NotesFile = "docs/release-notes/RELEASE_NOTES_$Tag.md" }
    if (![IO.Path]::IsPathRooted($NotesFile)) { $NotesFile = Join-Path $SourceRoot $NotesFile }
    if (!(Test-Path -LiteralPath $NotesFile)) { throw "Missing release notes: $NotesFile" }
    $state = Get-EmberTagState $repository $Tag
    if ($state.release) { throw 'The release already exists; refusing to replace published assets.' }
    $upgradeBase = if (!$prerelease) { Get-EmberUpgradeBase $repository $OutDirectory $version $PreviousVersion }
    & $Operations.Build $revision '' $OutDirectory $false | Out-Host
    $receipt = Assert-BuildReceipt $SourceRoot (Join-Path $SourceRoot $target.buildDirectory) (Join-Path $SourceRoot $target.installDirectory) -SkipFingerprint
    Assert-ReceiptSymbols $receipt | Out-Null
    $artifacts = New-EmberArtifacts $Operations $OutDirectory $version $revision $upgradeBase
    $package = $artifacts.package
    if ($receipt.sourceFingerprint -cne $package.sourceFingerprint) { throw 'The build receipt changed while packaging.' }
    Assert-NightlyCleanHead $SourceRoot $revision 'Stable publication' | Out-Null
    $pinnedNotes = Join-Path $OutDirectory 'release-body.md'
    if ([IO.Path]::GetFullPath($NotesFile) -ne $pinnedNotes) { Copy-Item -LiteralPath $NotesFile -Destination $pinnedNotes }
    $pending = [pscustomobject]@{
        channel='stable';repository=$repository;tag=$Tag;label=$version;phase='prepared';prerelease=$prerelease
        snapshot=[pscustomobject]@{revision=$revision;fingerprint=[string]$package.sourceFingerprint}
        assets=@($artifacts.paths | ForEach-Object { Get-NightlyArtifact $_ })
        notes=(Get-NightlyArtifact $pinnedNotes)
        buildId=(Get-FileSha256 (Join-Path $package.folderPath 'Sidecar.dll'))
        symbols=(Save-EmberSymbolArchive $SourceRoot $receipt 'stable' $version $OutDirectory)
    }
    Add-EmberServices $pending $SourceRoot $OutDirectory
    return $pending
}

function Get-EmberUpgradeBase([string]$Repository, [string]$Directory, [string]$Version, [string]$PreviousVersion) {
    if (!$PreviousVersion) {
        $latest = (Invoke-NightlyCommand gh @('release','view','--repo',$Repository,'--json','tagName') 'Could not resolve the previous published version.' | ConvertFrom-Json).tagName
        if ($latest -cnotmatch '^v([0-9]+\.[0-9]+\.[0-9]+)$') { throw 'Could not resolve the previous published version.' }
        $PreviousVersion = $Matches[1]
    }
    if ($PreviousVersion -notmatch '^[0-9]+\.[0-9]+\.[0-9]+$' -or [version]$PreviousVersion -ge [version]$Version) { throw 'Invalid previous release version.' }
    $name = "sf4-ember-netplay-$PreviousVersion.zip"
    $baseZip = Join-Path $Directory $name
    if (!(Test-Path -LiteralPath $baseZip) -and !(Test-Path -LiteralPath "$baseZip.sha256")) {
        Invoke-NightlyCommand gh @('release','download',"v$PreviousVersion",'--repo',$Repository,'--dir',$Directory,
            '--pattern',$name,'--pattern',"$name.sha256") 'Could not download the previous upgrade base.' | Out-Host
    }
    if (!(Test-Path -LiteralPath $baseZip -PathType Leaf) -or !(Test-Path -LiteralPath "$baseZip.sha256" -PathType Leaf)) {
        throw "Keep the verified previous full package and checksum in ${Directory}: $name"
    }
    $assets = (Invoke-NightlyCommand gh @('release','view',"v$PreviousVersion",'--repo',$Repository,'--json','assets') 'Could not read the previous release assets.' | ConvertFrom-Json).assets
    $published = $assets | Where-Object name -CEQ $name | Select-Object -First 1
    if ($published.digest -ine "sha256:$(Get-FileSha256 $baseZip)") { throw 'Local previous package does not match the published release asset.' }
    [pscustomobject]@{version=$PreviousVersion;path=$baseZip}
}

function New-ReleaseDirectory([string]$Root, [string]$Label) {
    $path = Join-Path $Root $Label
    if (Test-Path -LiteralPath $path) { throw "Release directory exists: $path. Use its deploy.ps1 or choose a fresh -OutDir." }
    (New-Item -ItemType Directory -Path $path).FullName
}

function Invoke-EmberPreparation {
    param([string]$SourceRoot, [string]$OutDir, [string]$BuildHost, [string]$RemoteSource,
          [string]$Tag, [string]$NotesFile, [string]$PreviousVersion, [switch]$Nightly,
          [switch]$WhatIf, [switch]$Local, [switch]$Force, [switch]$SkipRoomHosts,
          [switch]$Network, [switch]$Quality, [switch]$UpdateBridge)
    if ($SkipRoomHosts -and $UpdateBridge) { throw 'A bridge update requires the service kit.' }
    if (!$RemoteSource) { $RemoteSource = "/mnt/games/sf4-publish/$(Split-Path $SourceRoot -Leaf)" }
    $operations = @{
        Target = { param($Root) Get-EmberBuildTarget $Root }
        Now = { [DateTime]::UtcNow }
        GameRunning = { [bool](Get-Process SSFIV -ErrorAction SilentlyContinue) }
        Output = { param($Root,$Label) New-ReleaseDirectory $Root $Label }
        Build = {
            param($Revision,$Service,$Directory,$SkipHosts)
            if ($Service -cne (Get-EmberBuildTarget $SourceRoot).emberService) { throw 'Channel service changed.' }
            Invoke-EmberBuildHost $SourceRoot $BuildHost $RemoteSource $Revision $Directory -SkipRoomHosts:$SkipHosts -Network:$Network -Quality:$Quality
        }
        Package = { param($Directory,$Label) New-EmberPackage -OutDir $Directory -VersionLabel $Label }
        Installer = {
            param($Folder,$Label,$Directory)
            (New-EmberInstaller -PackageDir $Folder -VersionLabel $Label -OutDir $Directory).installerPath
        }
        Upgrade = {
            param($From,$To,$Base,$Zip,$Directory)
            (New-EmberUpgradePackage -FromVersion $From -ToVersion $To -BaseZip $Base -TargetZip $Zip -OutDir $Directory).zipPath
        }
    }
    $root = (New-Item -ItemType Directory -Path $OutDir -Force).FullName
    $lock = [IO.File]::Open((Join-Path $root 'prepare.lock'), 'OpenOrCreate', 'ReadWrite', 'None')
    try {
        Push-Location $SourceRoot
        try {
            if ($Nightly) {
                $plan = New-NightlyRelease $SourceRoot $root $operations -Local:$Local -Force:$Force -WhatIf:$WhatIf -SkipRoomHosts:$SkipRoomHosts
            } else {
                if (& $operations.GameRunning) { throw 'Close the game before preparing a release.' }
                $directory = New-ReleaseDirectory $root $Tag.Substring(1)
                $plan = New-StableRelease $SourceRoot $Tag $directory $NotesFile $PreviousVersion $operations
            }
            if ($plan) {
                $directory = Split-Path $plan.notes.path -Parent
                Save-EmberHandoff $plan $SourceRoot $directory -UpdateBridge:$UpdateBridge
            }
        } finally { Pop-Location }
    } finally { $lock.Dispose() }
}

function Add-EmberServices([object]$Plan, [string]$SourceRoot, [string]$Directory) {
    $folder = Join-Path $Directory 'services'
    $pair = foreach ($name in 'sf4e-room-host','sf4-net') { Get-NightlyArtifact (Join-Path $folder $name) }
    $scriptPath = Join-Path $folder 'stage-nightly-room-hosts.sh'
    $text = (Get-Content -LiteralPath (Join-Path $SourceRoot 'scripts/stage-nightly-room-hosts.sh') -Raw).Replace("`r",'')
    [IO.File]::WriteAllText($scriptPath, $text)
    $Plan | Add-Member -NotePropertyMembers @{
        binaries=$pair; stagingScript=(Get-NightlyArtifact $scriptPath)
        destinations=@(Get-NightlyRoomDestinations)
    }
}

# sudo needs the terminal; never capture the password prompt in an output pipeline.
function Invoke-EmberInstall([string]$Server, [string]$Command) {
    & ssh -t $Server $Command
    if ($LASTEXITCODE) { throw "Service installation failed on $Server." }
}

function Install-EmberServices([object]$Plan) {
    if ($Plan.bridge) {
        $stage = "sf4-release-$($Plan.snapshot.revision)"
        Invoke-NightlyCommand ssh @('vps',"mkdir -p $stage") 'Cannot create bridge staging folder.' | Out-Host
        Invoke-NightlyCommand scp @('-q',$Plan.bridge.path,$Plan.activation.path,"vps:$stage/") 'Bridge transfer failed.' | Out-Host
        $verify = "echo '$($Plan.activation.sha256)  $stage/activate-bridge.sh' | sha256sum -c --quiet"
        Invoke-EmberInstall vps "$verify && sudo bash $stage/activate-bridge.sh $($Plan.channel) $($Plan.bridge.sha256)"
    }
    foreach ($destination in $Plan.destinations) {
        if ($destination.hostName -ceq 'vps') { Invoke-EmberInstall vps 'sudo bash ~/ember-rooms/setup.sh' }
        else { Invoke-EmberInstall $Plan.server1.server1Admin "sudo bash $($Plan.server1.server1Setup)" }
    }
}

function Assert-EmberServices([object]$Plan) {
    foreach ($destination in $Plan.destinations) {
        $lib = if ($destination.hostName -ceq 'vps') { '/usr/local/lib/ember-rooms' } else { '/srv/ember-rooms-box/lib' }
        $checks = foreach ($binary in $Plan.binaries) { "$($binary.sha256)  $lib/builds/$($Plan.buildId)/$($binary.name)" }
        Invoke-NightlyCommand ssh @('-o','BatchMode=yes',$destination.hostName,'sha256sum -c --quiet -') 'Installed room host pair differs.' (($checks -join "`n")+"`n") | Out-Host
    }
    if ($Plan.bridge) {
        $name = if ($Plan.channel -ceq 'stable') { 'ember-bridge' } else { 'ember-bridge-staging' }
        Invoke-NightlyCommand ssh @('vps',"systemctl is-active --quiet $name && sha256sum -c --quiet -") 'Installed bridge differs.' "$($Plan.bridge.sha256)  /usr/local/lib/$name/ember-bridge`n" | Out-Host
    }
    $url = if ($Plan.channel -ceq 'stable') { 'https://bridge.embernetplay.link' } else { 'https://bridge-staging.embernetplay.link' }
    foreach ($endpoint in 'capabilities','rooms/public?game=usf4') {
        Invoke-RestMethod "$url/v1/$endpoint" -TimeoutSec 20 -MaximumRedirection 0 | Out-Null
    }
}

# Each destination gets its upload token here, so it is persisted with the pending
# record before any remote operation and owns one exact temporary directory for the
# lifetime of that record.
function Get-NightlyRoomDestinations {
    [pscustomobject]@{hostName='vps';root='ember-rooms';uploadToken=[Guid]::NewGuid().ToString('N')}
    try {
        Invoke-NightlyCommand ssh @('-o', 'BatchMode=yes', 'server1', 'true') 'server1 SSH is unavailable.' | Out-Null
        [pscustomobject]@{hostName='server1';root='ember-rooms-box';uploadToken=[Guid]::NewGuid().ToString('N')}
    } catch { Write-Host 'Skipped server1 staging: BatchMode SSH is unavailable.' }
}

function Invoke-NightlyHostStage([object]$Destination, [string]$BuildId, [object[]]$Binaries, [object]$StagingScript) {
    if (($Destination.hostName -ceq 'vps' -and $Destination.root -ceq 'ember-rooms') -or
        ($Destination.hostName -ceq 'server1' -and $Destination.root -ceq 'ember-rooms-box')) { }
    else { throw 'Unexpected Nightly room-host destination.' }
    if ($BuildId -cnotmatch '^[0-9a-f]{64}$' -or $Binaries.Count -ne 2 -or
        $Binaries[0].name -cne 'sf4e-room-host' -or $Binaries[1].name -cne 'sf4-net' -or
        @($Binaries | Where-Object { $_.sha256 -cnotmatch '^[0-9a-f]{64}$' }).Count) { throw 'Invalid room-host pair identity.' }
    $token = $Destination.uploadToken
    if ($token -cnotmatch '^[0-9a-f]{32}$') { throw 'Invalid room-host upload token.' }
    Assert-NightlyArtifacts $Binaries
    # The prepared copy, not the checkout: the source may move on once the record exists.
    # The token outlives interrupted runs, so a retry finds and removes exactly its directory.
    Invoke-EmberStagedUpload $Destination.hostName "$($Destination.root) $BuildId $($Binaries[0].sha256) $($Binaries[1].sha256) $token" `
        (Read-NightlyPinnedText $StagingScript) @($Binaries | ForEach-Object path) 'Nightly room-host pair' | Out-Null
}

# One staged upload over ssh, shared by the room hosts and the symbols: the pinned $Script runs on $HostName as
# `bash -s -- <$Arguments> <phase>`. cleanup removes whatever an earlier attempt left in the upload folder,
# prepare makes it and prints its absolute path as the last line, scp copies $Paths into that folder,
# commit installs them, and cleanup runs again whatever happened. A cleanup failure after an earlier failure is
# only a warning, so the error that stopped the upload is the one thrown; the phase advances only after a
# confirmed cleanup. Returns commit's output.
function Invoke-EmberStagedUpload([string]$HostName, [string]$Arguments, [string]$Script, [string[]]$Paths, [string]$What) {
    $remote = { param($Phase, $Failure) Invoke-NightlyCommand ssh @('-o', 'BatchMode=yes', $HostName, "bash -s -- $Arguments $Phase") $Failure -InputText $Script }
    $stageError = $null
    try {
        & $remote cleanup "Could not recover the previous $What upload." | Out-Null
        $prepared = @(& $remote prepare "Could not prepare the $What upload." | ForEach-Object { "$_".Trim() } | Where-Object { $_ })
        if (!$prepared.Count -or $prepared[-1] -cnotmatch '^/\S+$') { throw "The $What upload did not report its folder." }
        Invoke-NightlyCommand scp (@('-o', 'BatchMode=yes', '-r') + $Paths + @("${HostName}:$($prepared[-1])/")) "Could not upload the $What." | Out-Null
        & $remote commit "Could not install the uploaded $What."
    } catch { $stageError = $_; throw }
    finally {
        try { & $remote cleanup "Could not clean up the $What upload." | Out-Null }
        catch {
            if (!$stageError) { throw }
            Write-Warning "The $What upload folder was not removed; the next attempt removes it first: $($_.Exception.Message)"
        }
    }
}

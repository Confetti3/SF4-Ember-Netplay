# Transfer only committed objects missing from the laptop. No public branch or tag is needed.
function Invoke-EmberBuildHost([string]$SourceRoot, [string]$BuildHost, [string]$RemoteSource,
                               [string]$Revision, [string]$OutDirectory, [switch]$SkipRoomHosts,
                               [switch]$Network, [switch]$Quality) {
    $remote = Resolve-EmberBuildPcSource $BuildHost $RemoteSource
    if ($BuildHost.StartsWith('-')) { throw 'Invalid -BuildHost.' }
    if ($Revision -cnotmatch '^[a-f0-9]{40}$') { throw 'The build PC requires a full commit hash.' }
    $target = Get-EmberBuildTarget $SourceRoot
    $branch = switch -CaseSensitive ($target.channel) {
        stable { 'release' }
        nightly { 'nightly' }
        default { throw 'Unknown release channel.' }
    }
    $checkout = Split-Path $SourceRoot -Leaf
    if ($remote.Split('/')[-1] -cne $checkout) { throw 'Wrong remote publish checkout for this channel.' }
    $workspace = Split-Path $SourceRoot -Parent
    $job = "$($remote.Substring(0,$remote.LastIndexOf('/')))/logs/$branch-$([guid]::NewGuid().ToString('N'))"
    $ssh = @('-o','BatchMode=yes',$BuildHost)
    $bundle = Join-Path $OutDirectory 'source.bundle'
    if (Test-Path -LiteralPath $bundle) { throw 'Refusing to replace an existing source bundle.' }
    $head = Invoke-NightlyCommand ssh ($ssh + "git -C $remote rev-parse HEAD") 'Cannot inspect the publish checkout.'
    if ($head -cnotmatch '^[0-9a-f]{40}$') { throw 'Invalid laptop revision.' }
    $inputs = @((Join-Path $workspace 'build-target.json'))
    try {
        if ($head -cne $Revision) {
            $base = Invoke-NightlyCommand git @('-C',$SourceRoot,'merge-base',$Revision,$head) 'Fetch the laptop branch history before building.'
            # If the remote is ahead, its checkout already contains the requested object.
            if ($base -cne $Revision) {
                Invoke-NightlyCommand git @('-C',$SourceRoot,'bundle','create',$bundle,'HEAD',"^$base") 'Could not bundle the release revision.' | Out-Host
                $inputs += $bundle
            }
        }
        Invoke-NightlyCommand ssh ($ssh + "mkdir -p $job") 'Cannot create laptop log folder.' | Out-Host
        Invoke-NightlyCommand scp (@('-q','-o','BatchMode=yes') + $inputs + "${BuildHost}:$job/") 'Cannot transfer the release inputs.' | Out-Host
        $runner = (Get-Content -LiteralPath (Join-Path $PSScriptRoot 'build-laptop.sh') -Raw).Replace("`r",'')
        $argsText = "$remote $job $Revision $branch $([int](!$SkipRoomHosts)) $([int]$Network.IsPresent) $([int]$Quality.IsPresent)"
        Write-Host "Release build: ${BuildHost}:$job/build.log"
        Invoke-NightlyCommand ssh ($ssh + "~/ai/ram-lock run 'SF4 release' -- bash -s -- $argsText") "Release build failed; see ${BuildHost}:$job" $runner | Out-Host
        Invoke-NightlyCommand scp @('-qr','-o','BatchMode=yes',"${BuildHost}:$job/services",$OutDirectory) 'Could not retrieve Linux artifacts.' | Out-Host
        $origin = (Get-Content -LiteralPath (Join-Path $OutDirectory 'services/DEPLOY_COMMIT') -Raw).Trim()
        if ($origin -cne $Revision) { throw 'Service build revision differs from the client.' }
        & (Join-Path $SourceRoot 'scripts/import-build.ps1') -BuildHost $BuildHost -RemoteSource $remote
    } finally {
        if ($inputs.Count -gt 1) { Remove-Item -LiteralPath $bundle }
    }
}

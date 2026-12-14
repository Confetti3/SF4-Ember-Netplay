# Run from the isolated NightlyPublication fixture. No authentication or network access.
param([string]$Fixture)
$ErrorActionPreference = 'Stop'
$workspace = Join-Path $Fixture "operator's handoff"
$tree = Join-Path $workspace 'stable'
$tools = Join-Path $tree 'scripts'
New-Item -ItemType Directory -Path $tools -Force | Out-Null
foreach ($file in 'release','github-release.ps1','NightlyOperations.ps1','BuildProvenance.ps1','BuildEnvironment.ps1','SymbolPublication.ps1','PackageFiles.ps1') {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination $tools -Recurse
}
@{sourceDirectory='stable';branch='release';buildDirectory='build';installDirectory='build/stage';channels=@{}} |
    ConvertTo-Json | Set-Content -LiteralPath (Join-Path $workspace 'build-target.json')
$commit = '1' * 40
$sidecar = '2' * 64
$probe = @{confirmed=0; reads=0; tag=$commit}
function git {
    $global:LASTEXITCODE = 0
    switch ($args[2]) {
        'status' { return }
        'branch' { return 'release' }
        'ls-files' { return 'scripts/github-release.ps1' }
        'rev-parse' { return $commit }
        'ls-remote' { return @("$commit`trefs/heads/release", "$($probe.tag)`trefs/tags/v1.2.0") }
        default { throw "Unexpected git: $args" }
    }
}
function gh {
    $global:LASTEXITCODE = 0
    if ($args[0] -eq 'auth') { return }
    if ($args[1] -ne 'graphql') { throw "Unexpected gh: $args" }
    $probe.reads++
    '{"data":{"repository":{"release":null,"ref":null}}}'
}
function ssh {
    $global:LASTEXITCODE = 0
    if ($args[-1] -ne 'true') { throw "Unexpected ssh: $args" }
}
function scp { throw 'Unexpected transfer.' }
function Read-Host { $probe.confirmed++; 'no' }
$dir = New-ReleaseDirectory $workspace '1.2.0'
$package = Join-Path $dir 'sf4-ember-netplay-1.2.0'
New-Item -ItemType Directory -Path $package,(Join-Path $dir 'services') | Out-Null
$identity = Get-NightlySourceSnapshot $tree
@{baseRevision=$commit;sourceFingerprint=$identity.fingerprint;testsPassed=$true;selfTest=$false;binaries=@(@{path='Sidecar.dll';sha256=$sidecar})} |
    ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $package 'build-provenance.json')
$files = foreach ($name in 'package.zip','release-body.md','symbols.zip') {
    $file = Join-Path $dir $name
    Set-Content -LiteralPath $file -Value $name
    Get-NightlyArtifact $file
}
$record = [pscustomobject]@{channel='stable';repository=(Get-EmberReleaseRepository stable);label='1.2.0';tag='v1.2.0';phase='prepared';
    snapshot=$identity;buildId=$sidecar;prerelease=$false;assets=@($files[0]);notes=$files[1];symbols=$files[2];binaries=@();destinations=@()}
Save-EmberHandoff $record $tree $dir
$entry = Join-Path $dir 'deploy.ps1'
& $entry -Check
Check ($probe.reads -eq 1 -and !$probe.confirmed) 'Check failed to read remote identity, or prompted'
& $entry
Check ($probe.confirmed -eq 1 -and !(Test-Path (Join-Path $dir 'deployment.json'))) 'Cancellation advanced work'
Reject { & $entry -From release } '*Cannot skip unfinished step*'
$probe.tag = 'e' * 40
Reject { & $entry -Check } '*Remote tag points at another commit*'
$probe.tag = $commit
Set-Content -LiteralPath $files[0].path -Value 'tampered'
Reject { & $entry -Check } '*Prepared artifact changed*'
Add-Content -LiteralPath (Join-Path $dir 'release.json') -Value ' '
Reject { & $entry -Check } '*manifest changed*'
Write-Output 'PASS generated deployment preflight, cancellation, checkpoints, tag and artifact identities'

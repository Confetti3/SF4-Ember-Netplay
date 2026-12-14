#Requires -Version 7
# Focused label and quoting checks: never execute the publisher or run builds.
param([string]$BashPath = '')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'NightlyOperations.ps1')
$outDirectory = Join-Path ([IO.Path]::GetTempPath()) ("nightly labels [literal] ' " + [Guid]::NewGuid().ToString('N'))
$baseLabel = '1.2.0-nightly20261008'
$existingTags = @()
$fixtures = @()
try {
    New-Item -ItemType Directory -Path $outDirectory | Out-Null
    if ((Get-NightlyLabel $baseLabel $existingTags $outDirectory) -cne $baseLabel) { throw 'Unused base label was not selected' }
    $existingTags = @("v$baseLabel", "v$baseLabel.2")
    if ((Get-NightlyLabel $baseLabel $existingTags $outDirectory) -cne "$baseLabel.3") { throw 'Remote tag collisions were not skipped' }
    $existingTags = @()
    foreach ($extension in @('', '.zip', '.zip.sha256', '-setup.exe', '-setup.exe.sha256', '-symbols.zip')) {
        $fixture = Join-Path $outDirectory "sf4-ember-netplay-$baseLabel$extension"
        $fixtures += $fixture
        if (!$extension) {
            New-Item -ItemType Directory -Path $fixture | Out-Null
        } else {
            Set-Content -LiteralPath $fixture -Value 'preserve existing output'
        }
        if ((Get-NightlyLabel $baseLabel $existingTags $outDirectory) -cne "$baseLabel.2") { throw "Local output collision was not skipped: $extension" }
        if (!(Test-Path -LiteralPath $fixture)) { throw 'Chooser removed an existing output' }
        if ($extension -and (Get-Content -LiteralPath $fixture -Raw).Trim() -cne 'preserve existing output') {
            throw 'Chooser changed an existing output'
        }
        Remove-Item -LiteralPath $fixture
    }
    # Alternate remote and partial local outputs, including a repeated run.
    $existingTags = @("v$baseLabel.2", "v$baseLabel.4", "v$baseLabel.7")
    foreach ($ending in @('', '.3.zip', '.5-setup.exe.sha256')) {
        $fixture = Join-Path $outDirectory "sf4-ember-netplay-$baseLabel$ending"
        $fixtures += $fixture
        Set-Content -LiteralPath $fixture -Value 'preserve existing output'
    }
    $firstLabel = Get-NightlyLabel $baseLabel $existingTags $outDirectory
    if ($firstLabel -cne "$baseLabel.6") { throw 'Mixed collisions did not select the first free suffix' }
    $fixture = Join-Path $outDirectory "sf4-ember-netplay-$firstLabel"
    $fixtures += $fixture
    New-Item -ItemType Directory -Path $fixture | Out-Null
    if ((Get-NightlyLabel $baseLabel $existingTags $outDirectory) -cne "$baseLabel.8") { throw 'Repeated run reused an occupied label' }
} finally {
    # Delete only the fixtures created above; no real dist outputs are touched.
    foreach ($fixture in $fixtures) {
        if (Test-Path -LiteralPath $fixture) { Remove-Item -LiteralPath $fixture }
    }
    if (Test-Path -LiteralPath $outDirectory) { Remove-Item -LiteralPath $outDirectory }
}
Write-Output 'PASS Nightly labels skip remote tags and all local outputs, preserve outputs'

$sourceRevision = '0123456789abcdef0123456789abcdef01234567'
$linuxArchive = "/mnt/games/operator's files/room-host-src.tgz"
$linuxArtifacts = '/mnt/games/output dirs'

# Finding Git's bash.exe from git.exe in either layout, and failing when there is none.
. (Join-Path $PSScriptRoot 'BuildEnvironment.ps1')
$gitTree = Join-Path ([IO.Path]::GetTempPath()) ('nightly-git-' + [Guid]::NewGuid().ToString('N'))
try {
    foreach ($relative in @('cmd\git.exe', 'mingw64\bin\git.exe', 'bin\bash.exe')) {
        $file = Join-Path $gitTree $relative
        New-Item -ItemType Directory -Path (Split-Path $file -Parent) -Force | Out-Null
        Set-Content -LiteralPath $file -Value 'fixture'
    }
    $expectedBash = Join-Path $gitTree 'bin\bash.exe'
    foreach ($relative in @('cmd\git.exe', 'mingw64\bin\git.exe')) {
        if ((Get-EmberGitBash (Join-Path $gitTree $relative) '') -cne $expectedBash) { throw "Wrong bash.exe found from $relative" }
    }
    $explicit = Join-Path $gitTree 'cmd\git.exe'
    if ((Get-EmberGitBash (Join-Path $gitTree 'cmd\git.exe') $explicit) -cne $explicit) { throw 'Override was not used' }
    $threw = $false
    try { Get-EmberGitBash (Join-Path $gitTree 'cmd\git.exe') (Join-Path $gitTree 'missing.exe') | Out-Null } catch { $threw = $true }
    if (!$threw) { throw 'A missing override did not throw' }
    Remove-Item -LiteralPath $expectedBash
    foreach ($relative in @('cmd\git.exe', 'mingw64\bin\git.exe')) {
        $threw = $false
        try { Get-EmberGitBash (Join-Path $gitTree $relative) '' | Out-Null } catch { $threw = $true }
        if (!$threw) { throw "Missing bash.exe did not throw for $relative" }
    }
} finally {
    if (Test-Path -LiteralPath $gitTree) { Remove-Item -LiteralPath $gitTree -Recurse }
}
Write-Output 'PASS Git bash.exe is found from cmd and mingw64\bin layouts, an override is honored, and a missing bash.exe throws'

if (!$BashPath) {
    Write-Output 'SKIP Bash syntax/argv check (supply -BashPath to a local bash.exe)'
    return
}
$fixture = Join-Path ([IO.Path]::GetTempPath()) ("nightly paths ' " + [Guid]::NewGuid().ToString('N') + '.sh')
try {
    foreach ($name in @('build-nightly-room-hosts.sh', 'stage-nightly-room-hosts.sh', 'test-nightly-staging.sh', 'release/build-laptop.sh', 'release/activate-bridge.sh')) {
        & $BashPath -n -- (Join-Path $PSScriptRoot $name)
        if ($LASTEXITCODE -ne 0) { throw "$name has invalid Bash syntax" }
    }
    # This probe only prints argv; it never executes the build script.
    [IO.File]::WriteAllText($fixture, 'printf ''%s\n'' "$@"' + "`n", [Text.UTF8Encoding]::new($false))
    $expected = @($sourceRevision, $linuxArchive, $linuxArtifacts)
    $actual = @(& $BashPath -- $fixture @expected)
    if ($LASTEXITCODE -ne 0 -or $actual.Count -ne $expected.Count) { throw 'Bash argv probe failed' }
    for ($index = 0; $index -lt $expected.Count; $index++) {
        if ($actual[$index] -cne $expected[$index]) { throw "Bash changed argv at $index" }
    }
    Write-Output 'PASS dedicated Bash syntax and native argv round trip with spaces and shell metacharacters'
} finally {
    Remove-Item -LiteralPath $fixture -ErrorAction SilentlyContinue
}
& $BashPath -- (Join-Path $PSScriptRoot 'test-nightly-staging.sh')
if ($LASTEXITCODE -ne 0) { throw 'Atomic staging regression tests failed' }

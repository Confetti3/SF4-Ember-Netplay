$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'BuildProvenance.ps1')
. (Join-Path $PSScriptRoot 'PackageGuide.ps1')
$fixture = Join-Path ([IO.Path]::GetTempPath()) ('sf4-build-guard-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $fixture | Out-Null
$source = Join-Path $fixture 'source'
$build = Join-Path $fixture 'build'
$stage = Join-Path $fixture 'stage'
New-Item -ItemType Directory -Path $source,$build,$stage | Out-Null
& git -C $source init -q
[IO.File]::WriteAllText((Join-Path $source 'feature.cxx'), 'current feature')
[IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), "CMAKE_HOME_DIRECTORY:INTERNAL=$source")
[IO.File]::WriteAllText((Join-Path $stage 'Sidecar.dll'), 'fixture only - not executable')
# Dashes, numeric suffixes and case distinguish ordinal from linguistic ordering.
# Thai collation can also treat a-b and ab as equal under Sort-Object -Unique.
$ordinalPaths = @('I.cxx','a-b.cxx','ab.cxx','color-1-cutout.png','color-10-cutout.png','feature.cxx','i-helper.cxx')
foreach ($relative in $ordinalPaths) {
    if ($relative -ne 'feature.cxx') { [IO.File]::WriteAllText((Join-Path $source $relative), $relative) }
}
$originalCulture = [cultureinfo]::CurrentCulture
try {
    [cultureinfo]::CurrentCulture = 'en-US'
    $fingerprint = Get-SourceFingerprint $source
    $record = @{sourceRoot=$source;buildRoot=$build;stageRoot=$stage;sourceFingerprint=$fingerprint;selfTest=$false;emberService='';binaries=@(@{path='Sidecar.dll';sha256=(Get-FileHash (Join-Path $stage 'Sidecar.dll')).Hash})}
    $record | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $build 'build-provenance.json')
    foreach ($culture in @('en-US','th-TH','tr-TR','sv-SE','nl-BE')) {
        [cultureinfo]::CurrentCulture = $culture
        if ((Get-SourceFingerprint $source) -cne $fingerprint) { throw "Source fingerprint changed with culture: $culture" }
        Assert-BuildReceipt $source $build $stage | Out-Null
    }
    # Assert the serialization contract as well: pinning en-US alone is insufficient.
    $lines = foreach ($relative in $ordinalPaths) { "$relative $((Get-FileHash -LiteralPath (Join-Path $source $relative)).Hash)" }
    $sha = [Security.Cryptography.SHA256]::Create()
    try { $expected = [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes(($lines -join "`n")))).Replace('-','') }
    finally { $sha.Dispose() }
    if ($fingerprint -cne $expected) { throw 'Source fingerprint does not serialize every path in ordinal order' }
    Write-Output 'PASS ordinal source fingerprint and en-US build receipt across en-US/th-TH/tr-TR/sv-SE/nl-BE'
} finally { [cultureinfo]::CurrentCulture = $originalCulture }
Write-Output 'PASS matching source/cache/stage receipt'
# The dxvk field of the receipt build-current.ps1 writes: the pinned tag and the DLL's hash when a DXVK DLL was
# given, null when not, and a receipt that predates the field still passes the guard.
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$pinTag = [string](Get-Content -LiteralPath (Join-Path $repoRoot 'cmake/dxvk-pin.json') -Raw | ConvertFrom-Json).tag
if (-not $pinTag) { throw 'cmake/dxvk-pin.json has no tag' }
$dll = Join-Path $fixture 'dxvk_d3d9.dll'
[IO.File]::WriteAllText($dll, 'fixture only - not a DXVK')
$carried = (New-DxvkReceipt $repoRoot $dll) | ConvertTo-Json | ConvertFrom-Json
if ($carried.tag -cne $pinTag -or $carried.sha256 -cne (Get-FileHash -Algorithm SHA256 -LiteralPath $dll).Hash.ToLowerInvariant()) { throw 'The dxvk receipt does not carry the pinned tag and the DLL hash' }
if ($null -ne (New-DxvkReceipt $repoRoot '')) { throw 'A build given no DXVK DLL must record dxvk as null' }
if ((@{ dxvk = (New-DxvkReceipt $repoRoot '') } | ConvertTo-Json) -notmatch '"dxvk":\s*null') { throw 'A null dxvk is not written as null' }
if ((Get-Content (Join-Path $PSScriptRoot 'build-current.ps1') -Raw) -notmatch 'dxvk=\$dxvkReceipt;') { throw 'build-current.ps1 does not write dxvk into the receipt' }
$receiptPath = Join-Path $build 'build-provenance.json'
$plainReceipt = Get-Content $receiptPath -Raw
foreach ($dxvk in @($null, $carried)) {
    $withDxvk = $plainReceipt | ConvertFrom-Json
    $withDxvk | Add-Member -NotePropertyName dxvk -NotePropertyValue $dxvk -Force
    $withDxvk | ConvertTo-Json -Depth 4 | Set-Content $receiptPath
    Assert-BuildReceipt $source $build $stage | Out-Null
}
Set-Content $receiptPath $plainReceipt
Write-Output 'PASS receipt dxvk carries the pinned tag and DLL hash, or null; the guard accepts either'
function Expect-Rejection([string]$Expected) {
    try { Assert-BuildReceipt $source $build $stage | Out-Null; throw 'Unexpected acceptance' }
    catch { if ($_.Exception.Message -notlike $Expected) { throw }; Write-Output "PASS rejected: $Expected" }
}
[IO.File]::WriteAllText((Join-Path $source 'feature.cxx'), 'newer feature')
Expect-Rejection 'Source changed*'
[IO.File]::WriteAllText((Join-Path $source 'feature.cxx'), 'current feature')
[IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), "CMAKE_HOME_DIRECTORY:INTERNAL=$fixture")
Expect-Rejection 'CMake source mismatch*'
[IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), "CMAKE_HOME_DIRECTORY:INTERNAL=$source")
[IO.File]::WriteAllText((Join-Path $stage 'Sidecar.dll'), 'stale other build')
Expect-Rejection 'Staged binary changed*'
[IO.File]::WriteAllText((Join-Path $stage 'Sidecar.dll'), 'fixture only - not executable')
# A self-test build is refused whether its receipt says so, omits the field, or the cache was seeded ON afterwards.
$goodReceipt = Get-Content (Join-Path $build 'build-provenance.json') -Raw
foreach ($selfTest in @($true, $null)) {
    $tampered = $goodReceipt | ConvertFrom-Json
    if ($null -eq $selfTest) { $tampered.PSObject.Properties.Remove('selfTest') } else { $tampered.selfTest = $selfTest }
    $tampered | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $build 'build-provenance.json')
    Expect-Rejection 'The build has the in-game self-test*'
}
Set-Content (Join-Path $build 'build-provenance.json') $goodReceipt
[IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), "CMAKE_HOME_DIRECTORY:INTERNAL=$source`nSF4E_SELFTEST:BOOL=ON")
Expect-Rejection 'The build has the in-game self-test*'
[IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), "CMAKE_HOME_DIRECTORY:INTERNAL=$source")
Assert-BuildReceipt $source $build $stage | Out-Null
Write-Output 'PASS self-test build refused by receipt, missing field and cache'
# A build aimed at another Ember service is refused whether the receipt records it, omits the field, or the cache holds it.
foreach ($service in @('https://bridge-staging.example', $null)) {
    $tampered = $goodReceipt | ConvertFrom-Json
    if ($null -eq $service) { $tampered.PSObject.Properties.Remove('emberService') } else { $tampered.emberService = $service }
    $tampered | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $build 'build-provenance.json')
    Expect-Rejection 'The build points at another Ember service*'
}
Set-Content (Join-Path $build 'build-provenance.json') $goodReceipt
[IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), "CMAKE_HOME_DIRECTORY:INTERNAL=$source`nSF4E_EMBER_SERVICE:STRING=https://bridge-staging.example")
Expect-Rejection 'The build points at another Ember service*'
[IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), "CMAKE_HOME_DIRECTORY:INTERNAL=$source`nSF4E_EMBER_SERVICE:STRING=")
Assert-BuildReceipt $source $build $stage | Out-Null
[IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), "CMAKE_HOME_DIRECTORY:INTERNAL=$source")
Write-Output 'PASS non-production Ember service refused by receipt, missing field and cache'
# A channel with its own Ember service (Nightly's staging bridge) packages only a build made for exactly that one.
$channelService = 'https://bridge-staging.example'
$serviceReceipt = $goodReceipt | ConvertFrom-Json
$serviceReceipt.emberService = $channelService
$serviceReceipt | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $build 'build-provenance.json')
[IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), "CMAKE_HOME_DIRECTORY:INTERNAL=$source`nSF4E_EMBER_SERVICE:STRING=$channelService")
Assert-BuildReceipt $source $build $stage -EmberService $channelService | Out-Null
function Expect-ServiceRejection([string]$Service) {
    try { Assert-BuildReceipt $source $build $stage -EmberService $Service | Out-Null; throw 'Unexpected acceptance' }
    catch { if ($_.Exception.Message -notlike 'The build points at another Ember service*') { throw } }
}
Expect-ServiceRejection 'https://bridge-staging.example.org'
Expect-ServiceRejection 'HTTPS://BRIDGE-STAGING.EXAMPLE'
[IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), "CMAKE_HOME_DIRECTORY:INTERNAL=$source`nSF4E_EMBER_SERVICE:STRING=https://elsewhere.example")
Expect-ServiceRejection $channelService
[IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), "CMAKE_HOME_DIRECTORY:INTERNAL=$source")
Expect-ServiceRejection $channelService
Set-Content (Join-Path $build 'build-provenance.json') $goodReceipt
Expect-ServiceRejection $channelService
Assert-BuildReceipt $source $build $stage | Out-Null
Write-Output "PASS a channel's own Ember service is required in the receipt and the cache, exactly"
# -SkipFingerprint drops only the fresh fingerprint of the tree: a changed tree passes, every other check still rejects.
[IO.File]::WriteAllText((Join-Path $source 'feature.cxx'), 'newer feature')
Assert-BuildReceipt $source $build $stage -SkipFingerprint | Out-Null
[IO.File]::WriteAllText((Join-Path $stage 'Sidecar.dll'), 'stale other build')
try { Assert-BuildReceipt $source $build $stage -SkipFingerprint | Out-Null; throw 'Unexpected acceptance' }
catch { if ($_.Exception.Message -notlike 'Staged binary changed*') { throw } }
[IO.File]::WriteAllText((Join-Path $stage 'Sidecar.dll'), 'fixture only - not executable')
[IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), "CMAKE_HOME_DIRECTORY:INTERNAL=$fixture")
try { Assert-BuildReceipt $source $build $stage -SkipFingerprint | Out-Null; throw 'Unexpected acceptance' }
catch { if ($_.Exception.Message -notlike 'CMake source mismatch*') { throw } }
[IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), "CMAKE_HOME_DIRECTORY:INTERNAL=$source")
[IO.File]::WriteAllText((Join-Path $source 'feature.cxx'), 'current feature')
Write-Output 'PASS the receipt check without the fresh fingerprint still refuses a changed binary and a foreign CMake source'

# Symbols (build-current.ps1 -Symbols): each module comes from the copy beside its PDB, which must be the staged
# binary; a symbol file without functions (its PDB not read) stops the build; a receipt without Sidecar's
# symbols, or whose store lost one, is refused for publishing. A fake dump_syms writes one module per call.
$symbolBuild = Join-Path $fixture 'symbol-build'
$vcpkgBin = Join-Path $symbolBuild 'dependencies/x86-windows-wchar-filenames/bin'
New-Item -ItemType Directory -Path $vcpkgBin | Out-Null
$symbolBinaries = @(foreach ($name in 'Sidecar.dll', 'GGPO.dll', 'spdlog.dll', 'fmt.dll', 'zlib1.dll', 'Launcher.exe') {
    $path = if ($name -in 'Sidecar.dll', 'Launcher.exe') { Join-Path $symbolBuild $name } else { Join-Path $vcpkgBin $name }
    [IO.File]::WriteAllText($path, "fixture $name")
    [pscustomobject]@{path=$name;sha256=(Get-FileHash -LiteralPath $path).Hash}
})
$symbolRecord = 'FUNC 1000 10 0 main'
$fakeVersion = 'dump_syms 2.3.9'
$generated = 0
$fakeDumpSyms = {
    if ($args[0] -ceq '--version') { return $fakeVersion }
    if ($args[0] -cne '-s' -or $args.Count -ne 3) { throw "Unexpected dump_syms arguments: $args" }
    $script:generated++
    # A line on stdout, as a later dump_syms might print: it must not reach the receipt.
    'stray dump_syms stdout'
    $name = [IO.Path]::GetFileNameWithoutExtension($args[2])
    $directory = Join-Path $args[1] "$name.pdb/0123456789ABCDEF0123456789ABCDEF1"
    New-Item -ItemType Directory -Path $directory -Force | Out-Null
    Set-Content -LiteralPath (Join-Path $directory "$name.sym") -Value @("MODULE windows x86 0123456789ABCDEF0123456789ABCDEF1 $name.pdb", $symbolRecord)
}
$symbols = New-EmberSymbols $symbolBuild $symbolBinaries $fakeDumpSyms
$expectedModules = @('Sidecar', 'GGPO', 'spdlog', 'fmt', 'zlib1' | ForEach-Object { "$_.pdb/0123456789ABCDEF0123456789ABCDEF1" })
if (($symbols.modules -join ',') -cne ($expectedModules -join ',') -or $symbols.generator -cne 'dump_syms 2.3.9' -or
    $symbols.store -ne (Join-Path $symbolBuild 'symbols') -or $generated -ne 5) { throw "Symbols recorded wrongly: $($symbols | ConvertTo-Json)" }
# The receipt as build-current.ps1 writes it and packaging reads it back.
$symbolReceipt = [pscustomobject]@{symbols=$symbols} | ConvertTo-Json -Depth 4 | ConvertFrom-Json
if ((Assert-ReceiptSymbols $symbolReceipt) -ne $symbols.store) { throw 'The receipt symbols were not accepted' }
Write-Output 'PASS symbols come from the PDB-side copies of the staged binaries and are recorded in the receipt'
function Expect-SymbolFailure([string]$Expected, [scriptblock]$Run) {
    try { & $Run | Out-Null; throw 'Unexpected acceptance' }
    catch { if ($_.Exception.Message -notlike $Expected) { throw } }
}
# Only the pinned dump_syms release makes symbols: another version is refused before anything is generated or the
# previous store is removed, by New-EmberSymbols and by the preflight of a -Symbols build (Get-EmberDumpSyms, here
# against a fake WSL).
$fakeVersion = 'dump_syms 2.3.8'
$generated = 0
Expect-SymbolFailure "*has 'dump_syms 2.3.8'*cargo install dump_syms --locked --version 2.3.9" { New-EmberSymbols $symbolBuild $symbolBinaries $fakeDumpSyms }
if ($generated -or !(Test-Path -LiteralPath (Join-Path $symbols.store 'Sidecar.pdb'))) { throw 'An unsupported dump_syms generated symbols or removed the store' }
function wsl {
    $command = @($args | Select-Object -Skip 3)
    $global:LASTEXITCODE = 0
    if ($command[0] -ceq 'printenv') { return '/home/fixture' }
    if ($command[0] -ceq 'test') { return }
    if ($command[0] -ceq '/home/fixture/.cargo/bin/dump_syms' -and $command[1] -ceq '--version') { return $fakeVersion }
    throw "Unexpected wsl call: $args"
}
Expect-SymbolFailure "*has 'dump_syms 2.3.8'*--version 2.3.9" { Get-EmberDumpSyms }
$fakeVersion = 'dump_syms 2.3.9'
if ((Get-EmberDumpSyms) -isnot [scriptblock]) { throw 'The pinned dump_syms was not accepted at preflight' }
Remove-Item Function:wsl
Write-Output 'PASS only the pinned dump_syms version makes symbols, refused before generation and at build preflight'
$symbolRecord = 'PUBLIC 1000 0 main'
Expect-SymbolFailure 'dump_syms wrote no functions for Sidecar.dll*' { New-EmberSymbols $symbolBuild $symbolBinaries $fakeDumpSyms }
$symbolRecord = 'FUNC 1000 10 0 main'
[IO.File]::WriteAllText((Join-Path $vcpkgBin 'GGPO.dll'), 'another build')
Expect-SymbolFailure '*is not the staged GGPO.dll*' { New-EmberSymbols $symbolBuild $symbolBinaries $fakeDumpSyms }
[IO.File]::WriteAllText((Join-Path $vcpkgBin 'GGPO.dll'), 'fixture GGPO.dll')
Expect-SymbolFailure 'dump_syms wrote no symbol file for Sidecar.dll*' { New-EmberSymbols $symbolBuild $symbolBinaries { if ($args[0] -ceq '--version') { $fakeVersion } } }
$symbols = New-EmberSymbols $symbolBuild $symbolBinaries $fakeDumpSyms
foreach ($receipt in @([pscustomobject]@{symbols=$null}, [pscustomobject]@{sourceRoot='predates the field'},
    [pscustomobject]@{symbols=[pscustomobject]@{store=$symbols.store;modules=@($expectedModules | Select-Object -Skip 1)}})) {
    Expect-SymbolFailure 'The build receipt has no Sidecar symbols*' { Assert-ReceiptSymbols $receipt }
}
Remove-Item -LiteralPath (Join-Path $symbols.store 'zlib1.pdb') -Recurse
Expect-SymbolFailure 'The symbol store no longer holds zlib1.pdb/*' { Assert-ReceiptSymbols ([pscustomobject]@{symbols=$symbols}) }
Write-Output 'PASS a module without functions or not the staged binary stops the build, and a receipt without symbols is refused'

# A fake CTest whose first run fails HelperRust; a rerun fails it again only when $failAgain says so, and a
# first run leaves out the test $omit names. Its tests are the ones a receipt with testsPassed must show as run
# (the $missing list of Invoke-DefaultTests): the helper and Ember Rust suites, the SDK and the publisher's suites.
$tests = Join-Path $fixture 'tests'
New-Item -ItemType Directory -Path (Join-Path $tests 'Testing/Temporary') | Out-Null
$fakeCtest = {
    $rerun = $args -contains '--rerun-failed'
    $failing = if ($rerun) { $failAgain } elseif ($omit) { $null } else { 'HelperRust' }
    $cases = foreach ($name in $(if ($rerun) { 'HelperRust' } else { 'HelperRust', 'EmberRust', 'BridgeSdk', 'BuildProvenance', 'NightlyPublication', 'NightlyPaths', 'PackageFiles' })) {
        if ($name -eq $omit) { continue }
        if ($name -eq $failing) { "<testcase name=`"$name`" status=`"fail`"><failure/></testcase>" } else { "<testcase name=`"$name`" status=`"run`"/>" }
    }
    Set-Content -LiteralPath $args[[Array]::IndexOf($args, '--output-junit') + 1] -Value "<testsuite>$($cases -join '')</testsuite>"
    Set-Content -LiteralPath (Join-Path $tests 'Testing/Temporary/LastTestsFailed.log') -Value '84:HelperRust'
    $global:LASTEXITCODE = [int][bool]$failing
}
function Expect-TestFailure([string]$Expected, [scriptblock]$Run) {
    try { & $Run | Out-Null; throw 'Unexpected pass' }
    catch { if ($_.Exception.Message -notlike $Expected) { throw } }
}
$failAgain = $null
$omit = $null
$passedOnRerun = @(Invoke-DefaultTests $fakeCtest $tests 'network' 2 -RerunFailed 3>$null 6>$null)
if (($passedOnRerun -join ',') -ne 'HelperRust') { throw "Rerun reported '$($passedOnRerun -join ',')'" }
Expect-TestFailure 'Tests failed' { Invoke-DefaultTests $fakeCtest $tests 'network' 2 6>$null }
$failAgain = 'HelperRust'
Expect-TestFailure 'Tests failed, and again*' { Invoke-DefaultTests $fakeCtest $tests 'network' 2 -RerunFailed 6>$null }
$global:LASTEXITCODE = 0
Write-Output 'PASS a failed test passes on one rerun only with -RerunFailed, and a second failure stops the build'
# A run that leaves out any one of the tests the components name is refused, whichever one it is.
$failAgain = $null
foreach ($name in 'HelperRust', 'EmberRust', 'BridgeSdk', 'BuildProvenance', 'NightlyPublication', 'NightlyPaths', 'PackageFiles') {
    $omit = $name
    Expect-TestFailure "Default CTest did not run: $name" { Invoke-DefaultTests $fakeCtest $tests 'network' 2 6>$null }
}
$omit = $null
$global:LASTEXITCODE = 0
Write-Output 'PASS a CTest run without one of the suites the receipt components name is refused'
Write-Output "Fixtures retained at $fixture"

. (Join-Path $PSScriptRoot 'BuildEnvironment.ps1')
$standalone = Join-Path $fixture 'standalone'
New-Item -ItemType Directory -Path $standalone | Out-Null
@{sourceDirectory='.';buildDirectory='build/current';installDirectory='build/current/stage'} | ConvertTo-Json | Set-Content (Join-Path $standalone 'build-target.json')
if ((Get-EmberBuildTarget $standalone).buildDirectory -ne 'build/current') { throw 'Standalone target failed' }
@{sourceDirectory='standalone';buildDirectory='build/current';installDirectory='build/current/stage'} | ConvertTo-Json | Set-Content (Join-Path $fixture 'build-target.json')
Get-EmberBuildTarget $standalone | Out-Null
try { Get-EmberBuildTarget $source | Out-Null; throw 'Unexpected acceptance' }
catch { if ($_.Exception.Message -notlike 'Wrong build target:*') { throw } }
@{sourceDirectory='standalone';buildDirectory='../outside';installDirectory='build/current/stage'} | ConvertTo-Json | Set-Content (Join-Path $fixture 'build-target.json')
try { Get-EmberBuildTarget $standalone | Out-Null; throw 'Unexpected acceptance' }
catch { if ($_.Exception.Message -notlike 'Build and stage paths must be inside*') { throw } }
Write-Output 'PASS standalone target, workspace precedence, wrong-checkout and path-escape guards'

$nightly = Join-Path $fixture 'nightly'
New-Item -ItemType Directory -Path $nightly | Out-Null
$designation = @{sourceDirectory='standalone';buildDirectory='build/current';installDirectory='build/current/stage';channels=@{nightly=@{sourceDirectory='nightly';buildDirectory='build/nightly';installDirectory='build/nightly/stage';features=@('fixture')}}}
$designation | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $fixture 'build-target.json')
$target = Get-EmberBuildTarget $nightly
if ($target.channel -ne 'nightly' -or $target.sourceDirectory -ne 'nightly' -or $target.buildDirectory -ne 'build/nightly' -or $target.installDirectory -ne 'build/nightly/stage' -or $target.features[0] -ne 'fixture') { throw 'Channel target failed' }
Write-Output 'PASS channel target and properties'
# emberService: a channel names its own (an https origin), the top-level (stable) entry never does, and a
# channel without one reads as production ('').
if ($target.emberService -cne '') { throw 'A channel without emberService did not read as production' }
$designation.channels.nightly.emberService = 'https://bridge-staging.example'
$designation | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $fixture 'build-target.json')
if ((Get-EmberBuildTarget $nightly).emberService -cne 'https://bridge-staging.example') { throw 'Channel emberService failed' }
if ((Get-EmberBuildTarget $standalone).emberService -cne '') { throw 'Stable read another channel''s emberService' }
foreach ($bad in @('http://bridge-staging.example', 'https://bridge-staging.example/', 'https://bridge-staging.example/v1', 'bridge-staging.example', 'https://Bridge.example', ' https://bridge.example')) {
    $designation.channels.nightly.emberService = $bad
    $designation | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $fixture 'build-target.json')
    try { Get-EmberBuildTarget $nightly | Out-Null; throw "Unexpected acceptance of '$bad'" }
    catch { if ($_.Exception.Message -notlike 'channels.nightly.emberService in*must be an https origin*') { throw } }
}
$designation.channels.nightly.Remove('emberService')
$designation.emberService = 'https://bridge-staging.example'
$designation | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $fixture 'build-target.json')
foreach ($checkout in @($standalone, $nightly)) {
    try { Get-EmberBuildTarget $checkout | Out-Null; throw 'Unexpected acceptance' }
    catch { if ($_.Exception.Message -notlike 'The top-level (stable) entry of*must not name an emberService*') { throw } }
}
$designation.Remove('emberService')
$designation | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $fixture 'build-target.json')
Write-Output 'PASS a channel names its own https Ember service; Stable never does, and a channel without one is production'
if ((Get-EmberBuildTarget $standalone).channel -ne 'stable') { throw 'Stable target failed' }
Write-Output 'PASS top-level target remains stable'
try { Get-EmberBuildTarget $source | Out-Null; throw 'Unexpected acceptance' }
catch {
    if ($_.Exception.Message -notlike 'Wrong build target:*' -or !$_.Exception.Message.Contains($standalone) -or !$_.Exception.Message.Contains($nightly)) { throw }
}
Write-Output 'PASS unrelated checkout rejected with all designated sources'
$designation.channels.nightly.buildDirectory = '../outside'
$designation | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $fixture 'build-target.json')
try { Get-EmberBuildTarget $nightly | Out-Null; throw 'Unexpected acceptance' }
catch { if ($_.Exception.Message -notlike 'Build and stage paths must be inside*') { throw } }
Write-Output 'PASS channel path escape rejected'
$designation.channels.nightly.sourceDirectory = 'standalone'
$designation | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $fixture 'build-target.json')
try { Get-EmberBuildTarget $standalone | Out-Null; throw 'Unexpected acceptance' }
catch { if ($_.Exception.Message -notlike 'Ambiguous build target:*') { throw } }
Write-Output 'PASS duplicate checkout designation rejected'

# Stable publication and packaging refuse the Nightly checkout; a receipt must match its channel's staging bridge.
$designation.channels.nightly.buildDirectory = 'build/nightly'
$designation.channels.nightly.sourceDirectory = 'nightly'
$designation | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $fixture 'build-target.json')
Assert-EmberChannel (Get-EmberBuildTarget $standalone) 'stable' 'Stable publication'
try { Assert-EmberChannel (Get-EmberBuildTarget $nightly) 'stable' 'Stable publication'; throw 'Unexpected acceptance' }
catch { if ($_.Exception.Message -notlike 'Stable publication requires the stable channel*nightly*') { throw } }
try { Assert-EmberChannel (Get-EmberBuildTarget $standalone) 'nightly' 'Nightly publication'; throw 'Unexpected acceptance' }
catch { if ($_.Exception.Message -notlike 'Nightly publication requires the nightly channel*stable*') { throw } }
Write-Output 'PASS the channel guard accepts its own checkout and refuses the other channel'
function Expect-ChannelRejection([object]$Receipt, [string]$Channel) {
    try { Assert-ReceiptChannel $Receipt $Channel; throw 'Unexpected acceptance' }
    catch { if ($_.Exception.Message -notlike "The build receipt's staging bridge setting does not match*") { throw } }
}
Assert-ReceiptChannel ([pscustomobject]@{stagingBridge=$false;branch='release'}) 'stable'
Assert-ReceiptChannel ([pscustomobject]@{stagingBridge=$true;branch='nightly'}) 'nightly'
Expect-ChannelRejection ([pscustomobject]@{stagingBridge=$true}) 'stable'
Expect-ChannelRejection ([pscustomobject]@{stagingBridge=$false}) 'nightly'
Expect-ChannelRejection ([pscustomobject]@{sourceRoot='predates the field'}) 'stable'
Expect-ChannelRejection ([pscustomobject]@{stagingBridge='true'}) 'nightly'
Write-Output 'PASS a receipt must record the staging bridge setting of its own channel; a missing field is refused'

# A Nightly checkout whose parent folder has no build-target.json falls back to its own file,
# which names only the top-level entry, so it reads as stable. The receipt's branch still refuses it.
$fallbackParent = Join-Path $fixture 'fallback-parent'
$fallback = Join-Path $fallbackParent 'sf4-nightly'
New-Item -ItemType Directory -Path $fallback | Out-Null
@{sourceDirectory='.';buildDirectory='build/current';installDirectory='build/current/stage'} | ConvertTo-Json | Set-Content (Join-Path $fallback 'build-target.json')
& git -C $fallback init -q -b nightly
if ($LASTEXITCODE) { throw 'git init failed' }
$fallbackTarget = Get-EmberBuildTarget $fallback
if ($fallbackTarget.channel -ne 'stable') { throw 'The fallback designation no longer reads as stable; revisit this case' }
Assert-EmberChannel $fallbackTarget 'stable' 'Stable publication'
$fallbackBranch = & git -C $fallback branch --show-current
$fallbackReceipt = [pscustomobject]@{stagingBridge=$false;branch=$fallbackBranch}
try { Assert-ReceiptChannel $fallbackReceipt 'stable'; throw 'Unexpected acceptance' }
catch { if ($_.Exception.Message -notlike "The build receipt is from branch 'nightly'; Stable builds come only from the release branch.") { throw } }
try { Assert-EmberStableBranch $fallbackBranch 'Stable release packaging'; throw 'Unexpected acceptance' }
catch { if ($_.Exception.Message -notlike "Stable release packaging requires the release branch, but this checkout is on 'nightly'.") { throw } }
foreach ($branch in @($null, '', 'Release', 'release-candidate')) {
    try { Assert-ReceiptChannel ([pscustomobject]@{stagingBridge=$false;branch=$branch}) 'stable'; throw 'Unexpected acceptance' }
    catch { if ($_.Exception.Message -notlike "The build receipt is from branch*") { throw } }
    try { Assert-EmberStableBranch $branch 'Stable publication'; throw 'Unexpected acceptance' }
    catch { if ($_.Exception.Message -notlike 'Stable publication requires the release branch*') { throw } }
}
Assert-EmberStableBranch 'release' 'Stable publication'
Write-Output 'PASS a fallback-designated checkout off the release branch reads as stable but its receipt and branch are refused for Stable'

# Entering the compiler environment is once per process: a process that already holds the 64-bit tools for x86 of the
# same installation returns at once (the path below has no vcvarsall.bat, so running it would throw), while the 32-bit
# tools, another target or another installation still run it.
$vcSaved = @{VSINSTALLDIR=$env:VSINSTALLDIR;VSCMD_ARG_HOST_ARCH=$env:VSCMD_ARG_HOST_ARCH;VSCMD_ARG_TGT_ARCH=$env:VSCMD_ARG_TGT_ARCH}
try {
    $vcRoot = Join-Path $fixture 'vs'
    $env:VSINSTALLDIR = "$vcRoot\"
    $env:VSCMD_ARG_HOST_ARCH = 'x64'
    $env:VSCMD_ARG_TGT_ARCH = 'x86'
    Enter-EmberVcEnvironment $vcRoot
    Enter-EmberVcEnvironment ($vcRoot.ToUpperInvariant() + '\')
    foreach ($case in @(@($vcRoot, 'x86', 'x86'), @($vcRoot, 'x64', 'x64'), @((Join-Path $fixture 'other-vs'), 'x64', 'x86'))) {
        $env:VSCMD_ARG_HOST_ARCH = $case[1]
        $env:VSCMD_ARG_TGT_ARCH = $case[2]
        try { Enter-EmberVcEnvironment $case[0] 2>$null; throw 'Unexpected skip' }
        catch { if ($_.Exception.Message -ne 'Compiler environment failed') { throw } }
    }
    $env:VSINSTALLDIR = $null
    try { Enter-EmberVcEnvironment $vcRoot 2>$null; throw 'Unexpected skip' }
    catch { if ($_.Exception.Message -ne 'Compiler environment failed') { throw } }
} finally {
    $env:VSINSTALLDIR = $vcSaved.VSINSTALLDIR
    $env:VSCMD_ARG_HOST_ARCH = $vcSaved.VSCMD_ARG_HOST_ARCH
    $env:VSCMD_ARG_TGT_ARCH = $vcSaved.VSCMD_ARG_TGT_ARCH
}
Write-Output 'PASS the compiler environment is entered once per installation and architecture'
# A build folder configured with the 32-bit linker is refused; the 64-bit one and an unconfigured folder pass.
$toolchainBuild = Join-Path $fixture 'toolchain-build'
New-Item -ItemType Directory -Path $toolchainBuild | Out-Null
Assert-CMakeToolchain $toolchainBuild
$msvcBin = 'CMAKE_LINKER:FILEPATH=C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Tools/MSVC/14.50.35717/bin'
[IO.File]::WriteAllText((Join-Path $toolchainBuild 'CMakeCache.txt'), "$msvcBin/Hostx64/x86/link.exe")
Assert-CMakeToolchain $toolchainBuild
[IO.File]::WriteAllText((Join-Path $toolchainBuild 'CMakeCache.txt'), "$msvcBin/Hostx86/x86/link.exe")
try { Assert-CMakeToolchain $toolchainBuild; throw 'Unexpected acceptance' }
catch { if ($_.Exception.Message -notlike '*configured with the 32-bit compiler tools*') { throw } }
Write-Output 'PASS a build folder configured with the 32-bit linker is refused'
# The receipt names what the default test run leaves out; build-current.ps1 and run-package-tests.ps1 share this string.
if ($EmberExcludedTestLabel -cne 'network' -or $EmberExcludedTests -cne 'label network') { throw 'The default test exclusions changed; the build receipt and docs name them' }
Write-Output 'PASS the default test exclusions are the ones the receipt names'
# The packaged guides drop every picture, and one they cannot drop stops the build.
$repo = Split-Path $PSScriptRoot -Parent
$docs = [string[]]@(& git -C $repo ls-files '*.md')
if ($LASTEXITCODE -or !$docs) { throw 'No tracked Markdown files to check' }
foreach ($doc in $docs) { Get-PackageGuide (Join-Path $repo $doc) | Out-Null }
[IO.File]::WriteAllText((Join-Path $fixture 'inline.md'), 'Step one ![Home](../images/home.webp)')
try { Get-PackageGuide (Join-Path $fixture 'inline.md') | Out-Null; throw 'Unexpected acceptance' }
catch { if ($_.Exception.Message -notlike '*keeps a picture*') { throw } }
Write-Output 'PASS package guide drops its pictures'

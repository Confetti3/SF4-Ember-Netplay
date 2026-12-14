#Requires -Version 7
# Shared release operations. Preparing returns a pinned plan; only deploy.ps1
# is allowed to advance the plan on remote machines.
. (Join-Path $PSScriptRoot 'PackageFiles.ps1')
. (Join-Path $PSScriptRoot 'SymbolPublication.ps1')
foreach ($part in 'GitHubRelease','NightlyRetention','ReleaseManifest','BuildHost','ServiceDeployment','DeployRelease','PrepareRelease') {
    . (Join-Path $PSScriptRoot "release/$part.ps1")
}

function Invoke-NightlyNative([string]$Command, [string[]]$Arguments, [string]$InputText) {
    # Bytes, not the string: a piped string gets a CRLF after its last line,
    # which bash reading the script from ssh takes for a command named CR.
    if ($InputText) { $output = [Text.UTF8Encoding]::new($false).GetBytes($InputText) | & $Command @Arguments 2>&1 }
    else { $output = & $Command @Arguments 2>&1 }
    return [pscustomobject]@{exitCode=$LASTEXITCODE;output=@($output)}
}

function Invoke-NightlyCommand([string]$Command, [string[]]$Arguments, [string]$Failure, [string]$InputText) {
    $result = Invoke-NightlyNative $Command $Arguments $InputText
    if ($result.exitCode -ne 0) {
        throw "$Failure (exit $($result.exitCode)): $(($result.output | ForEach-Object { "$_" }) -join "`n")"
    }
    return $result.output
}


# The one product VERSION line of a CMakeLists.txt, as text and numbers.
function Get-EmberCMakeVersion([string[]]$Lines) {
    $versionLines = @($Lines | Where-Object { $_ -match '^\s+VERSION ' })
    if ($versionLines.Count -ne 1 -or $versionLines[0].Trim() -notmatch '^VERSION (([0-9]{1,9})\.([0-9]{1,9})\.([0-9]{1,9}))$') {
        throw 'Expected one VERSION X.Y.Z line in CMakeLists.txt.'
    }
    return [pscustomobject]@{text=$Matches[1];major=[int]$Matches[2];minor=[int]$Matches[3];patch=[int]$Matches[4]}
}

# Nightly stays ahead of Stable: a later patch of Stable's minor (1.5.1 after 1.5.0) or the
# next minor (1.6.x), so every Stable release is followed by a renumber.
function Assert-NightlyAhead([object]$Nightly, [object]$Stable) {
    $nextMinor = $Nightly.minor -eq $Stable.minor + 1
    $laterPatch = $Nightly.minor -eq $Stable.minor -and $Nightly.patch -gt $Stable.patch
    if ($Nightly.major -ne $Stable.major -or !($nextMinor -or $laterPatch)) {
        throw "Nightly CMake version $($Nightly.text) must be ahead of Stable $($Stable.text) (expected $($Stable.major).$($Stable.minor).$($Stable.patch + 1) or later, or $($Stable.major).$($Stable.minor + 1).x); renumber nightly after the Stable release."
    }
}



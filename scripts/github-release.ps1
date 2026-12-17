#Requires -Version 7
# Invoked by the versioned deploy.ps1. No build, import or packaging dependency.
param([Parameter(Mandatory)][string]$Directory,
      [Parameter(Mandatory)][ValidatePattern('^[0-9a-f]{64}$')][string]$ManifestHash,
      [ValidateSet('rooms','symbols','source','release','verify')][string]$From, [switch]$Check)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
. (Join-Path $PSScriptRoot 'BuildEnvironment.ps1')
. (Join-Path $PSScriptRoot 'BuildProvenance.ps1')
. (Join-Path $PSScriptRoot 'NightlyOperations.ps1')
$source = Split-Path $PSScriptRoot -Parent
# Serialize deploys without creating or touching a file on -Check.
$stream = [IO.File]::Open((Join-Path $Directory 'release.json'), 'Open', 'Read', 'None')
try {
    $hash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($stream))
    if ($hash -ine $ManifestHash) { throw 'Release manifest changed after preparation.' }
    $stream.Position = 0
    $reader = [IO.StreamReader]::new($stream)
    try {
        $plan = $reader.ReadToEnd() | ConvertFrom-Json
        Invoke-EmberDeployment $plan $source $Directory $ManifestHash -From $From -Check:$Check
    } finally { $reader.Dispose() }
} finally { $stream.Dispose() }

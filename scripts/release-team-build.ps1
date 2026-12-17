#Requires -Version 7
# Prepare Stable locally. Only the generated deploy.ps1 publishes.
param([string]$Tag, [string]$OutDir = 'D:\sf4-release', [string]$NotesFile, [string]$PreviousVersion,
      [string]$BuildHost = 'laptop', [string]$RemoteSource, [switch]$Network, [switch]$Quality,
      [switch]$UpdateBridge)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Packaging.ps1')
. (Join-Path $PSScriptRoot 'NightlyOperations.ps1')
$repo = Split-Path $PSScriptRoot -Parent
Assert-EmberChannel (Get-EmberBuildTarget $repo) stable 'Stable publication'
if (!$Tag) { $Tag = 'v' + (Get-EmberCMakeVersion @(Get-Content -LiteralPath (Join-Path $repo 'CMakeLists.txt'))).text }
if (!(Test-StableTag $Tag)) { throw 'Expected a Stable release tag.' }
Invoke-EmberPreparation -SourceRoot $repo -OutDir $OutDir -BuildHost $BuildHost -RemoteSource $RemoteSource `
    -Tag $Tag -NotesFile $NotesFile -PreviousVersion $PreviousVersion -Network:$Network -Quality:$Quality -UpdateBridge:$UpdateBridge

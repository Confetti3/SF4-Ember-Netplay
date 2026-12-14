#Requires -Version 7
# Prepare Nightly. The generated deploy.ps1 owns all remote mutations, including retention.
param([switch]$WhatIf, [switch]$Local, [switch]$Force, [switch]$SkipRoomHosts,
      [string]$OutDir = 'D:\sf4-release', [string]$BuildHost = 'laptop', [string]$RemoteSource,
      [switch]$Network, [switch]$Quality, [switch]$UpdateBridge)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Packaging.ps1')
. (Join-Path $PSScriptRoot 'NightlyOperations.ps1')
$repo = Split-Path $PSScriptRoot -Parent
Assert-EmberChannel (Get-EmberBuildTarget $repo) nightly 'Nightly preparation'
Invoke-EmberPreparation -SourceRoot $repo -OutDir $OutDir -BuildHost $BuildHost -RemoteSource $RemoteSource `
    -Nightly -WhatIf:$WhatIf -Local:$Local -Force:$Force -SkipRoomHosts:$SkipRoomHosts `
    -Network:$Network -Quality:$Quality -UpdateBridge:$UpdateBridge

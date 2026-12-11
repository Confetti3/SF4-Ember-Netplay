# The stream host panel's restarts and its 4 GB patch, run on the panel's own
# functions: the panel builds a window and starts Ember when it loads, so its
# functions are taken from the parsed file and the parts that touch the game,
# the desktop or the window are replaced.
$ErrorActionPreference = 'Stop'
$errors = $null
$ast = [Management.Automation.Language.Parser]::ParseFile((Join-Path $PSScriptRoot 'stream-host\EmberStreamHost.ps1'), [ref]$null, [ref]$errors)
if ($errors) { throw "EmberStreamHost.ps1 does not parse: $($errors[0])" }
$replaced = 'Restart-Game', 'Save-LogZip', 'Say', 'Read-Log'
foreach ($function in $ast.FindAll({ param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst] }, $true)) {
    if ($replaced -notcontains $function.Name) { . ([scriptblock]::Create($function.Extent.Text)) }
}
$work = Join-Path $env:TEMP ('stream-host-test-' + [guid]::NewGuid())
New-Item -ItemType Directory -Path $work | Out-Null
$said = New-Object Collections.Generic.List[string]
function Say([string]$text) { $said.Add($text) }
function Restart-Game([string]$why) { $script:restarts++; $script:state.largestFree = $null }
function Save-LogZip([string]$kind) { $script:zips++; Join-Path $work "ember-$kind.zip" }
function Read-Log {}
$settings = @{ memoryRestart = $true; memoryMB = 120; restartHours = 12; emptyMinutes = 10 }
function Reset-Run {
    $script:state = @{ game = 'game'; startedAt = (Get-Date).AddHours(-1); wanted = $true; room = 'joined'; match = 'playing'; members = 8
        emptySince = $null; largestFree = $null; screen = ''; screenAt = $null; atMenu = $true; loadStalled = $false
        stallRestarts = New-Object Collections.Generic.List[datetime]; day = (Get-Date).Date; watched = 0; cancelled = 0
        late = New-Object Collections.Generic.List[object] }
    $script:restarts = 0; $script:zips = 0; $said.Clear()
}
function Log([int]$secondsAgo, [string]$text) { Read-Line ('[{0:yyyy-MM-dd HH:mm:ss.fff}] [sf4e] [info] {1}' -f (Get-Date).AddSeconds(-$secondsAgo), $text) }
function Expect([string]$case, [int]$restarts) { if ($script:restarts -ne $restarts) { throw "$case`: $($script:restarts) restarts, expected $restarts" } }
function Empty-Room { $state.match = 'none'; $state.members = 1; $state.emptySince = (Get-Date).AddMinutes(-11) }
$stall = 'Process [load_stall_60s]: private=798MB (+0MB since the last) working=753MB largest_free=26MB free=219MB'

# A hung load, as Ember logged it on the Tampa stream PC (2026-12-03 01:01:44).
Reset-Run; Log 5 $stall; Test-LoadStall
Expect 'hung load' 1
if ($zips -ne 1) { throw 'logs not packed before the restart' }
Reset-Run; Log 7200 $stall; Test-LoadStall
Expect 'hung load in the last run''s log' 0
Reset-Run; foreach ($load in 1..4) { Log 5 $stall; Test-LoadStall }
Expect 'four hung loads in 15 min' 3
Reset-Run; $state.wanted = $false; Log 5 $stall; Test-LoadStall
Expect 'stopped by hand' 0
Reset-Run; Log 45 'Battle load: no first frame after 20 s'; Log 40 'Battle load: first frame after 25 s'; Test-LoadStall
Expect 'slow load that recovered' 0
# Past the cap, the stall's own low memory line does not restart it either
# while players are in the room.
Reset-Run; Log 5 $stall
if ($state.largestFree -ne 26) { throw "the stall line's memory not read: $($state.largestFree)" }
Reset-Run; foreach ($load in 1..4) { Log 5 $stall; $state.match = 'post-match'; Test-LoadStall; Log 5 $stall; Update-Rules }
Expect 'four hung loads, 26 MB, players in the room' 3
Reset-Run; foreach ($load in 1..3) { Log 5 $stall; Test-LoadStall }
Log 5 $stall; Empty-Room; Test-LoadStall; Update-Rules
Expect 'fourth hung load in an empty room: the memory rule restarts it' 4

# Low memory waits for an empty room: a restart opens a new room.
$memory = 'Process [battle_close]: private=712MB (+12MB since the last) working=666MB largest_free=96MB free=312MB'
Reset-Run; Log 5 $memory; $state.match = 'post-match'; Update-Rules
Expect 'low memory, 8 in the room' 0
Reset-Run; Log 5 $memory; Empty-Room; Update-Rules
Expect 'low memory, room empty 11 min' 1
Reset-Run; Log 7200 $memory; Empty-Room; Update-Rules
Expect 'low memory in the last run''s log' 0
Reset-Run; Log 5 $memory.Replace('largest_free=96MB', 'largest_free=128MB'); Empty-Room; Update-Rules
Expect 'memory above the limit' 0

# The 4 GB patch, on a small 32-bit exe header; Windows' own MapFileAndCheckSum
# checks the checksum it writes.
Add-Type @"
using System.Runtime.InteropServices;
public static class ImageHelp {
    [DllImport("imagehlp.dll", CharSet = CharSet.Unicode)] public static extern uint MapFileAndCheckSumW(string file, out uint header, out uint computed);
}
"@
$bytes = New-Object byte[] 0x401
$bytes[0] = 0x4D; $bytes[1] = 0x5A; $bytes[0x3C] = 0x80
[BitConverter]::GetBytes([uint32]0x4550).CopyTo($bytes, 0x80)
[BitConverter]::GetBytes([uint16]0x14C).CopyTo($bytes, 0x84)
[BitConverter]::GetBytes([uint16]0x102).CopyTo($bytes, 0x96)
[BitConverter]::GetBytes([uint16]0x10B).CopyTo($bytes, 0x98)
for ($i = 0x200; $i -lt $bytes.Length; $i++) { $bytes[$i] = [byte](($i * 7) % 256) }
$exe = Join-Path $work 'SSFIV.exe'
[IO.File]::WriteAllBytes($exe, $bytes)
if (Test-LargeAddressAware $exe) { throw 'fresh exe reads as patched' }
Set-LargeAddressAware $exe
if (-not (Test-LargeAddressAware $exe)) { throw 'patched exe reads as not patched' }
$patched = [IO.File]::ReadAllBytes($exe)
if ([BitConverter]::ToUInt16($patched, 0x96) -ne 0x122) { throw 'flags other than 0x20 changed' }
$header = 0; $computed = 0
if ([ImageHelp]::MapFileAndCheckSumW($exe, [ref]$header, [ref]$computed) -ne 0 -or $header -ne $computed -or $header -eq 0) { throw "checksum $header, Windows computes $computed" }
if ([Convert]::ToBase64String([IO.File]::ReadAllBytes("$exe.bak")) -ne [Convert]::ToBase64String($bytes)) { throw 'SSFIV.exe.bak is not the original' }
Set-LargeAddressAware $exe
if ([Convert]::ToBase64String([IO.File]::ReadAllBytes($exe)) -ne [Convert]::ToBase64String($patched)) { throw 'a second patch changed the exe' }
$text = Join-Path $work 'notes.exe'
Set-Content -LiteralPath $text -Value 'not a program'
$refused = try { Set-LargeAddressAware $text; $false } catch { $true }
if (-not $refused -or (Get-Content -LiteralPath $text) -ne 'not a program' -or (Test-Path "$text.laa-new") -or (Test-Path "$text.bak")) { throw 'a file that is not an exe was changed' }
Remove-Item -LiteralPath $work -Recurse -Force
Write-Output 'Stream host tests passed.'

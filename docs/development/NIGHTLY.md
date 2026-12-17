# Nightly builds

Nightly is the daily test build of SF4 Ember Netplay. It may break, and its
rooms work only with other Nightly players. FRaccie and other contributors
merge feature branches into `nightly`. After each Stable release, merge
`release` into `nightly`, then renumber: Nightly's CMake version stays ahead of
Stable, by a later patch of Stable's minor or by the next minor (after Stable
1.5.0, Nightly 1.5.1 or 1.6.x). The publisher enforces this. It fetches
`origin/release`, reads that branch's `CMakeLists.txt` and stops before building
unless Nightly has the same major version and is ahead in one of those two ways. If the ref or file cannot be read the run
fails closed, so `-Local` needs `origin/release` to be present already.

Nightly requires **PowerShell 7 or later** (`pwsh`). The publisher, importable
Nightly operations and both Nightly PowerShell tests declare `#Requires -Version 7`,
so Windows PowerShell 5.1 rejects them before any script code or fixture creation.

The Windows PC can schedule `scripts/publish-nightly.ps1` to prepare (not deploy) at 04:00 local time
from `C:\Users\Kate\Desktop\sf4\sf4-nightly`. The parent `build-target.json`
must select that checkout through `channels.nightly`:

```json
"channels": {
  "nightly": {
    "sourceDirectory": "sf4-nightly",
    "buildDirectory": "build/current",
    "installDirectory": "build/current/stage",
    "branch": "nightly",
    "githubRepo": "Confetti3/SF4-Ember-Netplay-Nightly",
    "emberService": "https://bridge-staging.embernetplay.link"
  }
}
```

`emberService` is Ember's own service for Nightly players (Ember ID, Linked
accounts, public rooms, points, friends): the staging bridge, so Nightly's
server features are tried there and never reach production's players.
`build-current.ps1` builds a checkout with its channel's `emberService` unless
`-EmberService` names another. Release preparation refuses
a `channels.nightly` without one, and packaging accepts only a build made for
exactly it. Only a channel may name one: the top-level (Stable) entry is
refused if it does, so Stable stays on production.

Use the channel-aware `Get-EmberBuildTarget` on `nightly` for the existing
build/package scripts. The publisher requires its returned `.channel` to be
`nightly`; merge the channel-aware `BuildEnvironment.ps1` change before running.

The job requires a clean checkout on `nightly` and skips while `SSFIV.exe`
runs. After fetching and fast-forwarding, it captures a clean HEAD and the
canonical source fingerprint. Build and packaged receipts must match that
snapshot, and cleanliness, HEAD and the fingerprint are checked once more just
before the release manifest is written. Unchanged published source skips preparation
unless forced. Labels use the CMake version and UTC date, for example
`1.2.0-nightly20261008`, with `.2`, `.3`, etc. for existing tags that day.
It runs the normal build and local tests, packages the full ZIP and installer
with SHA-256 sidecars. A Nightly build runs any failed CTest entry once more,
one at a time; if it then passes, the receipt lists it under
`testsPassedOnRerun` and the release notes name it. A second failure stops the
build on both channels. The build runs `build-current.ps1 -Symbols`, and a
receipt without Sidecar's Breakpad symbols stops the run before anything is packaged.
Publication has four phases: prepare the artifacts (including the symbol archive), verify
host staging and upload the symbols, verify and publish the GitHub draft, then finish retention.
It keeps the newest 14 matching Nightlies; unrelated releases are excluded
from both the changelog baseline and retention.
The Nightly repository must exist with **one initial commit on its default
branch** before the first publish; its tags name that branch and the release
notes' `Source:` line identifies the actual client source commit.

Prepare the [laptop and Windows tools](../release/LAPTOP_BUILD.md) and authenticate `gh` on Windows.
The laptop needs the [Linux room-host prerequisites](../../server/roomhost/README.md)
and `dump_syms` 2.3.9.
SSH alias `vps` must work with `BatchMode=yes`; `server1` is optional. If its
initial probe succeeds, server1 becomes a required destination for that run
and its retries.
The job builds both Linux binaries from the same committed source and stages
them under the lowercase SHA-256 of the staged `Sidecar.dll`. Each pair is
uploaded to a temporary sibling outside the scanned `builds` directory,
verified against both SHA-256 hashes, and renamed into place on the same
filesystem. An existing build ID is accepted only for identical bytes;
different or incomplete pairs are rejected without overwriting them. A staging
failure prevents public visibility. The confirmed deployment runs each selected host's installer
and verifies the installed pair. No separate SSH command is needed.

Register the task from PowerShell on the build PC (runs only while Kate is
logged on, without storing a password; no concurrent task instances):

```powershell
$checkout = 'C:\Users\Kate\Desktop\sf4\sf4-nightly'
$action = New-ScheduledTaskAction -Execute (Get-Command pwsh.exe).Source `
  -Argument "-NoProfile -File `"$checkout\scripts\publish-nightly.ps1`"" `
  -WorkingDirectory $checkout
$trigger = New-ScheduledTaskTrigger -Daily -At '04:00'
$principal = New-ScheduledTaskPrincipal -UserId ([System.Security.Principal.WindowsIdentity]::GetCurrent().Name) `
  -LogonType Interactive -RunLevel Limited
$settings = New-ScheduledTaskSettingsSet -MultipleInstances IgnoreNew
Register-ScheduledTask -TaskName 'SF4 Ember Nightly' -Action $action `
  -Trigger $trigger -Principal $principal -Settings $settings
```

Run by hand from the same checkout:

```powershell
Set-Location C:\Users\Kate\Desktop\sf4\sf4-nightly
pwsh -NoProfile -File ./scripts/publish-nightly.ps1 -WhatIf -Force
pwsh -NoProfile -File ./scripts/publish-nightly.ps1 -WhatIf -Local -Force
pwsh -NoProfile -File ./scripts/publish-nightly.ps1
```

Use the printed `pwsh -File D:\sf4-release\<label>\deploy.ps1` command to publish.
Add `-Check` to validate the prepared files without deploying. `-WhatIf` on preparation
builds and tests, but does not create a deployment command. `-Local` skips fetching and
fast-forwarding; the clean local commit is transferred directly to the laptop.
`-Force` permits an unchanged commit. `-SkipRoomHosts` omits the service kit.

A new run first asks GitHub's GraphQL API whether the Nightly repository exists
and has a default-branch commit. Absence is read from the response's JSON (a
`NOT_FOUND` error on the repository), never from error text; authentication,
network and any other failures are errors for every run. Under `-WhatIf`, a
missing or empty Nightly repository is logged and the run continues with no
previous Nightly and no remote tag-collision check. A repository with no
releases also uses `origin/release` for notes while checking any existing tags.
Without `-WhatIf`, a missing or empty repository is an error: create it with an
initial default-branch commit first. A dry run's planned tag is checked again
when publishing.

`release.json` in the versioned folder pins the label, source, stage script, hosts,
upload tokens, notes, symbols and assets. `deployment.json` records the next step.
Keep both files and the clean checkout until verification completes. Repeat the same
deployment command to resume with the original assets, even after a connection loss
during publication. A changed source, manifest or artifact stops deployment.

Each host destination gets its upload token when the pending record is built, so
the token is saved before any remote operation and stays recorded with the
pending work. Every staging attempt runs cleanup, prepare, upload and commit,
then cleanup again: the first cleanup removes whatever an interrupted attempt
left in that exact directory. If the final cleanup fails after a successful
commit, the run stops before publication and a retry repeats the staging.
Cleanup is idempotent and never sweeps other temporary directories.

The symbol archive is made once the package and installer have passed their
checks: the build's symbol store (`build/current/symbols`, which the next
`-Symbols` build replaces), a `symbols.json` with the channel, label, whole
build receipt and every file's SHA-256, and the `install-symbols.sh` that
installs it. It stays in the versioned folder as the release's lasting copy and is never a
release asset. The Symbols step runs after host staging and before the draft:
it unpacks the pinned archive, checks every file against `symbols.json` and
installs them through the same cleanup, prepare, scp, commit and cleanup
sequence as the room hosts (`Invoke-EmberStagedUpload`), into
`/var/lib/ember-reports/symbols` as katie. Installing is idempotent, so a
failed upload is simply repeated by the next run from the same archive, without
a rebuild; the release is not announced until it succeeds. The retry runs the
installer the archive carries. To upload an archive again by hand:
`pwsh -File scripts/upload-symbols.ps1 -Label <label> -OutDir D:\sf4-release\<label>` from the checkout that
published it; that runs the checkout's current `install-symbols.sh`, not the
archived copy, because the installer applies the store-wide lock, manifests and
Nightly prune and an old archive must not bring old rules back.

GitHub publication reads the release and its tag, takes the one step the
recorded release still needs (create the draft, remove an interrupted zero-byte
upload, upload a missing asset, or publish), then reads the release again. Every
read checks the notes, prerelease flag and asset hashes against the record. The
notes file is read and hash-checked once; the draft is created from that text
and later reads are compared with it. A
step that is still needed right after it ran stops the run instead of repeating.

Retention selects one plan per deployment and saves it to `nightly-cleanup.json` beside the manifest
(exact release IDs and tag-object hashes) before any deletion. Each target is
read, both identities are checked, one thing is deleted (the release by its
recorded ID, never by tag, then the tag), and it is read again; a target is
retired from the plan only once neither remains. A replaced release or a
repointed tag stops the run before anything of it is deleted, and so does a
deletion that the read-back does not show. Retries finish only the recorded
plan, even if a release has already disappeared; they do not sweep orphan tags,
and Nightlies that age out meanwhile wait for the next run. Deletion works only
from these identities and does not read the checkout. Preserve
both state files after failures. A local file lock prevents concurrent publishers.

The [shared deployment workflow](../release/LAPTOP_BUILD.md) keeps the Nightly
assets repository separate from Stable and pushes source to `nightly`, never `release`.
Focused tests use isolated fixtures for both channels, checking ordering and interrupted uploads.
The optional Bash checks use inert files in a temporary directory.
The default test set runs them as the CTest entries `NightlyPublication` and `NightlyPaths` (beside `BuildProvenance` and `PackageFiles`); by hand they are:

```powershell
pwsh -NoProfile -File ./scripts/test-nightly-publication.ps1
pwsh -NoProfile -File ./scripts/test-nightly-paths.ps1 -BashPath 'C:\Program Files\Git\bin\bash.exe'
```

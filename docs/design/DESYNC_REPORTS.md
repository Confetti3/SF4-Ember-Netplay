# Desync reports

A netplay desync's report reaches Bugsink the way SFV Ember's have since 2026-11-09: the game writes it down as the
desync is found, the launcher sends it to the report intake (`server/ember-reports`, `embernetplay.link/report/v1`)
as a "problem" report, and the intake files it in Bugsink. This note says which parts are the library's and which are
each product's, and why the library took them (2026-12-05).

## Why the library holds it

SFV Ember built the pipeline inside its own repository (`src/ember/DesyncReport`, `DesyncReporter`,
`launcher/DesyncCourier`, `launcher/ReportsDefault`). SFxT Ember needs the same pipeline: its desyncs (12-04) never
reached Bugsink, because it had no report path at all. Copying SFV's files into SFxT would leave two couriers, two spool
formats and two readings of the intake's answer to keep in step. Everything in them that does not know the game moves
here; each product keeps only what its game knows.

SF4 Ember is unchanged: its own build compiles the new files for their unit test only (`DesyncCourierTest`). The two
small changes to files SF4 builds are refactors with no change in behaviour, proven by their existing tests
(`ProblemReportTest`, `ApplicationServicesTest`): the intake's answer is read once, by `ProblemReport`'s
`ReadIntakeAnswer` (result, status, report id, the record's reason), and `SettleRecord` settles the record of sent
reports from it, for the report workflow and the desync courier alike; each then decides only what the answer means to
it (the workflow: what the player is shown; the courier: `VerdictOf`, what becomes of the file). What a report reads
from the PC and the settings (`ReportBoundary`, `WindowsVersion`, `CollectIdentity`, `ReportsOn`, `TurnReportsOn`) is
`ReportFacts`, its own file, moved unchanged out of `ReportWorkflow.cxx`: the courier and `ReportsDefault` use the
same code as the workflow, and a launcher that links them does not link the workflow, which prepares reports from the
install's files (install paths, the package hash). SF4 builds `ReportFacts.cxx` in `sf4e_app_services` beside
`ReportWorkflow.cxx`, and `ReportWorkflow.hxx` includes its header, so SF4's callers are unchanged.

## The parts

| Library (`src/platform`) | What it does |
|---|---|
| `DesyncReport` | The title, the report's log, the spool file's JSON, how an intake answer is read. Pure. |
| `DesyncSpool` | The spool folder (`<settings>\desync-reports\*.desync.json`), its limit of 8, the atomic write. |
| `DesyncCourier` | The launcher's thread that sends the waiting files (see its header for the rules). |
| `DesyncWriter` | The game's thread that writes a found desync down: the reports gate, the game module's hash for the build id, the game log's tail, `WriteSpool`. |
| `ReportsDefault` | `TurnReportsOnOnce`: a product that sends problem reports by default turns the setting on once. |
| `ReportFacts` | The Send problem reports setting, the names redaction removes, the Windows version, the boundary. |

| Each product | What it supplies |
|---|---|
| Its name in the title | `Title("SFxT", ...)`, `Title("SFV", ...)` |
| The match's id | Whatever pairs both players' reports: SFxT's is `<room epoch>-<table>-<generation>.<game>.<round>` |
| The comment's body | Fighters, the checkpoint and its hashes, the session's numbers: what its game knows |
| Detail lines | SFV: the checkpoint's region hashes. SFxT: none yet (its checkpoints exchange the overall hash only) |
| The report it hands the writer | Where the desync is found (the verifier): who saw it, the match id, the comment (made once the build id is read), any detail lines; and once, its version, revision and game log (`WriterSetup`) |
| The courier's start | Its launcher: `IntakeSetup(settings, channel, log)`, `DesyncCourier::Start`, `Settle` as the game ends |
| Its marker | The launcher settings key that records the one-time default (`sfxtProblemReportsOnByDefault`) |

The report's one log is the product's game log (`ProductIdentity::gameLog`), the only name the report checks allow
besides the launcher's, crash record's and helper's. The intake takes each product's four names
(`intake.rs`: `PRODUCTS`, one `ProductLogs` line each); until the intake that knows a product's names is
deployed, its reports arrive without the log (the courier sends them once more without it), comment only.

## The title

Bugsink groups problem reports by the message's first line, so it is fixed per desync:

    SFxT desync: build <first 12 digits of the sidecar's SHA-256> match <match id>
    SFxT desync seen by a watcher: build ... match ...
    SFxT desync (test): build ... match ...

Both players' reports of one desync carry the same match id, so they land in one issue. The test form is a developer's
forced desync's (SFxT's `SFXT_DEV_DESYNC`, lab builds only), so a test never mixes with a field report.

## Rate and consent

One report per desync per battle (the verifier reports its first mismatch only), at most 8 waiting, none older than a
week sent, and at most `AutomaticPerDay` (3) automatic reports a day, shared with crash reports, through the record of
sent reports. Nothing is written or sent while Send problem reports is off. SFV and SFxT turn it on once by default;
the player can turn it off in Settings, Problem reports, and the next launcher deletes any report still waiting.
A report carries what SFV's does: no names (the log's tail is redacted of the player's names and every secret
`RedactLine` knows), no addresses.

## SFV Ember's adoption, later

SFV keeps its own copy until its next release that takes library changes. Then:

1. `src/ember/DesyncReport` keeps `Facts`, `Comment` and `RegionLines`, calls `desync::Title("SFV", ...)` and
   `FitComment`, and drops `Spooled`, `SpoolJson`, `ParseSpool`, `Record`, `TailLines` and `Judge` for the library's.
2. `DesyncReporter` keeps its gathering and hands `DesyncWriter::Submit` the report (the region lines as `Found::detail`);
   its writer thread, build id hash and log tail go.
3. `launcher/DesyncCourier` becomes `DesyncCourier(IntakeSetup(...))` with spdlog as its log.
4. `launcher/ReportsDefault` becomes `TurnReportsOnOnce(settings, "sfvProblemReportsOnByDefault")`.

The spool file's schema is 2 here (SFV's own is 1, with `region_lines` for `detail`): at the switch, SFV reports still
waiting in the old form are deleted unread, at most 8 and at most a week old. SFV's title has no match id today; adding
one groups both players' reports, as SFxT's do.

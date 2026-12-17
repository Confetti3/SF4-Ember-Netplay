#pragma once
// The game under Ember's runtime. The runtime reaches the game only through
// these interfaces: where the game is, its battle and rollback session, its
// controllers, where Ember's settings are saved, and the game-side services
// (Steam, music, Training, replays). The battle hooks call back the other way
// through sf4e__RuntimeEvents.hxx.
//
// Each game defines Game() once, in its own source (SF4's is
// sf4e__Sf4Game.cxx), as GameCatalog.hxx's Catalog() is: the runtime's tests
// run against the game's own definition, and a binary without one fails to
// link instead of running without a game.
//
// Some types here are still SF4's own: the fighter availability and installed
// content (the catalog reaches them in step 5 of EMBER_LIBRARY.md), and the
// pad layer, Training and replay types, which live in the headers named below
// until the library moves out (step 9).

#include <array>
#include <cstddef>
#include "../common/StageChoice.hxx"
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../common/ControllerView.hxx"
#include "../common/SeatPayload.hxx"
#include "../common/SelectionPick.hxx"
#include "../common/SettingsFeatures.hxx"
#include "../common/TrainingFeatures.hxx"
#include "../common/GamePing.hxx"
#include "../common/InputDelay.hxx"
#include "../common/MatchSide.hxx"
#include "../common/MatchResult.hxx"
#include "../common/MenuButtons.hxx"
#include "../common/MusicPlan.hxx"
#include "../common/MusicRequest.hxx"
#include "../common/NoticeSeverity.hxx"
#include "../common/RollbackHud.hxx"
#include "../common/SteamId.hxx"
#include "../netplay/InputAssignment.hxx"
#include "../netplay/PlayerPreferences.hxx"
#include "../netplay/SessionController.hxx"
#include "../platform/ReplayFiles.hxx"
#include "../training/TrainingRuntime.hxx"
#include "sf4e__Gamepads.hxx"
#include "sf4e__ReplayPlayback.hxx"
#include "sf4e__ReplayStore.hxx"

namespace ember { namespace game {

// What this game offers the player. Each flag closes the places the runtime
// offers its feature, named below; the services below stay callable either way.
// Every flag is off until the game sets it, by name.
struct Capabilities {
    // Training from Home or a room: RuntimeGates::canTrain and every Training
    // request (NetplayFacade::TrainingHolds), so Training::Request is never called.
    bool training = false;
    bool replays = false;        // playing replays from the Replays screen (the snapshot's replays.ready)
    // What the Replays screen offers of a replay beyond watching it, keeping
    // it and showing its file, each with `replays`: the game's own replay
    // list (Add to the game, Open the Battle Log), a video of it (Export
    // video, its tab and a set's videos), the frame meter over it (Watch
    // with frame meter, and the playback strip's meter) and its inputs and
    // stats (the Inputs row).
    bool replayGameList = false;
    bool replayVideo = false;
    bool replayPlaylist = false; // Correlated watch completions and batch video export.
    bool replayMeter = false;
    bool replayInputs = false;
    // What the replay player offers beyond the transport while a replay plays
    // (replaytransport::Offer, ReplayOffer below): the seeks, a fighter taken
    // over, and Stop watching on View and Esc for a game with no pause menu of
    // its own over its replays; the meter is replayMeter's and the input lanes
    // (LT, F9) replayInputs'.
    bool replaySeek = false;
    bool replayTakeover = false;
    bool replayStop = false;
    // The public replay archive of the game's bridge (its archive_list and
    // archive_fetch): Replays' Archive tab, a profile's archived Sets list and
    // watching an archived game (ShellView::offersArchive).
    bool archive = false;
    // Watching a table's games: a room's Watch action, a tournament match's
    // watch and its observer join, and the entry of any game this PC would
    // only watch (queued or watching), which it sits out.
    bool spectators = false;
    // Time the game may still stream its result scenes after the room has
    // committed the winner, before the spectator's ordinary close allowance.
    std::uint32_t spectatorOutroMs = 0;
    bool padSetup = false;       // the pad wizard (a pad's Setup request)
    // The player chooses the gameplay device (Change controller, Use keyboard,
    // the saved device restored at start). Off, the game's battle plays the
    // device the game names (Input::MenuDevice): the runtime takes that one,
    // never captures or saves another, and drops a request to choose.
    bool gameplayDeviceChoice = false;
    bool steamProfile = false;   // opening a member's Steam profile (the OpenSteamProfile service)
    bool customContent = false;  // installed custom costumes, colours and stages (InstalledContent)
    // The game can draw a fighter small on screen (selection::Pick::size 1):
    // a private room's host is offered the Tiny fighters allowed rule
    // (room::Snapshot::tinyFighters) and a player the game's Size choice. SF4 has no such size.
    bool tinyFighters = false;
    // The game can end a decided match's winner scenes on a request both copies
    // make alike: its rooms offer the Skip winner scenes rule
    // (room::Snapshot::skipScenes, on by default) and its host can change it.
    // SF4 has no such scenes to skip, so it never offers or reads the rule.
    bool skipScenes = false;
    // The game's rooms offer the Banned stages rule (room::Snapshot::bannedStages):
    // its host picks stages P1 may not choose, and P1's Ready sends a banned
    // one as GameState::TrainingStage. The game lists the stages through
    // GameState::BannableStages. SF4 has no such rule and never offers or reads it.
    bool bannedStages = false;
    // Ember's frame meter over a match: Settings' Match frame meter row,
    // which a game without the meter does not offer.
    bool frameMeter = false;
    // Ember's hitbox viewer over the game's Training, switched from Training
    // select's Hitboxes row (ShellView::offersHitboxes; the game keeps the
    // choice, ShellGame::ShowHitboxes) and drawn with ui/HitboxOverlay from
    // the game's own box view. SF4 leaves it off: its Training lab's Hitboxes
    // page holds the same switch and its parts (TrainingPanel), and its
    // Training select stays as it was.
    bool hitboxes = false;
    // Ember's music player over the game's own music (docs/design/MUSIC_PLAYER.md):
    // Settings' Music settings row and Home's music shortcut (ShellView::offersMusic),
    // and the Training lab's Music page, which the overlay hands the player
    // (ui::DrawTrainingFlyout). The player itself is Adapter::music, and the
    // tracks music::Tracks(); a game without it hands NoMusic and no tracks.
    bool music = false;
    // The game features whose Settings rows only some games have
    // (SettingsFeatures.hxx): a game without one is not offered its rows.
    SettingsFeatures settingsFeatures;
    // What the Training lab's controls and HUD offer over the game's Training
    // battle (TrainingFeatures.hxx); the overlay that draws them hands this on
    // (ui::SetTrainingFeatures).
    TrainingFeatures trainingFeatures;
};

// Where the game is. Game thread.
class GameState {
public:
    // The build id rooms match on: players with different builds do not meet.
    virtual const std::string& BuildId() const = 0;
    // The game's own menu is in front, ready for a match to start from it.
    // Asked only once the game has said its screens are up
    // (NotifyRuntimeEventSystemReady).
    virtual bool MainMenuInFront() const = 0;
    // The game's screen in front, by name, for logs and the self-test; empty
    // while it is changing or before the game's screens are up.
    virtual std::string ForegroundScreen() const = 0;
    // The game's own language, which the interface's Automatic language
    // follows: a code as ResolveLocale reads it (Localization.hxx), or empty
    // when the game's language is unknown. Asked once, as the runtime starts.
    virtual std::string Language() const = 0;
    // What the player has unlocked of a fighter. Only the game's own code reads
    // it: its catalog's fighterLocked and availablePick, and its select screen.
    virtual sf4e::selection::Availability FighterAvailability(int fighter) const = 0;
    // The payload the room carries beside the player's pick `pick`
    // (docs/design/SEAT_PAYLOAD.md): the game's own bytes, exactly its
    // catalog's seatPayloadBytes, from what the player has now (SFxT: the
    // custom colours the pick names, from the save). Asked each time the
    // runtime sends the player's pick (a Ready, a Random roll shown) and over
    // the WIN for a Rematch, so a change made while seated and not Ready goes
    // with the next Ready. Kept cheap: while a Rematch waits over the WIN it is
    // asked every frame. A game whose catalog declares none returns none.
    virtual sf4e::selection::SeatPayload SeatPayloadFor(const sf4e::selection::Pick& /*pick*/) const { return {}; }
    // The valid stage ids of this build that this copy cannot load, sorted
    // and unique: none for a game whose installs never differ (SF4's). Fixed
    // for the process's life. The room carries them with this member
    // (room::MemberProfile::missingStages), so no table starts a game on a
    // stage one of its fighters lacks, and the runtime's unavailableStages
    // starts from them.
    virtual std::vector<std::int64_t> MissingStages() const { return {}; }
    // For the room's Banned stages rule (Capabilities::bannedStages): the stages
    // its host may ban, in the order the game lists them, each with the name a
    // screen shows; and the stage that stands in for a banned choice (and for
    // Random when every stage is banned), -1 where there is none.
    virtual std::vector<sf4e::StageChoice> BannableStages() const { return {}; }
    virtual std::int64_t TrainingStage() const { return -1; }
    // A random number from the game's own generator.
    virtual std::uint32_t Random() = 0;
    // The announcer's challenger call at `volume` of the game's voice volume;
    // false while the game's sound is not up.
    virtual bool PlayChallengerCall(float volume) = 0;
    // Closes the game (an update is installing).
    virtual void CloseGame() = 0;
protected:
    ~GameState() = default;
};

// What the HUD and the status line read of a live rollback session.
struct LinkSample {
    bool connectionWarning = false;
    bool predictionStalled = false;
    // Until the peer is dropped, or -1 while it is not about to be.
    int disconnectCountdownMs = -1;
    int pingMs = -1;
    int appliedDelay = -1;
    bool ownDelays = false;
    bool spectator = false;
    int spectatorBacklog = -1;
    // This PC plays a fighter in the session (not a spectator's stream).
    bool localFighter = false;
    // Each fighter's own link, in the match's seat order (CaptureMatchSeats), where the game hears each one apart (a
    // table of pairs' mesh); left as they are by a game whose one link is pingMs.
    sf4e::SeatLink seats[sf4e::MaxMatchSeats];
};

// Why the game cannot take a room's match (Battle::Entry). The runtime words
// the notice: the game names the reason, and only the game knows it.
enum class EntryRefusal : std::uint8_t {
    // Its fighters or settings are not ones the game plays
    // (runtime.unsupported_match). What a refusal that names no other gives.
    UnsupportedMatch,
    // Its stage is not one of the game's (runtime.unsupported_stage).
    UnsupportedStage,
    // Its stage is the game's, but this copy has not installed it
    // (runtime.stage_not_installed; a watcher's runtime.spectator_stage_missing).
    StageNotInstalled,
};

// The game's battle and its rollback session. Game thread.
//
// A room match reaches the battle in two steps (EMBER_LIBRARY.md §6, #7):
// Enter starts the battle from the room's match, and the battle, once loaded,
// asks the runtime for its ports and starts the rollback session itself
// (RuntimeEvents: GetRuntimeMatchEndpoints, ReleaseRuntimePortToGgpo). The
// room client the runtime builds tells the battle when every member's battle
// has loaded.
class Battle {
public:
    // What Enter did with the room's match. Deferred: not yet (no opponent,
    // or away from the main menu). Rejected: the match is one the game cannot
    // take, for `refusal`; nothing of it was written, and the runtime leaves
    // the game and tells the player why. `refusal` means nothing otherwise.
    struct Entry {
        enum class Outcome { Deferred, Entered, Rejected };
        Outcome outcome;
        EntryRefusal refusal;
        static Entry Deferred() { return {Outcome::Deferred, EntryRefusal::UnsupportedMatch}; }
        static Entry Entered() { return {Outcome::Entered, EntryRefusal::UnsupportedMatch}; }
        static Entry Rejected(EntryRefusal why = EntryRefusal::UnsupportedMatch) { return {Outcome::Rejected, why}; }
    };
    // The room's granted match. Its facts are still read from the room client
    // (SessionClient's lobby and match data) until the wire is the library's.
    virtual Entry Enter() = 0;
    virtual void OnSessionSynced() = 0;
    // Drops what an entry armed for the next battle, so no later battle
    // plays the match's seed or rules.
    virtual void DropNextBattle() = 0;

    // A rollback session is live: a game is played, or its finished
    // session still streams to spectators.
    virtual bool Live() const = 0;
    // Retires the session quietly; `label` is for diagnostics.
    virtual void Retire(const char* label) = 0;
    // Aborts a live session with a notice for the player. `left`: the player
    // left the game, which is no failure of this PC's.
    virtual void Abort(const char* reason, sf4e::NoticeSeverity severity, bool left) = 0;
    // The live session met an error it cannot go on from; the battle leaves.
    virtual void Fail() = 0;

    // The game's result, while the battle holds it for the post-match prompt.
    virtual bool ResultHeld() const = 0;
    // The WIN or DRAW screen is up.
    virtual bool ResultScreenShown() const = 0;
    virtual sf4e::room::MatchResult GameResult() const = 0;
    // Both players' rematch choices as the battle's input carries them.
    virtual unsigned RematchChoices() const = 0;
    // The players who declined the rematch over the WIN, as the battle's
    // input carries it (bit 1 = P1, 2 = P2), from the frame the battle
    // decided on until the next WIN or battle: a decline ends the WIN at once.
    // 0 where the input carries no decline (SF4's).
    virtual unsigned RematchDeclines() const = 0;
    virtual unsigned GamesPlayedInPlace() const = 0;

    // Read while Live().
    virtual LinkSample Sample() const = 0;
    // Sample's disconnectCountdownMs alone, for a caller that needs only it.
    virtual int DisconnectCountdownMs() const = 0;
    virtual unsigned RecentRollbackFrames() const = 0;
    // The game's pings, for the delay advice after it.
    virtual sf4e::GamePing::Summary PingSummary() const = 0;
    // The session's rollbacks (RollbackHud::Session), which the runtime logs
    // as the match ends. Asked with the pings, before the session is reset.
    virtual sf4e::RollbackHud::Totals RollbackTotals() const = 0;
    virtual void PollTelemetry() = 0;
    virtual void ResetPacing() = 0;

    // A finished session kept open so its spectators can finish.
    virtual std::size_t SpectatorStreams() const = 0;
    virtual bool DrainingSpectators() const = 0;
    virtual void SetDrainingSpectators(bool draining) = 0;
    // The frames a spectator's session has received and not played yet;
    // false when the session cannot tell.
    virtual bool SpectatorBacklog(int& frames) const = 0;

    // The desync check: the frame its confirmed state is held at, and
    // dropping its snapshots and checkpoints.
    virtual int VerificationHeldAt() const = 0;
    virtual void ClearVerification() = 0;
protected:
    ~Battle() = default;
};

// The game's controllers. Game thread.
class Input {
public:
    // The game's pads and the keyboard. The keyboard row's buttons cost a
    // full key scan, which `scanKeyboard` asks for (ScanKeyboard adds it later).
    virtual std::vector<sf4e::input::Device> ReadDevices(bool scanKeyboard = true) = 0;
    virtual void ScanKeyboard(std::vector<sf4e::input::Device>& devices) = 0;
    // The device the game's menu follows.
    virtual sf4e::input::Device MenuDevice(const std::vector<sf4e::input::Device>& devices) = 0;
    virtual void LogInventory(const std::vector<sf4e::input::Device>& devices) = 0;
    // Gives a fighter's side to a device, or takes it back.
    virtual bool AssignToSide(const sf4e::input::Device& device, int side, bool fight) = 0;
    virtual void ReleaseFromSide(int side) = 0;
    virtual bool ReadAssignedInput(const sf4e::input::Device& device, int side, unsigned& mapped, unsigned& raw) = 0;
    // A device's buttons as the game's menu reads them. The keyboard has none: its keys reach the menu as window messages.
    virtual bool ReadController(int deviceType, int deviceIndex, unsigned& held, unsigned* physical) = 0;
    virtual sf4e::input::MenuButtons MenuButtons(int deviceType, int deviceIndex) = 0;
    // The pad Ember's menu also reads while the keyboard is the gameplay device, so a pad press takes the menu back where
    // the device is not chosen again (only the main menu chooses it: CaptureMenuInput). None by default: a game whose
    // player picks the device (Capabilities::gameplayDeviceChoice) has the menu follow that choice alone.
    virtual std::optional<sf4e::input::Device> PadBesideKeyboard() { return std::nullopt; }
    // The controllers DirectInput reports, for the pad hints.
    virtual std::vector<sf4e::gamepads::NativeController> NativeControllers() = 0;
    // Ember's menu holds the pads now.
    virtual bool MenuTakesPads() = 0;

    // Ember's pad layer: its pads, the pad wizard and the button layouts.
    virtual sf4e::Gamepads::LayerFrame ReadPadLayer() = 0;
    virtual std::optional<sf4e::gamepads::Identity> PadInSlot(int slot) = 0;
    virtual sf4e::gamepads::PromptBrand BrandForDevice(int deviceType, int slot) = 0;
    virtual void SetLayouts(std::vector<sf4e::gamepads::StoredLayout> layouts) = 0;
    virtual void SetupPrompt(const sf4e::gamepads::Identity& identity) = 0;
    virtual void BeginSetup(const sf4e::gamepads::Identity& identity, unsigned padId) = 0;
    virtual void ControlSetup(sf4e::gamepads::SetupCommand command, int step) = 0;
    virtual std::optional<std::string> SaveSetup() = 0;
protected:
    ~Input() = default;
};

// Where Ember's settings are saved. Every game has one, so it is an interface,
// not a capability. Game thread; the game's one writer saves off it.
class Preferences {
public:
    struct Device { int type; int index; std::optional<sf4e::gamepads::Identity> identity; };
    // The gameplay device the settings name, read every tick.
    virtual Device SavedGameplayDevice() = 0;
    virtual std::optional<sf4e::gamepads::Identity> SavedDeviceIdentity() = 0;
    virtual bool SaveGameplayDevice(int type, int index, const std::optional<sf4e::gamepads::Identity>& identity) = 0;
    // Save queues the preferences; Queue also gives the revision Saved
    // answers for.
    virtual bool Save(const sf4e::netplay::PlayerPreferences& preferences) = 0;
    virtual std::uint64_t Queue(const sf4e::netplay::PlayerPreferences& preferences) = 0;
    virtual bool Saved(std::uint64_t revision) = 0;
    virtual bool Pending() = 0;
    virtual std::string Error() = 0;
protected:
    ~Preferences() = default;
};

// The game-side services the runtime drives. Game thread.
class Services {
public:
    virtual sf4e::SteamId LocalSteamId() = 0;
    virtual bool SteamOverlayAvailable() = 0;
    virtual bool OpenSteamProfile(const sf4e::SteamId& id) = 0;
    // The account's ticket for this game, which a service checks to know the
    // account owns it (docs/design/STEAM_PROOF.md); empty when Steam gave none.
    // Never logged: it names the account and its addresses.
    virtual std::vector<std::uint8_t> SteamSessionTicket() = 0;
    // Optional, local continuity hint for a public room request, scoped to
    // this service. Not a Steam ID, an ownership ticket or a profile link.
    virtual std::string SteamRoomKey(const std::string&) { return {}; }
    // A sound that reaches a player who is away from the game window.
    virtual void AnnounceAway(bool sound, int volumePercent, const char* what) = 0;
    virtual sf4e::selection::InstalledContentPtr InstalledContent() = 0;
    // Lines the game's log sink dropped, for the diagnostics a problem report carries.
    virtual unsigned long long LogLinesDropped() = 0;
    // The in-game self-test (a development build's): whether one runs, its
    // tick, and its hand on a fighter's input.
    virtual bool SelfTestRunning() = 0;
    virtual void SelfTestTick(bool atMainMenu, const std::string& screen) = 0;
    virtual void SelfTestInput(int side, unsigned& mapped, unsigned& raw) = 0;
protected:
    ~Services() = default;
};

// Offline Training, and the Training call from a room. Game thread.
class Training {
public:
    // Leaves the main menu for Training, for the room session `made`.
    virtual void Request(const sf4e::netplay::Generation& made) = 0;
    virtual bool ControlsAvailable() = 0;
    virtual bool MatchPracticeActive() = 0;
    virtual sf4e::training::Place ReadPlace() = 0;
    virtual void SetCall(const sf4e::training::CallControl& call) = 0;
    virtual void StopCapture() = 0;
protected:
    ~Training() = default;
};

// The replay archive, its playback and its export. Game thread, except where
// a method says otherwise.
class Replays {
public:
    virtual bool Ready() = 0;
    virtual const sf4e::replaystore::Status& Status() = 0;
    virtual void Start(const sf4e::replay::Request& request, bool atMainMenu, bool noRoom) = 0;
    virtual void Tick(bool atMainMenu, bool noRoom) = 0;
    virtual void TickPlayback(int deviceType, int deviceIndex, bool connected) = 0;
    virtual const sf4e::replaytransport::View& Playback() = 0;
    virtual std::shared_ptr<const sf4e::replaylane::Lanes> PlaybackLanes() = 0;

    // The archive's folder, which the Replays screen opens; empty when there
    // is none. Asked once, as the runtime starts.
    virtual std::filesystem::path ArchivePath() = 0;
    // The archive's listing and the Replays screen's entry, which the game
    // makes off the game thread. Any thread asks and reads: the shell's host
    // asks for what its screen shows. The latest listing is null before the
    // first, and the latest detail empty before any.
    virtual void WantListing() = 0;
    virtual std::shared_ptr<const std::vector<sf4e::platform::replays::ArchivedReplay>> LatestListing() = 0;
    virtual void WantDetail(const std::string& file, std::uint64_t revision) = 0;
    virtual sf4e::replayinputs::DetailCompletion LatestDetail() = 0;
    // Ends the listing and waits for one in progress; once, as the runtime stops.
    virtual void StopListing() = 0;
    // The player's mark on a replay, and a tournament's sharing: its set's
    // bridge or the replay archive has it, or the set is closed to it.
    virtual void MarkKept(const std::filesystem::path& file, bool kept) = 0;
    virtual void MarkSent(const std::filesystem::path& file) = 0;
    virtual void MarkSetClosed(const std::filesystem::path& file) = 0;
    // Where a set's pack is saved (empty when it cannot be), and taking a
    // file the player handed over (a set pack, or one replay in a form the
    // game reads) into the archive: how many games the archive now holds of
    // it, 0 for a file it cannot take.
    virtual std::filesystem::path SetPackPath(const std::string& matchId) = 0;
    virtual std::size_t ImportReplayFile(const std::filesystem::path& file) = 0;
    // The public archive's games downloaded to watch (Capabilities::archive):
    // where one is kept by its digest (empty when it cannot be), clearing
    // the others while one is fetched, and clearing them all as the runtime starts.
    virtual std::filesystem::path ArchiveWatchPath(const std::string& digest) = 0;
    virtual void PruneArchiveWatching(const std::filesystem::path& keep) = 0;
    virtual void ClearArchiveWatching() = 0;
protected:
    ~Replays() = default;
};

// The game's in-game themes: theme folders that replace the game's own
// screens, sounds and battle HUD (SettingsFeatures::gameThemes, Settings >
// Interface > In-game themes). Game thread. A game without them hands
// NoThemes (sf4e__AbsentGameFeatures.hxx): no theme is ever found.
class Themes {
public:
    // Finds the themes, as the runtime starts.
    virtual void Start() = 0;
    // Each runtime tick: what the game needs done for its themes.
    virtual void Tick() = 0;
    // Start-up, before Use: the picks the game closed on while loading them
    // are put back to the game's own (TurnedOff lists them until told).
    virtual void TurnOff(std::array<std::string, sf4e::netplay::GameThemePartCount>& picks) = 0;
    virtual const std::vector<sf4e::netplay::GameThemeTurnedOff>& TurnedOff() = 0;
    virtual void TurnedOffTold() = 0;
    // The themes found with a part, and what Settings says of one.
    virtual const std::vector<std::string>& Names(sf4e::netplay::GameThemePart part) = 0;
    virtual sf4e::netplay::GameThemeNote Note(sf4e::netplay::GameThemePart part, const std::string& theme) = 0;
    // Uses each part's picked theme (empty: the game's own).
    virtual void Use(const std::array<std::string, sf4e::netplay::GameThemePartCount>& picks) = 0;
protected:
    ~Themes() = default;
};

// The music player (docs/design/MUSIC_PLAYER.md): the game plays the player's
// music choices, at its menus and in its battles. Game thread, except Read. A
// game without one hands NoMusic (sf4e__AbsentGameFeatures.hxx): its status
// says none of it works.
class Music {
public:
    // The saved choices, once as the runtime starts, before the main menu.
    virtual void Start(const sf4e::music::Choices& choices) = 0;
    // The choices again, each time they change after that: saved, or read late.
    virtual void Use(const sf4e::music::Choices& choices) = 0;
    // One of the player's buttons, a track to play next, the game's music volume.
    virtual void Press(sf4e::music::Button button) = 0;
    virtual void PlayNext(const sf4e::music::PlayNext& next) = 0;
    virtual void SetVolume(const sf4e::music::Volume& volume) = 0;
    // Each runtime tick. `noPeer`: no rollback peer and no watched match share
    // the battle, so its track can change at once.
    virtual void Tick(bool atMainMenu, bool noPeer) = 0;
    // What it plays and can do, for the screens. Any thread.
    virtual sf4e::music::Status Read() = 0;
protected:
    ~Music() = default;
};

struct Adapter {
    Capabilities caps;
    // Where Auto's recommendation steps up a frame by round trip
    // (InputDelay.hxx): the rollback each delay leaves at a round trip, and
    // how much of it the game's players see, are the game's own.
    sf4e::InputDelayBands delayBands;
    GameState& state;
    Battle& battle;
    Input& input;
    Preferences& preferences;
    Services& services;
    Training& training;
    Replays& replays;
    Themes& themes;
    Music& music;
};

const Adapter& Game();

// What the game's replay player offers, as its playback publishes it with
// every replaytransport::View.
inline sf4e::replaytransport::Offer ReplayOffer(const Capabilities& caps) {
    sf4e::replaytransport::Offer offer;
    offer.inputs = caps.replayInputs; offer.seek = caps.replaySeek; offer.takeover = caps.replayTakeover;
    offer.meter = caps.replayMeter; offer.stop = caps.replayStop;
    return offer;
}

} } // namespace ember::game

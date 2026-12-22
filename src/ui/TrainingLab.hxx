#pragma once
#include "TrainingPanel.hxx"
#include "GameMenu.hxx"
#include "../common/FighterCatalog.hxx"
#include "../training/ComboCheck.hxx"
#include "../training/PracticeSettings.hxx"
#include <array>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

// The Training lab's own state behind the menu (TrainingLab.cxx): what
// training.json keeps, the notices of the last command, the position keys and
// the recording library. On the overlay thread only, except TrainingShortcuts.
#include "../common/TrainingShortcutFlags.hxx"
namespace sf4e { namespace ui { namespace training_lab {
// What the lab keeps between battles. It owns no game state, so it works on
// the overlay thread alone.
struct Lab {
    std::filesystem::path directory;
    bool loaded=false, failed=false;
    // What the last command did, and when, so the HUD can let it fade. The
    // clock is read wherever the notice is (UiClock: a device reset restarts ImGui's).
    std::string notice; double noticeAt=0; UiClock clock;
    // What the dummy does by itself, and the keys that reset and save the
    // position as offsets from F1 (-1 unbound): the player's, kept in training.json.
    training::ReplyPlans plans;
    // The reply's slots; slotAt is the one the move list is open for, and
    // lit, for each of its rows (Pickables), the chip lit: [0] the strength, [1]
    // the way the charge row under a charge move holds it; the first until stepped.
    training::ReplySlots slots; int slotAt=0; std::vector<std::array<int,2>> lit;
    // How a recording starts (RecordingStart.hxx).
    training::RecordingStart recording;
    // How the frame meter is drawn (the Frame data page's two options).
    training::MeterOptions meter;
    std::array<int,2> keys{{1,10}};
    // Combo check's choices (training/ComboCheck.hxx); every fighter at first.
    training::combo_check::Settings check=[]{
        training::combo_check::Settings settings;
        settings.fighters.assign(std::begin(selection::RosterDisplayOrder),std::end(selection::RosterDisplayOrder));
        return settings;
    }();
    // The tab the controls open on: the one last used (training_rows::Tabs), kept in training.json.
    std::string tab="basic";
    // Shortcut Settings' On/Off flags (training.json "shortcuts"). padBack: the
    // pad's Back, a tap resets and a hold saves (TrainingPad.hxx); Off leaves
    // Back to the game, for a plink on a button that also sends Back.
    input::ShortcutFlags flags;
    // Whether the game's music hook is on (ultra_music::Available); off greys Ultra music.
    bool ultraMusicAvailable=true;
    // The save or reset sent last, told only once the game says it was done.
    std::uint64_t position=0,positionGeneration=0; bool positionSave=false;
};
Lab& State();
// training.json, once the directory is known; anything unreadable keeps its default.
void Load();
void Save();
// The three reversals into the game, their typed replies made into input for either facing.
bool SendPlan(const training::View& view, const TrainingSubmit& submit);
// How a recording starts, into the game; false, and said, when it was refused.
bool SendRecordingStart(const training::View& view, const TrainingSubmit& submit);
// What the last command did, for the HUD and the menu's description line.
void Notice(std::string text, bool failed = false);
// One sequence for every tracked command, so the panel's and the position
// keys' acknowledgements are never confused.
std::uint64_t NextRequest();
// One flag's new value, kept, and published to the game thread (TrainingShortcuts).
void SetShortcutFlags(const input::ShortcutFlags& flags);
enum { ResetKey, SaveKey };
void SavePosition(const training::View& view, const TrainingSubmit& submit);
void ResetPosition(const training::View& view, const TrainingSubmit& submit);
void TakePositionResult(const training::View& view);
// The recording library: slots saved by name beside training.json.
const std::vector<std::string>& Recordings();
std::size_t RecordingChoice();
void ListRecordings();
// The runtime handed over the slot asked for: write it under the name typed.
void TakeExport(const training::View& view);
// Save as, choose, load: the slot goes to a file by name, a file into the selected slot.
bool HandleRecordingLibrary(const MenuAction& action, const training::View& view, const TrainingSubmit& submit);
std::string FighterName(int fighter);
} } }

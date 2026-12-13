#include "../common/MusicFolder.hxx"
#include "../common/OwnPlay.hxx"
#include "../netplay/MusicChoicesJson.hxx"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

#include "test_support.hxx"

using namespace sf4e;
using namespace sf4e::music;
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;
using Handles = std::vector<std::uint32_t>;

namespace {
void Write(const fs::path& path, const Bytes& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
// An ID3v2.3 tag with a Latin-1 title and a UTF-16 artist, then a frame's worth of anything.
Bytes Tagged() {
    auto frame = [](const char* id, Bytes text) {
        Bytes out(id, id + 4);
        const std::size_t size = text.size();
        out.insert(out.end(), {static_cast<std::uint8_t>(size >> 24), static_cast<std::uint8_t>(size >> 16), static_cast<std::uint8_t>(size >> 8), static_cast<std::uint8_t>(size), 0, 0});
        out.insert(out.end(), text.begin(), text.end());
        return out;
    };
    Bytes frames = frame("TIT2", {0, 'S', 't', 'a', 'g', 'e', ' ', 0xe9});
    const Bytes artist = frame("TPE1", {1, 0xff, 0xfe, 'B', 0, 'a', 0, 'n', 0, 'd', 0});
    frames.insert(frames.end(), artist.begin(), artist.end());
    Bytes tag = {'I', 'D', '3', 3, 0, 0, 0, 0, 0, static_cast<std::uint8_t>(frames.size())};
    tag.insert(tag.end(), frames.begin(), frames.end());
    tag.insert(tag.end(), 400, 0x55);
    return tag;
}
// A file with an ID3v1 tag at its end only.
Bytes OldTagged() {
    Bytes file(300, 0x55), tag(128, 0);
    tag[0] = 'T'; tag[1] = 'A'; tag[2] = 'G';
    const std::string title = "Old song", artist = "Someone";
    std::copy(title.begin(), title.end(), tag.begin() + 3);
    std::copy(artist.begin(), artist.end(), tag.begin() + 33);
    file.insert(file.end(), tag.begin(), tag.end());
    return file;
}
fs::path Fresh(const char* name) {
    const auto root = fs::temp_directory_path() / ("ember-music-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())) / name;
    fs::create_directories(root);
    return root;
}

// The folder and every subfolder, .mp3 in any case and nothing else, by id; titles from the tags or the name.
void Scan() {
    const auto root = Fresh("Music");
    Write(root / "a.mp3", Bytes(200, 0x55));
    Write(root / "Sub" / "B.MP3", Tagged());
    Write(root / "Sub" / "deeper" / "c.mp3", OldTagged());
    Write(root / "notes.txt", Bytes(10, 1));
    Write(root / "cover.jpg", Bytes(10, 1));
    Write(root / "song.mp3.bak", Bytes(10, 1));
    const auto files = ScanFolder(root);
    CHECK(files.size() == 3);
    CHECK(files[0].id == TrackId::Own("Sub/B.MP3") && files[1].id == TrackId::Own("Sub/deeper/c.mp3") && files[2].id == TrackId::Own("a.mp3"));
    CHECK(files[0].title == "Stage \xc3\xa9 \xc2\xb7 Band" && files[1].title == "Old song \xc2\xb7 Someone" && files[2].title == "a");
    CHECK(fs::path(fs::u8path(files[2].path)) == root / "a.mp3");
    // A folder that is not there holds nothing.
    CHECK(ScanFolder(root / "gone").empty());
    // The same files elsewhere have the same ids.
    const auto other = Fresh("Elsewhere");
    fs::copy(root, other, fs::copy_options::recursive);
    const auto again = ScanFolder(other);
    CHECK(again.size() == 3 && again[0].id == files[0].id && again[1].id == files[1].id && again[2].id == files[2].id);
    // A file taken out of the folder is missing from My mix, and skipped, not an error.
    fs::remove(root / "Sub" / "B.MP3");
    const auto after = ScanFolder(root);
    const std::vector<TrackId> mix = {StageTrack(9), TrackId::Own("Sub/B.MP3"), TrackId::Own("a.mp3")};
    CHECK(after.size() == 2 && MissingFiles(mix, after) == std::vector<TrackId>{TrackId::Own("Sub/B.MP3")});
    Choices choices;
    choices.menu = MenuMusic::Mix;
    choices.mix = mix;
    Installed installed = {StageTrack(9)};
    for (const auto& file : after) installed.push_back(file.id);
    CHECK((MenuList(choices, installed) == std::vector<TrackId>{StageTrack(9), TrackId::Own("a.mp3")}));
    fs::remove_all(root.parent_path());
    fs::remove_all(other.parent_path());
    // No tag at all: no title from it.
    CHECK(TagTitle(Bytes(20, 0), Bytes(20, 0)).empty() && TagTitle({}, {}).empty());
}

// A tag whose sizes point far past the file ends the read there: nothing is read beyond the buffer and the walk never comes back round.
void Oversized() {
    const auto tag = [](std::uint8_t flags, const Bytes& body) {
        Bytes out = {'I', 'D', '3', 3, 0, flags, 0, 0, 3, 0};
        out.insert(out.end(), body.begin(), body.end());
        out.resize(400, 0);
        return out;
    };
    const Bytes huge = {0xff, 0xff, 0xff, 0xf6, 0, 0};
    for (const char* id : {"TIT2", "TPE1", "APIC"}) {
        Bytes frame(id, id + 4);
        frame.insert(frame.end(), huge.begin(), huge.end());
        frame.insert(frame.end(), {0, 'x'});
        CHECK(TagTitle(tag(0, frame), {}).empty());
    }
    // An extended header that long leaves no frame to read.
    CHECK(TagTitle(tag(0x40, {0xff, 0xff, 0xff, 0xfc, 'T', 'I', 'T', '2', 0, 0, 0, 2, 0, 0, 0, 'x'}), {}).empty());
    // One of an honest size is stepped over, and the title after it read.
    CHECK(TagTitle(tag(0x40, {0, 0, 0, 2, 0, 0, 'T', 'I', 'T', '2', 0, 0, 0, 2, 0, 0, 0, 'x'}), {}) == "x");
}

// An own id is its path in the folder, and a path that could leave the folder is none.
void Ids() {
    CHECK(OwnId(fs::path("Sub") / "B.MP3") == TrackId::Own("Sub/B.MP3") && OwnId("a.mp3") != OwnId("A.mp3"));
    CHECK(OwnId("a.mp3") != TrackId(-1) && !Find(OwnId("a.mp3")));
    for (const char* bad : {"", "9", "a.txt", ".mp3/x", "../x.mp3", "a/../../x.mp3", "/x.mp3", "C:/x.mp3", "a\\b.mp3", "a//b.mp3", "./a.mp3"}) CHECK(OwnTrack(bad) == TrackId());
    CHECK(OwnTrack("Sub/deeper/c.mp3") == TrackId::Own("Sub/deeper/c.mp3"));
}

// My mix with own files and the folder come back as they were saved; what could not be one is left out.
void Json() {
    Choices choices;
    choices.mix = {StageTrack(9), TrackId::Own("Sub/B.MP3"), FighterTrack(1), TrackId::Own("\xc3\xa9t\xc3\xa9.mp3")};
    choices.folder = "D:/Music \xc3\xa9";
    CHECK(choices.Valid());
    nlohmann::json saved;
    netplay::WriteMusicChoices(choices, saved);
    CHECK(saved["musicMix"][1] == "Sub/B.MP3" && saved["musicMix"][0] == 9 && saved["musicFolder"] == "D:/Music \xc3\xa9");
    CHECK(netplay::ReadMusicChoices(saved) == choices);
    saved["musicMix"] = {9, "Sub/B.MP3", "../up.mp3", "Sub/B.MP3", 5000, true, ""};
    const auto read = netplay::ReadMusicChoices(saved);
    CHECK((read.mix == std::vector<TrackId>{StageTrack(9), TrackId::Own("Sub/B.MP3")}));
    // An older profile has no folder: Ember's own Music folder.
    saved.erase("musicFolder");
    CHECK(netplay::ReadMusicChoices(saved).folder.empty());
    Choices toggled;
    toggled.ToggleMix(TrackId::Own("a.mp3"));
    CHECK(toggled.InMix(TrackId::Own("a.mp3")));
    toggled.ToggleMix(TrackId::Own("a.mp3"));
    CHECK(toggled.mix.empty());
}

// Menu music and Match music pick own files from My mix, and a missing one gives way.
void Plan() {
    const TrackId volcano = StageTrack(9), mine = TrackId::Own("a.mp3"), gone = TrackId::Own("gone.mp3");
    const Installed installed = {volcano, FighterTrack(1), mine};
    Choices choices;
    choices.menu = MenuMusic::Mix;
    choices.match = MatchMusic::Mix;
    choices.mix = {mine, gone};
    CHECK(MenuTrack(choices, installed, 5, TrackId()) == mine);
    Battle battle;
    battle.stage = volcano;
    battle.fighters[0] = 1;
    CHECK(MatchTrack(choices, battle, installed, 3, Before()) == mine);
    // Only the missing one in My mix: the stage's track.
    choices.mix = {gone};
    CHECK(MatchTrack(choices, battle, installed, 3, Before()) == volcano && MenuTrack(choices, installed, 1, TrackId()) == TrackId());
    // Play next with an own file plays it in the next battle.
    Before before;
    before.queued = mine;
    choices.match = MatchMusic::Stage;
    CHECK(MatchTrack(choices, battle, installed, 0, before) == mine);
    // Endless lobby music is the game's pool alone.
    choices.menu = MenuMusic::Endless;
    for (const auto& track : MenuList(choices, installed)) CHECK(!track.IsOwn());
}

// An own file holds the game's music, waits for a battle's music, and changes place cleanly.
void Voice() {
    const std::optional<Players> menu = Players{Where::Menu, {11, 12}}, battle = Players{Where::Battle, {21}};
    const TrackId one = TrackId::Own("a.mp3"), two = TrackId::Own("b.mp3");
    OwnPlay own;
    own.Start(one);
    auto calls = own.Tick(menu);
    CHECK(calls.start && calls.track == one && calls.pause == Handles({11, 12}));
    // Another file: the first stops and the game's players go on, then the second holds them.
    own.Start(two);
    calls = own.Tick(menu);
    CHECK(calls.stop && calls.resume == Handles({11, 12}) && calls.start && calls.track == two && calls.pause == Handles({11, 12}));
    // A battle: it waits for the battle's music players.
    own.End();
    own.Start(one);
    calls = own.Tick(Players{Where::Battle, {}});
    CHECK(calls.stop && !calls.start && calls.resume.empty());
    calls = own.Tick(battle);
    CHECK(calls.start && calls.track == one && calls.pause == Handles({21}));
    // The battle ends.
    own.End();
    calls = own.Tick(std::nullopt);
    CHECK(calls.stop && calls.resume.empty() && !own.Asked());
}
}

int main() {
    Scan();
    Oversized();
    Ids();
    Json();
    Plan();
    Voice();
    return TEST_EXIT_CODE();
}

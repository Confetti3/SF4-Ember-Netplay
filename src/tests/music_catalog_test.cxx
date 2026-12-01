#include "../common/FighterCatalog.hxx"
#include "../common/MusicCatalog.hxx"
#include "../common/MusicVolume.hxx"
#include "../common/StageCatalog.hxx"
#include <set>
#include <string>

#include "test_support.hxx"

using namespace sf4e;

int main() {
    const auto& tracks = music::Tracks();
    // An id from a file or a phone is a catalog track or none.
    CHECK(music::TrackFrom(-1) == music::TrackId() && music::TrackFrom(999) == music::TrackId() && music::TrackFrom(22) == music::TrackId());
    CHECK(tracks.size() == static_cast<std::size_t>(selection::VersusStageCount + selection::FighterCount));
    std::set<int> ids;
    std::set<std::string> paths;
    int lobby = 0;
    for (const auto& track : tracks) {
        CHECK(ids.insert(track.id.value).second && paths.insert(track.path).second);
        CHECK(music::Find(track.id) == &track && music::TrackFrom(track.id.value) == track.id);
        lobby += music::InLobbyPool(track);
        if (track.kind == music::TrackKind::Stage) {
            const auto* stage = selection::FindStage(track.source);
            CHECK(stage && music::StageTrack(stage->id) == track.id && track.name == stage->name);
            CHECK(track.path == std::string("battle/sound/bgm/BGM_") + stage->code + ".csb");
        } else {
            const auto* fighter = selection::FindFighter(track.source);
            CHECK(fighter && music::FighterTrack(track.source) == track.id && track.name == fighter->name);
            CHECK(track.path == std::string("battle/sound/bgm/BGM_") + fighter->code + "_2CH.csb");
        }
    }
    // The lobby's pool: stages 1 to 21 and every fighter.
    CHECK(lobby == music::LobbyStageCount + selection::FighterCount);
    CHECK(music::InLobbyPool(*music::Find(music::StageTrack(1))) && music::InLobbyPool(*music::Find(music::StageTrack(21))));
    CHECK(!music::InLobbyPool(*music::Find(music::StageTrack(0))) && !music::InLobbyPool(*music::Find(music::StageTrack(24))));
    // No track for what the catalog does not hold, a bonus round or a custom stage among them.
    CHECK(!music::Find(music::TrackId()) && !music::Find(music::TrackId(22)) && !music::Find(music::TrackId(music::FighterBase + selection::FighterCount)));
    CHECK(music::StageTrack(22) == music::TrackId() && music::StageTrack(selection::CustomStageId("C12")) == music::TrackId());
    CHECK(music::FighterTrack(-1) == music::TrackId() && music::FighterTrack(selection::FighterCount) == music::TrackId());
    // The game's Options music level as the game applies it (0x68ff60): 0 silent, else (level + 1) tenths.
    CHECK(music::LevelVolume(0) == 0.f && music::LevelPercent(0) == 0);
    CHECK(music::LevelPercent(1) == 20 && music::LevelPercent(4) == 50 && music::LevelPercent(9) == 100);
    CHECK(music::LevelVolume(9) > .99f && music::LevelVolume(9) < 1.01f && music::LevelVolume(12) == music::LevelVolume(9) && music::LevelVolume(-3) == 0.f);
    // Left and Right a level, held at 0 and 9, the most the game takes.
    CHECK(music::SteppedLevel(4, 1) == 5 && music::SteppedLevel(4, -1) == 3 && music::SteppedLevel(9, 1) == 9 && music::SteppedLevel(0, -1) == 0);
    CHECK(music::SteppedLevel(2, 20) == music::TopVolumeLevel && music::TopVolumeLevel == 9);
    // A set level is saved once it has settled a second, at the menus or offline; in an online match it waits.
    CHECK(!music::VolumeSaveDue(0, 5000, true, true) && !music::VolumeSaveDue(4500, 5000, true, true) && music::VolumeSaveDue(4000, 5000, true, false));
    CHECK(music::VolumeSaveDue(4000, 5000, false, true) && !music::VolumeSaveDue(4000, 5000, false, false) && music::VolumeSaveDue(4000, 90000, false, true));
    return 0;
}

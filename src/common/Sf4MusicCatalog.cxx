// SF4's music as the music player lists it (MusicCatalog.hxx): the bank of
// every versus stage of selection::StageList, battle/sound/bgm/BGM_<stage>.csb,
// then every fighter's of the fighter catalog, BGM_<fighter>_2CH.csb.
#include "MusicCatalog.hxx"
#include "FighterCatalog.hxx"
#include "StageCatalog.hxx"

namespace sf4e { namespace music {

const std::vector<Track>& Tracks() {
    static const std::vector<Track> tracks = [] {
        const std::string folder = "battle/sound/bgm/BGM_";
        std::vector<Track> list;
        for (const auto& stage : selection::StageList())
            list.push_back(Track{TrackId(stage.id), TrackKind::Stage, stage.id, stage.name, folder + stage.code + ".csb"});
        for (int id = 0; id < selection::FighterCount; ++id) {
            const auto* fighter = selection::FindFighter(id);
            list.push_back(Track{TrackId(FighterBase + id), TrackKind::Fighter, id, fighter->name, folder + fighter->code + "_2CH.csb"});
        }
        return list;
    }();
    return tracks;
}

} }

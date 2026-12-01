#include "../common/FighterCatalog.hxx"
#include "../common/MusicPlan.hxx"
#include <set>

#include "test_support.hxx"

using namespace sf4e::music;

namespace {
Installed Everything() {
    Installed all;
    for (const auto& track : Tracks()) all.push_back(track.id);
    return all;
}
const TrackId Volcano = StageTrack(9), Cosmic = StageTrack(25), Ryu = FighterTrack(1), Hakan = FighterTrack(33);
Battle RyuOnVolcano() { Battle b; b.stage = Volcano; b.fighters[0] = 1; b.fighters[1] = 33; return b; }

void Menus() {
    const auto all = Everything();
    Choices c;
    c.menu = MenuMusic::Game;
    CHECK(MenuList(c, all).empty() && MenuTrack(c, all, 7, TrackId()) == TrackId());
    c.menu = MenuMusic::Endless;
    const auto pool = MenuList(c, all);
    // SF4's pool (Sf4MusicCatalog.cxx): stages 1 to 21 and every fighter.
    CHECK(pool.size() == static_cast<std::size_t>(21 + sf4e::selection::FighterCount));
    // A roll never repeats the track that played when another is there.
    for (std::uint32_t roll = 0; roll < 200; ++roll) CHECK(MenuTrack(c, all, roll, pool[roll % pool.size()]) != pool[roll % pool.size()]);
    // My mix plays only what this PC has, in the player's order; one track plays again and again.
    c.menu = MenuMusic::Mix;
    c.mix = {Cosmic, Ryu, Volcano};
    const Installed some = {Volcano, Cosmic};
    CHECK((MenuList(c, some) == std::vector<TrackId>{Cosmic, Volcano}));
    CHECK(MenuTrack(c, {Cosmic}, 3, Cosmic) == Cosmic);
    CHECK(MenuTrack(c, {}, 3, TrackId()) == TrackId());
}

void Steps() {
    const std::vector<TrackId> list = {Volcano, Cosmic, Ryu};
    CHECK(Step(list, Volcano, 1) == Cosmic && Step(list, Ryu, 1) == Volcano && Step(list, Volcano, -1) == Ryu);
    CHECK(Step(list, Cosmic, 5) == Volcano && Step(list, Cosmic, -4) == Volcano);
    CHECK(Step(list, Hakan, 1) == Volcano && Step(list, Hakan, -1) == Ryu && Step(list, TrackId(), 1) == Volcano);
    CHECK(Step({}, Volcano, 1) == TrackId());
}

void Matches() {
    const auto all = Everything();
    Choices c;
    const Before none;
    auto b = RyuOnVolcano();
    CHECK(MatchTrack(c, b, all, 0, none) == Volcano);
    c.match = MatchMusic::Yours;
    CHECK(MatchTrack(c, b, all, 0, none) == Ryu);
    // Yours and the opponent's follow this PC's seat.
    b.localSide = 1;
    CHECK(MatchTrack(c, b, all, 0, none) == Hakan);
    c.match = MatchMusic::Opponents;
    CHECK(MatchTrack(c, b, all, 0, none) == Ryu);
    b.localSide = 0;
    CHECK(MatchTrack(c, b, all, 0, none) == Hakan);
    // A theme this PC lacks, or a fighter the catalog does not know, gives the stage's.
    CHECK(MatchTrack(c, b, {Volcano, Ryu}, 0, none) == Volcano);
    b.fighters[1] = -1;
    CHECK(MatchTrack(c, b, all, 0, none) == Volcano);
    b = RyuOnVolcano();
    // My mix rolls among what is installed, never the one before when it can.
    c.match = MatchMusic::Mix; c.mix = {Cosmic, Hakan, Ryu};
    Before before; before.played = Cosmic;
    std::set<int> seen;
    for (std::uint32_t roll = 0; roll < 50; ++roll) {
        const auto picked = MatchTrack(c, b, {Volcano, Cosmic, Hakan}, roll, before);
        CHECK(picked == Hakan);
        seen.insert(picked.value);
    }
    CHECK(MatchTrack(c, b, {Volcano}, 1, before) == Volcano);
    // Random: any installed track but the last.
    c.match = MatchMusic::Random;
    for (std::uint32_t roll = 0; roll < 300; ++roll) {
        const auto picked = MatchTrack(c, b, all, roll, before);
        CHECK(picked != Cosmic && Find(picked));
        seen.insert(picked.value);
    }
    CHECK(seen.size() > 20);
}

void RematchesAndMods() {
    const auto all = Everything();
    Choices c; c.match = MatchMusic::Random;
    const auto b = RyuOnVolcano();
    Before before; before.battle = b; before.played = Cosmic;
    // New track rolls again; Same track keeps it for the same fighters on the same stage only.
    CHECK(MatchTrack(c, b, all, 4, before) != Cosmic);
    c.rematch = Rematch::SameTrack;
    CHECK(MatchTrack(c, b, all, 4, before) == Cosmic);
    auto other = b; other.fighters[0] = 2;
    CHECK(MatchTrack(c, other, all, 4, before) != Cosmic);
    CHECK(MatchTrack(c, b, {Volcano, Ryu}, 4, before) != Cosmic);
    // A track Next or Previous asked for comes first.
    before.queued = Hakan;
    CHECK(MatchTrack(c, b, all, 4, before) == Hakan);
    // A stage mod's own music plays, unless the player wants the game's.
    Choices mod; Before fresh;
    auto modded = b; modded.modBank = true;
    CHECK(MatchTrack(mod, modded, all, 0, fresh) == TrackId());
    mod.match = MatchMusic::Yours;
    CHECK(MatchTrack(mod, modded, all, 0, fresh) == TrackId());
    mod.mods = ModMusic::Game;
    CHECK(MatchTrack(mod, modded, all, 0, fresh) == Ryu);
    mod.match = MatchMusic::Stage;
    CHECK(MatchTrack(mod, modded, all, 0, fresh) == Volcano);
    // Next or Previous plays over a mod's music too.
    mod.mods = ModMusic::Mod; fresh.queued = Cosmic;
    CHECK(MatchTrack(mod, modded, all, 0, fresh) == Cosmic);
    // Next and Previous step through My mix, or through every track.
    Choices mix; mix.match = MatchMusic::Mix; mix.mix = {Ryu, Cosmic};
    CHECK((MatchList(mix, all) == std::vector<TrackId>{Ryu, Cosmic}) && MatchList(Choices(), all) == all);
}
}

int main() {
    Menus();
    Steps();
    Matches();
    RematchesAndMods();
    return 0;
}

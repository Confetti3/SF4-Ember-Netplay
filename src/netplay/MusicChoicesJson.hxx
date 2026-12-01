#pragma once
#include "../common/JsonField.hxx"
#include "../common/MusicChoices.hxx"
#include <nlohmann/json.hpp>

namespace sf4e { namespace netplay {

// Saved in the netplay section as menuMusic, matchMusic, rematchMusic,
// stageModMusic, musicMix (a catalog track by its number, an own file by its
// path in the folder) and musicFolder. Before the choices there was the on/off
// endlessLobbyMusic, on by default: a profile that has it and no menuMusic
// loads it as Endless lobby music (true) or the game's (false).
const char* const OldLobbyMusicKey = "endlessLobbyMusic";

// Each choice loads on its own: a value that is not one of its choices keeps
// the default, and a My mix track the catalog does not hold, or a repeat, is
// left out.
inline music::Choices ReadMusicChoices(const nlohmann::json& saved) {
    using namespace music;
    Choices choices;
    // The old key gives Menu music's default.
    choices.menu = JsonField<bool>(saved, OldLobbyMusicKey) == false ? MenuMusic::Game : MenuMusic::Endless;
    for (const auto& s : Settings)
        if (const auto value = JsonField<int>(saved, s.key)) choices.Set(s.setting, *value);
    const auto* mix = JsonMember(saved, MixKey);
    if (mix && mix->is_array())
        for (const auto& id : *mix) {
            // An element, not a member: read through a one-member object, as JsonField reads.
            const nlohmann::json one{{"id", id}};
            const auto value = JsonField<int>(one, "id");
            const auto own = JsonField<std::string>(one, "id");
            const TrackId track = value ? TrackFrom(*value) : own ? OwnTrack(*own) : TrackId();
            if ((Find(track) || track.IsOwn()) && !choices.InMix(track)) choices.mix.push_back(track);
        }
    choices.folder = JsonField<std::string>(saved, "musicFolder").value_or(std::string());
    return choices;
}

inline void WriteMusicChoices(const music::Choices& choices, nlohmann::json& saved) {
    for (const auto& s : music::Settings) saved[s.key] = choices.Get(s.setting);
    auto& mix = saved[music::MixKey] = nlohmann::json::array();
    for (const auto& track : choices.mix) {
        if (track.IsOwn()) mix.push_back(track.own);
        else mix.push_back(track.value);
    }
    saved["musicFolder"] = choices.folder;
}

} }

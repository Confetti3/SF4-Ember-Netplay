#pragma once
#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>
#include <string>
#include <nlohmann/json.hpp>

#include "../common/JsonField.hxx"
#include "../common/MusicPlan.hxx"
#include "../common/MusicRequest.hxx"
#include "../common/MusicVolume.hxx"
#include "../common/SystemMediaModel.hxx"
#include "../netplay/MusicChoicesJson.hxx"
#include "../platform/HudTextures.hxx"

// The phone's Music tab (docs/design/MUSIC_PLAYER.md): GET /api/music reads
// what plays, the choices and the tracks this PC has; POST /api/music sends
// one of the music player's requests, as the F12 panel does. With System
// media, "media" is what the other app plays, and GET /api/music/art its
// cover. "pauseAsks" is what the Pause button sends, from either source. Pure: the server (RemoteServer.cxx) hands the request to the runtime.
namespace sf4e { namespace training { namespace remote {
// Another app's music (SystemMediaModel.hxx): the service, why it is not
// there, whether it can be chosen, and the session's track, state, buttons and its cover's serial.
inline nlohmann::json MediaJson(const media::Snapshot& m) {
    using media::Order;
    nlohmann::json out = {{"service", m.service == media::Service::Ready ? "ready" : m.service == media::Service::Unavailable ? "unavailable" : "starting"},
        {"why", m.why == media::Why::Wine ? "wine" : m.why == media::Why::NoMediaControls ? "windows" : ""}, {"session", m.service == media::Service::Ready && m.now.session},
        {"choosable", media::SystemChoosable(m)}};
    if (!out["session"].get<bool>()) return out;
    const auto& t = m.now.track;
    out.update({{"app", t.app}, {"title", t.title}, {"artist", t.artist}, {"album", t.album}, {"playing", media::Playing(m)},
        {"buttons", {{"play", media::Allowed(m, Order::Play)}, {"pause", media::Allowed(m, Order::Pause)}, {"next", media::Allowed(m, Order::Next)},
            {"previous", media::Allowed(m, Order::Previous)}}},
        {"art", m.art ? nlohmann::json(m.artSerial) : nlohmann::json()}});
    return out;
}
// The cover as the PNG writer takes it: RGBA rows.
inline platform::hud_textures::Image MediaArtImage(const media::Art& art) {
    platform::hud_textures::Image image;
    image.width = art.width;
    image.height = art.height;
    image.rgba = art.bgra;
    for (std::size_t i = 0; i + 3 < image.rgba.size(); i += 4) std::swap(image.rgba[i], image.rgba[i + 2]);
    return image;
}
inline nlohmann::json MusicJson(const music::Status& status, const music::Choices& choices, const media::Snapshot& other = media::Snapshot()) {
    nlohmann::json out = {{"menuWorks", status.menuWorks}, {"battleWorks", status.battleWorks}, {"pauseWorks", status.pauseWorks}, {"paused", status.paused},
        {"place", status.place == music::Place::Battle ? "battle" : status.place == music::Place::Menu ? "menu" : "elsewhere"},
        {"playing", status.playing.value}, {"volume", status.volume}, {"live", status.live}, {"queued", status.queued.IsOwn() ? nlohmann::json(status.queued.own) : nlohmann::json(status.queued.value)},
        {"source", status.source == music::Source::System ? "system" : "game"}, {"media", MediaJson(other)},
        {"pauseAsks", music::PauseAsk(status, other) == music::Button::Play ? "play" : "pause"}};
    // An own file of the music folder by its title.
    if (const auto* file = music::FindOwn(status.own, status.playing)) out["title"] = file->title;
    netplay::WriteMusicChoices(choices, out["choices"]);
    auto& tracks = out["tracks"] = nlohmann::json::array();
    for (const auto id : status.installed) {
        const auto* track = music::Find(id);
        if (track) tracks.push_back({{"id", id.value}, {"name", track->name}, {"fighter", track->kind == music::TrackKind::Fighter}});
        // An own file by its path in the folder, as My mix saves it.
        else if (const auto* file = music::FindOwn(status.own, id)) tracks.push_back({{"id", id.own}, {"name", file->title}, {"fighter", false}});
    }
    return out;
}
// {"ask": "pause" | "play" | "next" | "previous"}, {"ask": "playNext", "track": id or an own file's path},
// {"ask": "volume", "level": 0..9} (the game's Options music level),
// {"source": "game" | "system"} (System media), or one
// change of the choices: {"change": "menuMusic" | "matchMusic" | "rematchMusic"
// | "stageModMusic", "value": n} or {"change": "musicMix", "track": id or path},
// which adds the track to My mix or takes it out. The music folder is not
// one: only the PC's folder picker sets it. False with the reason otherwise.
inline bool ReadMusicOrder(const nlohmann::json& body, music::Request& request, std::string& error) {
    request = music::Request{};
    if (!body.is_object()) { error = "not an order"; return false; }
    const auto track = [&body] {
        const auto number = JsonField<int>(body, "track");
        const auto own = JsonField<std::string>(body, "track");
        return number ? music::TrackFrom(*number) : own ? music::OwnTrack(*own) : music::TrackId();
    };
    if (JsonMember(body, "source")) {
        const auto source = JsonField<std::string>(body, "source");
        if (!source || (*source != "game" && *source != "system")) { error = "unknown source"; return false; }
        request = music::ChooseSource{*source == "system" ? music::Source::System : music::Source::Game};
        return true;
    }
    if (const auto change = JsonField<std::string>(body, "change")) {
        music::Choices check;
        if (*change == music::MixKey) {
            const music::ToggleMix mix{track()};
            if (!music::Apply(mix, check)) { error = "no such value"; return false; }
            request = mix;
            return true;
        }
        const auto* found = std::find_if(std::begin(music::Settings), std::end(music::Settings), [&](const music::SettingInfo& one) { return *change == one.key; });
        if (found == std::end(music::Settings)) { error = "no such choice"; return false; }
        const music::Change set{found->setting, JsonField<int>(body, "value").value_or(-1)};
        if (!music::Apply(set, check)) { error = "no such value"; return false; }
        request = set;
        return true;
    }
    const std::string what = JsonField<std::string>(body, "ask").value_or(std::string());
    const std::pair<const char*, music::Button> buttons[] = {{"pause", music::Button::Pause}, {"play", music::Button::Play},
        {"next", music::Button::Next}, {"previous", music::Button::Previous}};
    const auto* button = std::find_if(std::begin(buttons), std::end(buttons), [&](const auto& one) { return what == one.first; });
    if (button != std::end(buttons)) request = button->second;
    else if (what == "playNext") {
        const music::PlayNext next{track()};
        if (next.track == music::TrackId()) { error = "no such track"; return false; }
        request = next;
    } else if (what == "volume") {
        const auto level = JsonField<int>(body, "level");
        if (!level || *level < 0 || *level > music::TopVolumeLevel) { error = "no such level"; return false; }
        request = music::Volume{*level};
    } else { error = "unknown ask"; return false; }
    return true;
}
} } }

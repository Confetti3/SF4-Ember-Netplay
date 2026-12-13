#include "../common/MusicCatalog.hxx"
#include "../sf4e/sf4e__MenuMusic.hxx"
#include <cstring>
#include <string>

#include "test_support.hxx"

using namespace sf4e;

namespace {
const char native[] = "ui/sound/bgm/BGM_MAIN.csb";

// A stand-in for the game's image: the menu's path lies in it, and the entry points at that path.
struct Game {
    char image[64] = {};
    const char* entry = nullptr;
    char elsewhere[sizeof(native)] = {};
    explicit Game(const char* text = native) {
        std::strcpy(image + 8, text);
        entry = image + 8;
    }
    MenuMusic::Target Target() {
        return {&entry, native, reinterpret_cast<std::uintptr_t>(image), reinterpret_cast<std::uintptr_t>(image) + sizeof(image)};
    }
};

void Initialize() {
    Game game;
    const char* const original = game.entry;
    MenuMusic::Entry entry(game.Target());
    CHECK(!entry.Unavailable());
    CHECK(game.entry == original);

    // Not the menu track, or not in the image: refused, and never written.
    const auto refused = [](Game& other, MenuMusic::Target target) {
        const char* const before = other.entry;
        MenuMusic::Entry untouched(target);
        CHECK(untouched.Unavailable());
        untouched.Point(sf4e::music::Tracks().front().path.c_str());
        untouched.Point(nullptr);
        CHECK(other.entry == before);
    };
    Game wrongText("ui/sound/bgm/BGM_XXXX.csb");
    refused(wrongText, wrongText.Target());
    Game prefix("ui/sound/bgm/BGM_MAIN.cs");
    refused(prefix, prefix.Target());
    Game outside;
    std::strcpy(outside.elsewhere, native);
    outside.entry = outside.elsewhere;
    refused(outside, outside.Target());
    Game cutOff;
    auto target = cutOff.Target();
    target.imageEnd = reinterpret_cast<std::uintptr_t>(cutOff.entry) + sizeof(native) - 1;
    refused(cutOff, target);
    Game before;
    target = before.Target();
    target.imageBegin = reinterpret_cast<std::uintptr_t>(before.entry) + 1;
    refused(before, target);
    Game unwritable;
    target = unwritable.Target();
    target.entry = nullptr;
    MenuMusic::Entry noEntry(target);
    CHECK(noEntry.Unavailable());
    noEntry.Point(sf4e::music::Tracks().front().path.c_str());
}

// The entry points at a catalog track's own path, and back at the game's.
void Points() {
    Game game;
    const char* const original = game.entry;
    MenuMusic::Entry entry(game.Target());
    const auto& tracks = music::Tracks();
    entry.Point(tracks[3].path.c_str());
    CHECK(game.entry == tracks[3].path.c_str());
    entry.Point(tracks.back().path.c_str());
    CHECK(game.entry == tracks.back().path.c_str());
    entry.Point(nullptr);
    CHECK(game.entry == original && std::strcmp(game.entry, native) == 0);
    entry.Point(nullptr);
    CHECK(game.entry == original);
}
}

int main() {
    Initialize();
    Points();
    return 0;
}

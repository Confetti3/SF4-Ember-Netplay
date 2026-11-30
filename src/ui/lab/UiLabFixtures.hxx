#pragma once
// The UI lab's made-up data (UiLab.cxx draws it): the player, rooms, public rooms, the replay archive, Rankings and
// the player's levels, each as a flag of the lab asks for it.
#include "../ShellView.hxx"
#include <string>

namespace uilab {
// A ShellView with a player, a controller and nothing running.
sf4e::ui::ShellView FakeView();
// A joined room with four tables, sixteen members and some chat (the render test's sample room).
void JoinRoom(sf4e::ui::ShellView& view);
// --arcade: an Arcade or King of the hill room; --seats picks who sits where in it.
void ArcadeRoom(sf4e::ui::ShellView& view, sf4e::room::RoomType type, const std::string& seats);
// --points: the cards of the room's members, in a listed (public) room or not; --relation and --supporter as the lab says.
void RoomPoints(sf4e::ui::ShellView& view, bool listed, const std::string& relationState, bool supporter);
// --public: a trusted Ember ID and a relay in Europe.
void PublicLab(sf4e::ui::ShellView& view);
// The public rooms listed once the shell asks for them.
void PublicRooms(sf4e::ui::ShellView& view);
// --archive: the public replay archive in that state.
void Archive(sf4e::ui::ShellView& view, const std::string& state);
// --sets: the recent sets of `player` (the player's own, Player 1) in that state.
void ProfileSets(sf4e::ui::ShellView& view, const std::string& state, const std::string& player = "Player 1");
// --rankings: an Ember ID with Rankings' answers.
void Rankings(sf4e::ui::ShellView& view);
// --profile: the player's levels in that state.
void Profile(sf4e::ui::ShellView& view, const std::string& state);
}

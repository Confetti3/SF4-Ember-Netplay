// Rankings from Online play: the standing read on opening, the listing sent
// once when the board lists the player otherwise, taking part or not behind a
// confirmation and the once-a-day wait, Connect Discord for a player without
// an account, a service without rankings, and the board by class.
#include "public_rooms_journey_support.hxx"
#include <imgui_internal.h>
#include "../ui/SignInSites.hxx"
namespace {
using netplay::rankings::Standing;
using netplay::rankings::BoardEntry;

std::vector<const Command*> Sent(const Journey& j, Op op) {
 std::vector<const Command*> out;
 for (const auto& a : j.h.actions) if (TournamentIs(a, op)) out.push_back(&As<commands::Tournament>(a)->tournament);
 return out;
}

// The runtime has the newest standing read's answer.
// Time passes on the runtime's clock, which the status carries.
void Pass(Journey& j, double seconds) {
 j.h.view.rankings.nowMs += static_cast<std::uint64_t>(seconds * 1000);
 j.h.Frame();
}

// A failure keeps the standing already there, and when it arrived, as the runtime does.
void AnswerStanding(Journey& j, Standing standing, const char* error = "") {
 auto& status = j.h.view.rankings;
 status.bridge = "brg_1";
 if (!*error) {
  status.standing.value = standing; status.standing.loaded = true; status.standing.installedMs = status.nowMs; ++status.standing.revision;
 }
 status.standing.loading = false; status.standing.error = error; ++status.standing.finished;
 j.h.Frame(0, 2);
}

// ... and the newest choice's: the standing after it, or its refusal.
// `frame` false leaves drawing to the caller (Ember hidden).
void AnswerChoice(Journey& j, const Standing& after, const char* failure = "", bool frame = true) {
 const auto sent = Sent(j, Op::RankingChoose);
 Check(!sent.empty(), "No choice to answer");
 auto& status = j.h.view.rankings;
 if (!*failure) { status.standing.value = after; status.standing.installedMs = status.nowMs; ++status.standing.revision; }
 status.chose = sent.back()->request; status.choosing = 0; status.choiceFailure = failure;
 if (frame) j.h.Frame(0, 2);
}

// One frame with Ember hidden.
void Hidden(Journey& j) {
 ImGui::GetIO().DeltaTime = 1.f / 60; ImGui::NewFrame();
 j.h.shell.Background(j.h.view, j.h.view.room, [&](ShellAction a) { j.h.actions.push_back(a); return true; });
 ImGui::Render();
}

Standing Ranked(std::uint8_t band, bool settled, bool listed = false) {
 Standing standing;
 standing.kind = Standing::Kind::Ranked; standing.classesShown = true; standing.badge = band ? SkillBadge::OfClass(band, settled) : SkillBadge::Placing();
 if (listed) { standing.listed = true; standing.listing = {"Player 1", CountryCode::Parsed("GB")}; }
 return standing;
}

void Open(Journey& j) {
 j.h.view.preferences.displayName = " Player 1 ";
 j.h.view.automaticCountry = CountryCode::Parsed("GB");
 j.h.Screen("online"); j.h.Choose("rankings"); j.h.Frame(0, 2);
 Check(j.h.shell.Navigation().Screen() == "rankings", "Online play does not open Rankings");
 j.answerIdentityUntilIdle();
}

void StandingJourney() {
 Journey j; Open(j);
 const auto reads = Sent(j, Op::RankingStanding);
 Check(reads.size() == 1 && reads[0]->bridgeId == "brg_1", "Opening Rankings did not read the standing once");
 Check(j.row("rk-loading") != nullptr, "No loading card before the standing");
 // A class, unlisted: the name and flag rooms show go to the board, once.
 AnswerStanding(j, Ranked(6, true));
 const auto chosen = Sent(j, Op::RankingChoose);
 Check(chosen.size() == 1 && chosen[0]->ranked && chosen[0]->listingName == "Player 1" && chosen[0]->listingCountry == "GB",
  "The listing was not sent as rooms show it");
 Check(j.row("rk-standing") && j.row("rk-standing")->label == "B+", "The card does not name the class");
 for (const char* id : {"rk-board-as", "rk-players", "rk-stop", "rk-how"}) Check(j.row(id) != nullptr, (std::string("Missing row ") + id).c_str());
 AnswerChoice(j, Ranked(6, true, true));
 Check(j.row("rk-board-as")->value == "Player 1", "On the board as does not show the bridge's listing");
 // A refresh of a listed standing sends nothing more.
 j.h.Press(MenuInput::Options);
 AnswerStanding(j, Ranked(6, true, true));
 Check(Sent(j, Op::RankingStanding).size() == 2 && Sent(j, Op::RankingChoose).size() == 1, "Options did not read again, or the listing went twice");
 // Online play shows the class at a glance.
 j.h.Screen("online");
 Check(j.row("rankings") && j.row("rankings")->value == "B+", "Online play does not show the class");
}

void ChoiceJourney() {
 Journey j; Open(j);
 AnswerStanding(j, Ranked(3, false, true));
 Check(Sent(j, Op::RankingChoose).empty(), "A listed player's listing was sent again");
 j.h.Choose("rk-stop");
 Check(j.h.shell.Navigation().Confirming(), "Stop taking part did not ask first");
 j.h.shell.Navigation().ConfirmSelected(true); j.h.Press(MenuInput::Select);
 const auto stop = Sent(j, Op::RankingChoose);
 Check(stop.size() == 1 && !stop[0]->ranked && stop[0]->listingName.empty(), "Stopping sent a listing or did not stop");
 Standing out; out.kind = Standing::Kind::OptedOut; out.changeIn = 24 * 3600;
 AnswerChoice(j, out);
 const auto* join = j.row("rk-join");
 Check(join && !join->enabled && join->detail.find("24") != std::string::npos, "Take part is not held for the day");
 // A day later the row is free again, and taking part sends the listing it named.
 Pass(j, 24 * 3600);
 Check(j.row("rk-join")->enabled, "Take part did not come back after the wait");
 j.h.Choose("rk-join"); j.h.shell.Navigation().ConfirmSelected(true); j.h.Press(MenuInput::Select);
 const auto join2 = Sent(j, Op::RankingChoose);
 Check(join2.size() == 2 && join2[1]->ranked && join2[1]->listingName == "Player 1", "Take part did not send the listing it named");
 // Refused as too soon: said, and the standing read again for the wait.
 const auto reads = Sent(j, Op::RankingStanding).size();
 AnswerChoice(j, out, "choice_too_soon");
 Check(Sent(j, Op::RankingStanding).size() == reads + 1, "A refused change did not read the standing again");
}

void DeveloperJourney() {
 Journey j; Open(j);
 Standing developer = Ranked(0, false);
 developer.badge = SkillBadge::Developer();
 AnswerStanding(j, developer);
 // The mark stands in place of a class: no listing is sent and the board does not list them.
 Check(Sent(j, Op::RankingChoose).empty() && !j.row("rk-board-as"), "A developer was offered a place on the board");
 Check(j.row("rk-standing") && j.row("rk-players") && j.row("rk-stop"), "A developer's Rankings lost its rows");
 j.h.Screen("online");
 Check(j.row("rankings") && j.row("rankings")->value == "Dev", "Online play does not show the developer mark");
}

// Leaving Rankings while a choice is on its way: its answer still lands, is
// said, and counts its wait from when it arrived; a refusal reads the standing again.
void LeaveDuringChoiceJourney() {
 Journey j; Open(j);
 AnswerStanding(j, Ranked(5, true, true));
 j.h.Choose("rk-stop"); j.h.shell.Navigation().ConfirmSelected(true); j.h.Press(MenuInput::Select);
 Check(Sent(j, Op::RankingChoose).size() == 1, "Stop taking part was not sent");
 j.h.view.rankings.choosing = Sent(j, Op::RankingChoose).back()->request;
 // Back and in again before the answer: the read waits for the choice, which answers with the standing.
 const auto readsBeforeReopen = Sent(j, Op::RankingStanding).size();
 j.h.Screen("online");
 j.h.Choose("rankings");
 Check(Sent(j, Op::RankingStanding).size() == readsBeforeReopen, "A read went while the choice was on its way");
 j.h.Screen("online");
 Pass(j, 3600);
 Standing out; out.kind = Standing::Kind::OptedOut; out.changeIn = 24 * 3600;
 AnswerChoice(j, out);
 j.h.Choose("rankings");
 const auto* join = j.row("rk-join");
 Check(join && join->detail.find("24") != std::string::npos, "The day's wait did not count from the choice's answer");
 // The same, refused while away: the next visit reads the standing.
 Pass(j, 24 * 3600);
 j.h.Choose("rk-join"); j.h.shell.Navigation().ConfirmSelected(true); j.h.Press(MenuInput::Select);
 j.h.Screen("online");
 const auto reads = Sent(j, Op::RankingStanding).size();
 AnswerChoice(j, out, "choice_too_soon");
 j.h.Choose("rankings");
 Check(Sent(j, Op::RankingStanding).size() == reads + 1, "A refusal while away did not read the standing again");
}

// A failed refresh keeps the standing and how old it is; so does a restart of the interface clock.
void FreshnessJourney() {
 Journey j; Open(j);
 Standing out; out.kind = Standing::Kind::OptedOut; out.changeIn = 24 * 3600;
 AnswerStanding(j, out);
 Pass(j, 3600);
 j.h.Press(MenuInput::Options);
 AnswerStanding(j, out, "bridge_unreachable");
 Check(j.row("rk-join") && j.row("rk-join")->detail.find("23") != std::string::npos, "A failed refresh restarted the day's wait");
 // A DX9 reset recreates ImGui, whose clock starts again.
 ImGui::GetCurrentContext()->Time = 0; j.h.Frame(0, 2);
 Check(j.row("rk-join")->detail.find("23") != std::string::npos, "The day's wait did not survive the interface clock restarting");
}

// Hidden while a choice is on its way: a refusal is said once Ember shows
// again, and a choice that went through counts its wait from its answer.
void HiddenDuringChoiceJourney() {
 Journey j; Open(j);
 AnswerStanding(j, Ranked(5, true, true));
 j.h.Choose("rk-stop"); j.h.shell.Navigation().ConfirmSelected(true); j.h.Press(MenuInput::Select);
 Hidden(j);
 AnswerChoice(j, Standing(), "choice_too_soon", false);
 for (int i = 0; i < 3; ++i) Hidden(j);
 j.h.Frame(0, 2);
 Check(j.status == loc::T("rankings.failure.too_soon"), "A refusal while hidden was not said");
 // Went through while hidden, an hour before Ember shows again.
 j.h.Screen("online"); j.h.Choose("rankings");
 AnswerStanding(j, Ranked(5, true, true));
 j.h.Choose("rk-stop"); j.h.shell.Navigation().ConfirmSelected(true); j.h.Press(MenuInput::Select);
 Hidden(j);
 Standing out; out.kind = Standing::Kind::OptedOut; out.changeIn = 24 * 3600;
 AnswerChoice(j, out, "", false);
 j.h.view.rankings.nowMs += 3600 * 1000;
 Hidden(j);
 j.h.Frame(0, 2);
 Check(j.row("rk-join") && j.row("rk-join")->detail.find("23") != std::string::npos, "Time hidden was not counted in the day's wait");
}

void NoAccountJourney() {
 Journey j; Open(j);
 Standing none;
 AnswerStanding(j, none);
 Check(j.row(DiscordConnectScreen) != nullptr && !j.row("rk-stop"), "No Connect Discord for a player without an account");
 j.h.Choose(DiscordConnectScreen);
 Check(j.h.shell.Navigation().Screen() == DiscordConnectScreen, "Connect Discord did not open");
 j.h.Press(MenuInput::Back);
 Check(j.h.shell.Navigation().Screen() == "rankings", "Back from Connect Discord did not return to Rankings");
}

void UnavailableJourney() {
 Journey j; Open(j);
 AnswerStanding(j, Standing(), "ranking_unavailable");
 Check(j.row("rk-unavailable") && j.rows.size() == 1, "A service without rankings shows more than its card");
}

void BoardJourney() {
 Journey j; Open(j);
 AnswerStanding(j, Ranked(7, true, true));
 j.h.Choose("rk-players");
 Check(j.h.shell.Navigation().Screen() == "rankings-board" && Sent(j, Op::RankingBoard).size() == 1, "Players by class did not open and read the board");
 auto board = std::make_shared<std::vector<BoardEntry>>();
 board->push_back({{"Player 2", CountryCode::Parsed("JP")}, 7, false});
 board->push_back({{"Player 1", CountryCode::Parsed("GB")}, 7, true});
 board->push_back({{"Player 3", CountryCode()}, 3, false});
 auto& status = j.h.view.rankings;
 status.board.value = board; status.board.loaded = true; ++status.board.finished; j.h.Frame(0, 2);
 const auto& nav = j.h.shell.Navigation();
 // The classes stand down the side, highest first, and the board opens on yours with its players beside it.
 std::vector<std::string> ids, expected{"rkb-you"};
 for (const auto& row : j.rows) ids.push_back(row.id);
 for (int band = SkillBadge::Classes; band >= 1; --band) expected.push_back("rkb-c:" + std::to_string(band));
 expected.insert(expected.end(), {"rkb-p:0", "rkb-p:1"});
 Check(ids == expected, "The board is not its classes, highest first, then the players of the class on show");
 Check(nav.Focus() == "rkb-c:7" && j.row("rkb-c:3")->enabled && !j.row("rkb-c:9")->enabled, "The board did not open on your class, or a class without players can be chosen");
 Check(j.row("rkb-p:1")->valueHighlighted && !j.row("rkb-p:0")->valueHighlighted, "Your own row is not marked");
 // A on a class goes into its players at your own; Back returns to the class, not off the board.
 j.h.Choose("rkb-c:7");
 Check(nav.Focus() == "rkb-p:1", "A on your class did not go to your own row");
 j.h.Press(MenuInput::Back);
 Check(nav.Screen() == "rankings-board" && nav.Focus() == "rkb-c:7", "Back from a class's players did not return to the class");
 // Another class on the side shows its own players.
 j.h.Choose("rkb-c:3");
 Check(nav.Focus() == "rkb-p:2" && j.row("rkb-p:2") && !j.row("rkb-p:0"), "A on another class did not show its players");
 // A on a player opens their profile by the name and flag the board lists them under, shown in their class; Back returns to the board.
 Check(!j.row("rkb-p:2")->info && j.row("rkb-p:2")->hint == loc::T("room.member_card") && j.row("rkb-you")->info, "A board's player is not a row that opens a card");
 j.h.Choose("rkb-p:2");
 Check(nav.Screen() == "player-card", "A on a ranked player did not open their profile");
 j.h.Frame(0, 2);
 const commands::ProfileOpen* opened = nullptr;
 for (const auto& a : j.h.actions) if (const auto* open = As<commands::ProfileOpen>(a)) opened = open;
 Check(opened && opened->key == netplay::profiles::Key::OfName("Player 3", CountryCode()) && opened->known.badge == SkillBadge::OfClass(3, true), "A ranked player was not asked for by name and flag with their class");
 j.h.Press(MenuInput::Back);
 Check(nav.Screen() == "rankings-board", "Back from a ranked player's profile did not return to the board");
 // Back on Rankings, nothing is read again; Options on the board reads the board.
 j.h.Press(MenuInput::Options);
 Check(Sent(j, Op::RankingBoard).size() == 2, "Options did not read the board again");
 // On the tab strip a board arriving leaves the pad there; Down comes back to the row under the strip.
 for (int i = 0; i < 16 && !nav.TabsFocused(); ++i) j.h.Press(MenuInput::Up);
 Check(nav.TabsFocused(), "Up on the board did not reach the tabs");
 const std::string under = nav.Remembered();
 ++status.board.finished; j.h.Frame(0, 2);
 Check(nav.TabsFocused() && nav.Focus().empty(), "A board arriving pulled the pad off the tab strip");
 j.h.Press(MenuInput::Down);
 Check(!nav.TabsFocused() && nav.Focus() == under, ("Down from the tabs did not come back to the row under them: " + nav.Focus()).c_str());
 j.h.Press(MenuInput::Back);
 j.h.Press(MenuInput::Back);
 Check(nav.Screen() == "rankings" && Sent(j, Op::RankingStanding).size() == 1, "Coming back from the board read the standing again");
}
}

// Away from Rankings, the profile card's standing is read once a session: a
// read the queue refused is asked again, and once one goes out, no more.
void ProfileReadJourney() {
 Journey j;
 auto& id = j.h.view.identity;
 const std::string emberId = id.emberId;
 // The service becomes usable on Home; with no Ember ID known yet nothing is read.
 id.emberId.clear();
 j.h.Screen("home"); j.h.Frame(0, 2); j.answerIdentityUntilIdle();
 Check(Sent(j, Op::RankingStanding).empty(), "The standing was read before the Ember ID was known");
 id.emberId = emberId;
 j.h.accept = false; j.h.Frame();
 Check(Sent(j, Op::RankingStanding).size() == 1, "Home did not ask for the standing");
 j.h.accept = true; j.h.Frame();
 Check(Sent(j, Op::RankingStanding).size() == 2, "A refused read was not asked again");
 j.h.Frame(0, 30);
 Check(Sent(j, Op::RankingStanding).size() == 2, "The standing was read again after one went out");
 // A failed read is not tried again either, and nothing is listed without a visit.
 AnswerStanding(j, Standing(), "unavailable"); j.h.Frame(0, 30);
 Check(Sent(j, Op::RankingStanding).size() == 2 && Sent(j, Op::RankingChoose).empty(), "Home read again after a failure, or sent a listing");
}

int main() {
 try {
  ProfileReadJourney();
  StandingJourney(); ChoiceJourney(); DeveloperJourney(); LeaveDuringChoiceJourney(); FreshnessJourney(); HiddenDuringChoiceJourney(); NoAccountJourney(); UnavailableJourney(); BoardJourney();
  std::cout << "Rankings journeys passed.\n";
  return 0;
 } catch (const std::exception& e) { std::cerr << e.what() << "\n"; return 1; }
}

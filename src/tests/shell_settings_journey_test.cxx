// The settings' journeys that cross screens: the one rule for the settings a
// room leaves open, pad and pointer alike; Retry saving, the shell's own row,
// drawn and reached on every kind of screen; a Settings panel opened from the
// rail of another; and a save that goes on while Ember is hidden.
#include "shell_journey_support.hxx"
#include "shell_additional_journeys.hxx"
#include <algorithm>
#include <cfloat>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
namespace {
using Box = std::pair<ImVec2, ImVec2>;
// What the shell drew on its last frame: the rows (SetMenuEntriesProbe) and
// the boxes of what reports them (SetMenuCardProbe), while it is alive.
struct Drawn {
 std::vector<MenuEntry> rows;
 std::map<std::string, Box> boxes;
 Drawn() {
  SetMenuEntriesProbe([this](const std::vector<MenuEntry>& shown) { rows = shown; });
  SetMenuCardProbe([this](const char* id, ImVec2 min, ImVec2 max) { boxes[id] = {min, max}; });
 }
 ~Drawn() { SetMenuEntriesProbe({}); SetMenuCardProbe({}); }
 const MenuEntry* Row(const char* id) const {
  const auto e = std::find_if(rows.begin(), rows.end(), [&](const MenuEntry& r) { return r.id == id; });
  return e == rows.end() ? nullptr : &*e;
 }
 bool Open(const char* id) const { const auto* e = Row(id); return e && e->enabled; }
 std::string Value(const char* id) const { const auto* e = Row(id); return e ? e->value : std::string(); }
 // Inside the window, with a size: drawn where the player sees it.
 bool Shown(const char* id) const {
  const auto b = boxes.find(id);
  if (b == boxes.end()) return false;
  const auto size = ImGui::GetIO().DisplaySize;
  return b->second.second.x > b->second.first.x && b->second.second.y > b->second.first.y &&
   b->second.first.x >= 0 && b->second.first.y >= 0 && b->second.second.x <= size.x && b->second.second.y <= size.y;
 }
 ImVec2 Centre(const char* id) const {
  const auto& b = boxes.at(id);
  return ImVec2((b.first.x + b.second.x) * .5f, (b.first.y + b.second.y) * .5f);
 }
};
// The left button pressed at `from`, moved by (dx, dy) and let go.
void Drag(Harness& h, ImVec2 from, float dx, float dy) {
 auto& io = ImGui::GetIO();
 io.AddMousePosEvent(from.x, from.y); h.Frame();
 io.AddMouseButtonEvent(0, true); h.Frame();
 io.AddMousePosEvent(from.x + dx, from.y + dy); h.Frame(); h.Frame();
 io.AddMouseButtonEvent(0, false); h.Frame();
 io.AddMousePosEvent(1, 1); h.Frame();
}
void Click(Harness& h, ImVec2 at) { Drag(h, at, 0, 0); }
std::size_t RoomSaves(const Harness& h, std::size_t from) {
 return static_cast<std::size_t>(std::count_if(h.actions.begin() + static_cast<std::ptrdiff_t>(from), h.actions.end(), [](const ShellAction& a) { return Is<commands::RoomSettings>(a); }));
}
// A room this player has joined, healthy, with its own member.
void InRoom(Harness& h, std::uint64_t epoch) {
 JoinedRoom(h, epoch); h.view.session.generation.room = 1; h.view.session.control = sf4e::netplay::Health::Healthy; h.view.room.host = 1;
 sf4e::room::Member local; local.id = 1; local.name = "Local"; h.view.room.members.push_back(local);
 h.Frame();
}

// The settings a room leaves open change by one rule (ShellView::
// CanEditRoomSettings), whatever changes them: while this player fights, Room
// layout's rows take no Right, its picture's grip drags nothing and the board's
// Hide hides nothing, and nothing is saved; once the fight is over the row and
// the grip both change the layout, and each change is saved.
void RoomSettingsFollowOneRule() {
 using namespace sf4e;
 Harness h; h.Frame();
 InRoom(h, 21);
 h.view.atMainMenu = false; h.view.session.match = netplay::MatchState::Playing; h.Frame();
 Check(!h.view.CanEditRoomSettings(), "A room mid-fight left its settings open");
 Drawn drawn;
 h.Screen("tab-interface/room-layout");
 const std::string column = drawn.Value("arrange-column");
 const auto first = h.actions.size();
 Check(!drawn.Open("arrange-column") && !drawn.Open("arrange-split"), "Room layout's rows were open while the room's settings were closed");
 h.shell.Navigation().Prefer("arrange-column"); h.Frame();
 h.Press(MenuInput::Right); h.Wait(1); h.Frame();
 Check(drawn.Value("arrange-column") == column, "Right changed a closed Room layout row");
 Check(drawn.Shown("##room-column"), "The layout's picture did not show its column grip while closed");
 Drag(h, drawn.Centre("##room-column"), -120, 0); h.Wait(1); h.Frame();
 Check(drawn.Value("arrange-column") == column, "The picture's grip dragged the column while the room's settings were closed");
 // The board's Hide is the same layout.
 h.Screen("room"); h.Frame();
 Check(drawn.Row("room-hide-members") && !drawn.Open("room-hide-members"), "The board's Hide was open while the room's settings were closed");
 h.shell.Navigation().Prefer("room-hide-members"); h.Frame(); h.Press(MenuInput::Select); h.Frame();
 Check(drawn.Row("room-hide-members") && !drawn.Row("room-show-members"), "The board's Hide hid Members while the room's settings were closed");
 Check(RoomSaves(h, first) == 0, "A closed room setting was saved");
 // The fight over (the game still running the watched match): the row and the grip both work, and save.
 h.view.session.match = netplay::MatchState::None;
 h.Screen("tab-interface/room-layout");
 Check(drawn.Open("arrange-column"), "Room layout's rows stayed closed after the fight");
 h.shell.Navigation().Prefer("arrange-column"); h.Frame();
 const auto second = h.actions.size();
 h.Press(MenuInput::Right); h.Wait(1); h.Frame();
 const std::string stepped = drawn.Value("arrange-column");
 Check(stepped != column && RoomSaves(h, second) == 1, "Right on Room layout's column did not change and save it after the fight");
 h.view.preferences = std::get<commands::RoomSettings>(h.actions.back()).preferences; h.Frame();
 const auto third = h.actions.size();
 Drag(h, drawn.Centre("##room-column"), -120, 0); h.Wait(1); h.Frame();
 Check(drawn.Value("arrange-column") != stepped && RoomSaves(h, third) == 1, "The picture's grip did not drag and save the column after the fight");
}

// A watcher's match is Playing as a fighter's is, but the game is only watched
// (ShellView::watchedGame), so the room's settings stay open: the board's Hide
// folds Members and is saved.
void WatcherHidesRoomPanels() {
 using namespace sf4e;
 Harness h; h.Frame();
 InRoom(h, 22);
 h.view.atMainMenu = false; h.view.session.match = netplay::MatchState::Playing; h.view.watchedGame = {0, 7};
 Check(h.view.CanEditRoomSettings(), "Watching a game closed the room's settings");
 Drawn drawn;
 h.Screen("room"); h.Frame();
 Check(drawn.Open("room-hide-members"), "The board's Hide was closed while watching a game");
 const auto first = h.actions.size();
 h.shell.Navigation().Prefer("room-hide-members"); h.Frame(); h.Press(MenuInput::Select); h.Wait(1); h.Frame();
 Check(drawn.Row("room-show-members") && !drawn.Row("room-hide-members"), "The board's Hide did not hide Members while watching a game");
 const auto* saved = Last<commands::RoomSettings>(h.actions);
 Check(RoomSaves(h, first) == 1 && saved && !saved->preferences.roomShowMembers, "Hide while watching a game was not saved");
}

// The retry row a failed save adds to every screen is the shell's own
// (MenuEntry::footer): drawn on screen and reached with the pad on a list
// (the Ember ID, rankings and replays), on a body of its own that knows
// nothing of it (a closed Settings tab, the awards wall), and in a room,
// where it is open for the room's own settings, which the room saves.
void RetrySaveOnPanelScreens() {
 using namespace sf4e;
 const auto reach = [](Harness& h) {
  for (int i = 0; i < 40 && h.shell.Navigation().Focus() != "retry-save"; ++i) h.Press(MenuInput::Down);
  return h.shell.Navigation().Focus() == "retry-save";
 };
 for (const char* screen : {"identity", "rankings", "replays", "tab-access", "awards"}) {
  Harness h; h.Frame();
  h.Screen("tab-interface/screen"); h.FocusOn("scale"); h.Press(MenuInput::Right);
  h.view.settingsError = "Disk unavailable"; h.Frame(0, 45);
  Drawn drawn;
  h.Screen(screen);
  const std::string where = std::string(" on ") + screen;
  Check(reach(h), ("The pad did not reach Retry saving" + where).c_str());
  h.Frame();
  Check(drawn.Shown("retry-save") && drawn.Open("retry-save"), ("Retry saving was not drawn, or not open," + where).c_str());
  const auto mark = h.actions.size();
  h.Press(MenuInput::Select); h.Frame();
  const bool saved = std::any_of(h.actions.begin() + static_cast<std::ptrdiff_t>(mark), h.actions.end(), [](const ShellAction& a) { return Is<commands::SavePreferences>(a); });
  Check(saved && h.shell.Navigation().Screen() == screen, ("Retry saving did not retry the save" + where).c_str());
 }
 // A room's own settings: their save failed, the retry is open in the room and goes out as the room's request.
 Harness h; h.Frame();
 InRoom(h, 22);
 Drawn drawn;
 h.Screen("tab-interface/room-layout"); h.shell.Navigation().Prefer("arrange-column"); h.Frame();
 h.accept = false; h.Press(MenuInput::Right); h.Wait(1); h.Frame(); h.accept = true;
 Check(reach(h), "The pad did not reach Retry saving after a room setting failed to save");
 h.Frame();
 Check(drawn.Shown("retry-save") && drawn.Open("retry-save"), "Retry saving was not drawn, or not open, for a room setting's failed save");
 // Up leaves it for the panel's rows, and Down comes back.
 h.Press(MenuInput::Up);
 Check(h.shell.Navigation().Focus().compare(0, 8, "arrange-") == 0, "Up from Retry saving did not return to the panel's rows");
 Check(reach(h), "Down from the panel's rows did not return to Retry saving");
 const auto mark = h.actions.size();
 h.Press(MenuInput::Select); h.Frame();
 Check(RoomSaves(h, mark) == 1 && Is<commands::RoomSettings>(h.actions.back(), [](const commands::RoomSettings& s) { return s.preferences.roomColumn == netplay::DefaultRoomColumn + netplay::RoomColumnStep; }),
  "Retry saving did not send the room setting again in the room's own request");
}

// Opening another panel from the rail of the one open replaces it, and its
// tab's focus moves to its head in the same step: Back from Room layout,
// opened from Match HUD's rail, lands on Room layout's head.
void PanelFromRailFocusesHead() {
 Harness h; h.Frame();
 Drawn drawn;
 h.Screen("tab-interface"); h.Choose("tab-interface/match-hud");
 Check(h.shell.Navigation().Screen() == "tab-interface/match-hud", "Select on Match HUD's head did not open it");
 h.Frame();
 Click(h, drawn.Centre("tab-interface/room-layout"));
 Check(h.shell.Navigation().Screen() == "tab-interface/room-layout", "Room layout's head on the rail did not open it");
 h.Press(MenuInput::Back);
 Check(h.shell.Navigation().Screen() == "tab-interface" && h.shell.Navigation().Focus() == "tab-interface/room-layout",
  "Back from a panel opened on the rail did not land on its head");
 h.Press(MenuInput::Back);
 Check(h.shell.Navigation().Screen() == "home", "Back from the tab did not return Home");
}

// A setting left unsaved when Ember hides saves while it is hidden, and the
// runtime's acknowledgment is taken there too: a new main chosen, Ember
// hidden at once, the save goes out hidden, and once the snapshot holds it
// the main-character screen has returned to Profile before Ember shows again.
void SaveWhileHidden() {
 using namespace sf4e;
 Harness h; h.Frame();
 const auto hidden = [&](float seconds) {
  auto& io = ImGui::GetIO(); io.DeltaTime = seconds; SetMenuInput({0, 0}); ImGui::NewFrame();
  h.shell.Background(h.view, h.view.room, [&](ShellAction a) { h.actions.push_back(a); return h.accept; });
  ImGui::Render();
 };
 const int* order = selection::RosterDisplayOrder;
 const int main = order[2] != h.view.preferences.mainFighter ? order[2] : order[3];
 const std::string portrait = "main-" + std::to_string(main);
 h.Screen("profile"); h.Choose("main-character"); h.FocusOn(portrait.c_str());
 const auto mark = h.actions.size();
 h.Press(MenuInput::Select);
 Check(h.actions.size() == mark && h.shell.Navigation().Screen() == "main-character", "The main was saved before Ember hid");
 hidden(1); hidden(1.f / 60);
 const auto sent = std::find_if(h.actions.begin() + static_cast<std::ptrdiff_t>(mark), h.actions.end(), [](const ShellAction& a) { return Is<commands::SavePreferences>(a); });
 const auto* save = sent != h.actions.end() ? As<commands::SavePreferences>(*sent) : nullptr;
 Check(save && save->preferences.mainFighter == main, "A setting left unsaved was not saved while Ember was hidden");
 Check(h.shell.Navigation().Screen() == "main-character", "The main-character screen closed before the save was acknowledged");
 h.view.preferences = save->preferences; hidden(1.f / 60);
 Check(h.shell.Navigation().Screen() == "profile", "The save's acknowledgment was not taken while Ember was hidden");
 const auto after = h.actions.size();
 h.Frame(0, 40);
 Check(std::none_of(h.actions.begin() + static_cast<std::ptrdiff_t>(after), h.actions.end(), [](const ShellAction& a) { return Is<commands::SavePreferences>(a); }),
  "The save went out again once Ember showed");
}

// Interface size steps below 1.00x with Left (pad or keys) down to 0.70x, where it stops; every step shows as
// its value, the size saved is the one the preferences accept, and its value panel offers every size.
void InterfaceSizeBelowOne() {
 using namespace sf4e;
 Harness h; h.Frame();
 Drawn drawn;
 h.Screen("tab-interface/screen"); h.FocusOn("scale");
 Check(drawn.Value("scale") == "1.00x", "Interface size does not start at 1.00x");
 h.Press(MenuInput::Left);
 Check(drawn.Value("scale") == "0.95x", "Left from 1.00x did not step to 0.95x");
 for (int i = 0; i < 8; ++i) h.Press(MenuInput::Left);
 Check(drawn.Value("scale") == "0.70x", "Interface size did not stop at 0.70x");
 h.Frame(0, 45);
 Check(Is<commands::SavePreferences>(h.actions.back(), [](const commands::SavePreferences& s) { return s.preferences.interfaceScale == netplay::MinInterfaceScale && s.preferences.Valid(); }),
  "The least Interface size was not saved as a valid preference");
 // Right steps it back up.
 h.view.preferences = std::get<commands::SavePreferences>(h.actions.back()).preferences; h.Frame();
 h.Press(MenuInput::Right);
 Check(drawn.Value("scale") == "0.75x", "Right from 0.70x did not step to 0.75x");
 Check(drawn.Row("scale") && drawn.Row("scale")->detail.find(loc::T("settings.interface_size_detail")) != std::string::npos, "Interface size does not say that below 1.00x fits more");
 // Its value panel lists every size, 0.70x to 1.50x, and opens on the one shown, below 1.00x too; a pick is that size.
 const auto* scale = drawn.Row("scale");
 Check(scale && scale->choices.size() == 17 && scale->choices.front().label == "0.70x" && scale->choices.back().label == "1.50x" && scale->chosen == "#1",
  "Interface size's value panel does not list 0.70x to 1.50x from the size shown");
 h.Press(MenuInput::Select);
 Check(h.shell.Navigation().Choosing() && h.shell.Navigation().ChoiceIndex() == 1, "Select on Interface size below 1.00x did not open its value panel on 0.75x");
 for (int i = 0; i < 5; ++i) h.Press(MenuInput::Right);
 h.Press(MenuInput::Select); h.Frame();
 Check(!h.shell.Navigation().Choosing() && drawn.Value("scale") == "1.00x", "1.00x picked from the value panel at 0.75x is not the size shown");
}
// Training controls width ends Gameplay > Training, starts at Auto, steps
// 40% to 80% by 5 and stops at both ends; each step saves a valid preference,
// and its value panel lists Auto then every share.
void TrainingWidthRow() {
 using namespace sf4e;
 Harness h; h.Frame();
 Drawn drawn;
 h.Screen("tab-gameplay/training"); h.FocusOn("training-width");
 Check(drawn.Value("training-width") == loc::T("settings.training_width.auto"), "Training controls width does not start at Auto");
 h.Press(MenuInput::Left);
 Check(drawn.Value("training-width") == loc::T("settings.training_width.auto"), "Left from Auto went past it");
 h.Press(MenuInput::Right);
 Check(drawn.Value("training-width") == "40%", "Right from Auto did not step to 40%");
 for (int i = 0; i < 12; ++i) h.Press(MenuInput::Right);
 Check(drawn.Value("training-width") == "80%", "Training controls width did not stop at 80%");
 h.Frame(0, 45);
 Check(Is<commands::SavePreferences>(h.actions.back(), [](const commands::SavePreferences& s) { return s.preferences.trainingWidth == netplay::MaxTrainingWidth && s.preferences.Valid(); }),
  "The widest Training controls width was not saved as a valid preference");
 const auto* row = drawn.Row("training-width");
 Check(row && row->choices.size() == 10 && row->choices.front().label == loc::T("settings.training_width.auto") && row->choices[1].label == "40%" && row->choices.back().label == "80%",
  "Training controls width's value panel does not list Auto, then 40% to 80%");
 Check(row && row->detail.find(loc::T("settings.training_width_detail")) != std::string::npos, "Training controls width does not say what it does");
 // The hint bar names the row's Left/Right; on the tab strip it names none of the row's.
 std::map<std::string, std::string> bar;
 SetMenuCardTextProbe([&](const std::string& id, const std::string& text) { bar[id] = text; });
 h.Frame();
 Check(!bar["hint-adjust"].empty(), "The hint bar does not name Left/Right on Training controls width");
 auto& nav = h.shell.Navigation();
 for (int i = 0; i < 30 && !nav.TabsFocused(); ++i) h.Press(MenuInput::Up);
 bar.clear(); h.Frame();
 Check(nav.TabsFocused() && nav.Row() != "" && bar.count("hint-select") && bar["hint-select"].empty() && bar["hint-adjust"].empty(),
  "On the tab strip the hint bar still names a row's Select or Left/Right");
 SetMenuCardTextProbe({});
}
// Look's Background artwork row is a saved on/off preference after TV mode,
// on by default: Left saves it off, Right on again, and the row shows the
// saved choice.
void MenuArtworkRow() {
 using namespace sf4e;
 Harness h; h.Frame();
 Drawn drawn;
 Check(netplay::PlayerPreferences().menuArtwork, "Background artwork is not on by default");
 h.Screen("tab-interface/screen");
 const auto* row = drawn.Row("menu-artwork");
 Check(!drawn.rows.empty() && drawn.rows.back().id == "menu-artwork" && row && row->label == loc::T("settings.menu_artwork") &&
  row->value == loc::T("common.on") && row->detail == loc::T("settings.menu_artwork_detail"), "Screen & text's Background artwork row is missing or out of place");
 h.FocusOn("menu-artwork"); h.Press(MenuInput::Left); h.Frame(0, 45);
 Check(Is<commands::SavePreferences>(h.actions.back(), [](const commands::SavePreferences& s) { return !s.preferences.menuArtwork; }),
  "Left on Background artwork did not save it off");
 h.view.preferences = std::get<commands::SavePreferences>(h.actions.back()).preferences; h.Frame();
 Check(drawn.Value("menu-artwork") == loc::T("common.off"), "The Background artwork row did not show the saved choice");
 h.Press(MenuInput::Right); h.Frame(0, 45);
 Check(Is<commands::SavePreferences>(h.actions.back(), [](const commands::SavePreferences& s) { return s.preferences.menuArtwork; }),
  "Right on Background artwork did not save it on");
}
// Vulkan (VulkanRows.hxx): the switch saves on its own; the DXVK rows are greyed
// and say why while it is off; a change says it waits for the next start; a
// row steps through its values and saves; a start that fell back to Direct3D 9
// says so once.
void VulkanRowsJourney() {
 using namespace sf4e;
 {
 Harness h; h.view.canEditPreferences = true; h.view.dxvk.version = "v3.1.1"; h.Frame();
 Drawn drawn;
 h.Screen("tab-system/vulkan");
 const auto* hud = drawn.Row("dxvk-hud");
 Check(hud && !hud->enabled && hud->detail.find(loc::T("vulkan.needs_on")) != std::string::npos, "The HUD row is not greyed with its reason while Vulkan is off");
 h.FocusOn("vulkan"); h.Press(MenuInput::Right); h.Frame(0, 45);
 Check(Is<commands::SavePreferences>(h.actions.back(), [](const commands::SavePreferences& s) { return s.preferences.dxvk.enabled; }), "Turning Vulkan on did not save it");
 h.view.preferences = std::get<commands::SavePreferences>(h.actions.back()).preferences; h.Frame();
 Check(drawn.Row("vulkan")->detail.find(loc::T("player.game_reads_pending")) != std::string::npos, "Vulkan turned on does not say it waits for a restart");
 Check(drawn.Open("dxvk-hud"), "The HUD row stayed greyed with Vulkan on");
 h.FocusOn("dxvk-hud"); h.Press(MenuInput::Right); h.Frame(0, 45);
 Check(Is<commands::SavePreferences>(h.actions.back(), [](const commands::SavePreferences& s) { return s.preferences.dxvk.hud == netplay::DxvkHud::Fps; }), "Right on the HUD row did not save FPS");
 h.view.preferences = std::get<commands::SavePreferences>(h.actions.back()).preferences; h.Frame();
 h.Screen("tab-system/vulkan-options");
 Check(drawn.Row("dxvk-vsync") && !drawn.Row("dxvk-vsync")->adjustable, "VSync can be changed");
 Check(!drawn.Open("dxvk-latency-tolerance"), "Latency tolerance is open without Latency sleep on");
 h.FocusOn("dxvk-frame-cap"); h.Press(MenuInput::Right); h.Frame(0, 45);
 Check(Is<commands::SavePreferences>(h.actions.back(), [](const commands::SavePreferences& s) { return s.preferences.dxvk.maxFrameRate == 120; }), "The first cap after Off is not 120");
 }
 // A build that carries no DXVK (no version) has no Vulkan rows to open.
 {
 Harness none; none.view.canEditPreferences = true; none.Frame();
 Drawn drawn;
 none.Screen("tab-system/vulkan");
 Check(!drawn.Row("vulkan") && !drawn.Row("dxvk-hud"), "A build without DXVK shows the Vulkan rows");
 none.Screen("tab-system/vulkan-options");
 Check(!drawn.Row("dxvk-vsync") && !drawn.Row("dxvk-frame-cap"), "A build without DXVK shows the Vulkan options rows");
 }
 // The notice: once, for a start that fell back.
 {
 Harness fell; fell.view.dxvk.outcome = dxvk::Outcome::NoVulkan; fell.view.dxvk.started.enabled = true;
 fell.Screen("home"); fell.Frame(0, 3);
 Check(fell.shell.NoticeOpen(), "A start that fell back to Direct3D 9 did not say so");
 fell.Press(MenuInput::Select); fell.Frame(0, 30);
 Check(!fell.shell.NoticeOpen(), "The fallback notice came back");
 }
 {
 Harness used; used.view.dxvk.outcome = dxvk::Outcome::InUse; used.Screen("home"); used.Frame(0, 3);
 Check(!used.shell.NoticeOpen(), "Vulkan in use opened a notice");
 }
}
// A row is a switch because its builder says so, not because its value reads
// On: the describe-button reminder (Auto, On or Off) reading On is no switch,
// and its Select lists all three.
void SwitchesAreDeclared() {
 using namespace sf4e;
 Harness h; h.view.preferences.speech.enabled = true; h.view.preferences.speech.remind = netplay::SpeechPreferences::Always; h.Frame();
 Drawn drawn;
 h.Screen("tab-access/speech");
 const auto* speech = drawn.Row("speech");
 const auto* remind = drawn.Row("speech-remind");
 Check(speech && MenuValueIsToggle(*speech), "Speech is not drawn as a switch");
 Check(remind && remind->value == loc::T("common.on") && !MenuValueIsToggle(*remind), "The reminder reading On was drawn as a switch");
 Check(remind && remind->choices.size() == 3, "The reminder's Select does not list Auto, On and Off");
}
// No Open step: Right on a rail head steps into the rows shown beside it,
// Left on a row it does not change steps back out to that head, and Left on
// a value still changes it.
void RightEntersLeftLeaves() {
 using namespace sf4e;
 Harness h; h.Frame();
 const auto& nav = h.shell.Navigation();
 h.Screen("tab-system"); h.FocusOn("tab-system/support"); h.Press(MenuInput::Right); h.Frame();
 Check(nav.Screen() == "tab-system/support", "Right on a rail head did not step into its rows");
 h.Press(MenuInput::Left); h.Frame();
 Check(nav.Screen() == "tab-system" && nav.Focus() == "tab-system/support", "Left on a row it does not change did not go back to its head");
 h.Screen("tab-interface/screen"); h.FocusOn("scale"); const auto saves = h.actions.size();
 h.Press(MenuInput::Right); h.Frame(0, 45); h.Press(MenuInput::Left); h.Frame(0, 45);
 Check(nav.Screen() == "tab-interface/screen" && h.actions.size() > saves, "Left on a value left the panel instead of changing it");
}
// Each setting has one home: no row id shows on two Settings panels. A link
// row names its setting and goes to it.
void OneHomePerSetting() {
 using namespace sf4e;
 Harness h; h.Frame();
 std::vector<MenuEntry> rows; SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown) { rows = shown; });
 std::set<std::string> seen;
 for (const char* tab : {"tab-account", "tab-controls", "tab-gameplay", "tab-interface", "tab-audio", "tab-access", "tab-system"}) {
  h.Screen(tab);
  std::vector<std::string> panels;
  for (const auto& head : rows) panels.push_back(head.id);
  Check(!panels.empty(), "A Settings tab has no panels");
  for (const auto& panel : panels) {
   h.Screen(panel.c_str());
   for (const auto& row : rows) {
    // A link out (LinkRow) is a way to a place, not a setting: Discord's server ends Connections and joins Ember's links on Support.
    if (row.id == "retry-save" || row.id.compare(0, 5, "link-") == 0) continue;
    Check(seen.insert(row.id).second, ("Setting " + row.id + " shows on two Settings panels").c_str());
   }
  }
 }
 for (const auto& [link, target] : {std::pair{"goto-tv", "tv"}, std::pair{"goto-scale", "scale"}}) {
  h.Screen("tab-access/help"); h.Choose(link); h.Frame();
  Check(h.shell.Navigation().Screen() == "tab-interface/screen" && h.shell.Navigation().Focus() == target, "A Help link did not go to its setting");
 }
 SetMenuEntriesProbe({});
}
}
// Each journey owns a Harness and with it the ImGui context, so they run one after another.
// Ember's links (platform::Links): Help & About lists them in the table's order after the problem report, and
// each asks for its own link; Home's corner draws them as icons at the right of the brand's band where the window
// has the room. The list wraps as it always did with them drawn; they belong to the aside with the player's card,
// so Up from the card reaches them, Left and Right stay among them and Down returns to the card. A narrow window
// draws none, so neither the pad nor the pointer has a row the other lacks.
void EmberLinks() {
 namespace loc = sf4e::loc;
 using sf4e::platform::Links;
 using sf4e::platform::ServiceAction;
 const auto row = [](const sf4e::platform::Link& link) { return std::string("link-") + link.id; };
 const auto asked = [](const Harness& h, const char* id) {
  return std::count_if(h.actions.begin(), h.actions.end(), [&](const ShellAction& a) {
   return Is<commands::Service>(a, [&](const commands::Service& s) { return s.service == ServiceAction::OpenLink && s.link && std::string(s.link->id) == id; }); });
 };
 {
  Harness h; Drawn drawn; h.Screen("about"); h.Frame(0, 3);
  const auto at = std::find_if(drawn.rows.begin(), drawn.rows.end(), [](const MenuEntry& e) { return e.id == "problem-report"; }) - drawn.rows.begin();
  bool ordered = at + static_cast<std::ptrdiff_t>(Links.size()) + 1 < static_cast<std::ptrdiff_t>(drawn.rows.size());
  for (std::size_t i = 0; ordered && i < Links.size(); ++i) {
   const MenuEntry& e = drawn.rows[static_cast<std::size_t>(at) + 1 + i];
   ordered = e.id == row(Links[i]) && e.confirm && e.label == loc::T(Links[i].label) && e.detail == loc::Tf(Links[i].detail, Links[i].address);
  }
  Check(ordered && drawn.rows[static_cast<std::size_t>(at) + 1 + Links.size()].id == "version", "Help & About does not list Ember's links in the table's order after the problem report");
  for (const auto& link : Links) {
   const auto before = h.actions.size();
   h.FocusOn(row(link).c_str()); h.Press(MenuInput::Select);
   Check(h.actions.size() == before, "A link opened before it was confirmed");
   h.Press(MenuInput::Right); h.Press(MenuInput::Select);
   Check(h.actions.size() == before + 1 && asked(h, link.id) == 1, "A link in Help & About did not ask for its own link");
  }
  h.view.services.lastAction = ServiceAction::OpenLink; h.view.services.lastLink = sf4e::platform::FindLink("kofi"); h.view.services.message = "Opened in your browser. Switch to it.";
  h.Frame(0, 2);
  Check(drawn.Row("link-kofi")->detail == h.view.services.message && drawn.Row("link-twitter")->detail == loc::Tf("about.twitter_detail", "x.com/kabiefox"),
   "The service's message did not show on the one link it was about");
 }
 {
  Harness h; Drawn drawn; h.Screen("home"); h.Frame(0, 3);
  // Home's corner draws only the links placed there; the rest stay in Help & About.
  std::vector<sf4e::platform::Link> home;
  for (const auto& link : Links)
   if (link.places == sf4e::platform::LinkPlaces::HomeAndAbout) home.push_back(link);
   else Check(!drawn.Row(row(link).c_str()) && !drawn.boxes.count(row(link)), "Home drew a link placed only in Help & About");
  bool placed = true;
  for (std::size_t i = 0; i < home.size(); ++i) {
   const auto id = row(home[i]);
   placed = placed && drawn.Shown(id.c_str()) && drawn.Row(id.c_str());
   if (i) placed = placed && drawn.boxes[id].first.x > drawn.boxes[row(home[i - 1])].second.x && drawn.Centre(id.c_str()).y == drawn.Centre(row(home[0]).c_str()).y;
  }
  Check(placed && drawn.Row("online") && drawn.boxes[row(home.back())].second.y <= drawn.boxes["online"].first.y, "Home does not draw the links as a row of icons over the list");
  Check(drawn.boxes[row(home.back())].second.x > ImGui::GetIO().DisplaySize.x * .6f, "Home's links are not at the right of the band");
  // The list wraps as it always did: Up from the top to the last row, Down from it to the top.
  h.shell.Navigation().Prefer("online"); h.Frame(0, 2);
  h.Press(MenuInput::Up);
  Check(h.shell.Navigation().Focus() == "news", "Up from Home's first row did not wrap to its last, with the links drawn");
  h.Press(MenuInput::Down);
  Check(h.shell.Navigation().Focus() == "online", "Down from Home's last row did not wrap to its first, with the links drawn");
  // The card and the links are one aside, moved by where they are drawn.
  h.shell.Navigation().Prefer("card"); h.Frame(0, 2);
  h.Press(MenuInput::Down);
  Check(h.shell.Navigation().Focus() == "card", "Down from the card left it");
  h.Press(MenuInput::Up);
  Check(h.shell.Navigation().Focus() == row(home[0]), "Up from the card did not reach the first link");
  h.Press(MenuInput::Up);
  Check(h.shell.Navigation().Focus() == row(home[0]), "Up from a link left the links");
  h.Press(MenuInput::Left);
  Check(h.shell.Navigation().Focus() == row(home[0]), "Left from the first link left the links");
  h.Press(MenuInput::Right); h.Press(MenuInput::Right);
  Check(h.shell.Navigation().Focus() == row(home[2]), "Right did not walk along the links");
  for (int i = 0; i < 5; ++i) h.Press(MenuInput::Right);
  Check(h.shell.Navigation().Focus() == row(home.back()), "Right left the links at their end");
  h.Press(MenuInput::Down);
  Check(h.shell.Navigation().Focus() == "card", "Down from a link did not return to the card");
  const auto before = h.actions.size();
  h.FocusOn("link-kofi"); h.Press(MenuInput::Select); h.Press(MenuInput::Right); h.Press(MenuInput::Select);
  Check(h.actions.size() == before + 1 && asked(h, "kofi") == 1, "A link on Home's corner did not ask the question Help & About's row asks");
 }
 {
  Harness h; Drawn drawn; h.imgui.io.DisplaySize = ImVec2(700, 960); h.Screen("home"); h.Frame(0, 3);
  bool any = false;
  for (const auto& link : Links) any = any || drawn.Row(row(link).c_str()) || drawn.boxes.count(row(link));
  Check(!any && drawn.Row("online"), "A narrow window drew or placed Home's corner links");
  for (int i = 0; i < 12; ++i) h.Press(MenuInput::Up);
  Check(h.shell.Navigation().Focus().compare(0, 5, "link-") != 0, "The pad reached a link the narrow window does not draw");
 }
}

// B142: at 1280x720 a long panel scrolls, and the pointer moving onto a lower
// row focuses it without scrolling the list, or the list would slide under a
// still pointer and the next small move would focus another row. Down on the
// pad still brings the focus into view.
void PointerFocusKeepsScroll() {
 const char* panels[] = {"tab-interface/screen", "tab-interface/room-layout", "tab-interface/match-hud", "tab-gameplay/defaults", "tab-controls/controller", "tab-controls/buttons"};
 const auto rows = [] {
  ImGuiWindow* found = nullptr;
  for (auto* w : GImGui->Windows) if (w->Active && std::strstr(w->Name, "settings rows")) found = w;
  return found;
 };
 Harness h; h.imgui.io.DisplaySize = ImVec2(1280, 720);
 ImGuiWindow* list = nullptr;
 for (const char* panel : panels) {
  h.Screen(panel); h.Frame(0, 3);
  if ((list = rows()) && list->ScrollMax.y > 0) break;
  list = nullptr;
 }
 Check(list != nullptr, "No settings panel scrolls at 1280x720");
 if (!list) return;
 auto& io = ImGui::GetIO();
 const std::string first = h.shell.Navigation().Focus();
 const ImVec2 low(list->InnerRect.GetCenter().x, list->InnerRect.Max.y - 12);
 // The first position gives ImGui no movement; the second moves.
 io.AddMousePosEvent(low.x, low.y - 2); h.Frame();
 io.AddMousePosEvent(low.x, low.y); h.Frame(0, 3);
 Check(h.shell.Navigation().Focus() != first, "The pointer on a lower row did not focus it");
 Check(list->Scroll.y == 0, "The pointer focusing a row scrolled the list");
 io.AddMousePosEvent(low.x + 2, low.y); h.Frame(0, 3);
 Check(list->Scroll.y == 0, "A small pointer move scrolled the list");
 io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); h.Frame();
 for (int i = 0; i < 30 && list->Scroll.y == 0; ++i) h.Press(MenuInput::Down);
 Check(list->Scroll.y > 0, "Down on the pad did not scroll the focus into view");
}

// B142 review: the flag is how the focus last moved. Hover a card, then
// type a letter: the focus jumps by code to a country below the fold, and the
// list scrolls to it.
void TypedLetterScrollsAfterPointer() {
 // Narrow, the countries stand under the letters, below the fold.
 Harness h; h.imgui.io.DisplaySize = ImVec2(560, 420);
 h.Screen("tab-account/country"); h.Choose("country"); h.Frame(0, 3);
 Check(h.shell.Navigation().Screen() == "country", "The country picker did not open");
 ImGuiWindow* list = nullptr;
 for (auto* w : GImGui->Windows) if (w->Active && w->ScrollMax.y > 0 && std::strstr(w->Name, "EmberShell/")) list = w;
 Check(list != nullptr, "The narrow country picker does not scroll");
 if (!list) return;
 auto& io = ImGui::GetIO();
 const ImVec2 high(list->InnerRect.Min.x + 60, list->InnerRect.Min.y + 30);
 io.AddMousePosEvent(high.x, high.y + 2); h.Frame();
 io.AddMousePosEvent(high.x, high.y); h.Frame(0, 3);
 const std::string hovered = h.shell.Navigation().Focus();
 Check(list->Scroll.y == 0, "Hovering a country scrolled the list");
 io.AddInputCharactersUTF8("Z"); h.Frame(0, 3);
 Check(h.shell.Navigation().Focus() != hovered && h.shell.Navigation().Focus().compare(0, 9, "country-Z") == 0, "Typing Z did not jump to a Z country");
 const MenuRect* at = h.shell.Navigation().PlacedNow(h.shell.Navigation().Focus());
 Check(at && at->y0 >= list->InnerRect.Min.y - 1 && at->y1 <= list->InnerRect.Max.y + 1, "A typed letter after the pointer did not scroll its country into view");
 io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); h.Frame();
}

// B142 r3: the pointer record ends when the focus leaves the pointed country:
// typing a far letter and then the pointed country's own letter comes back to
// it, and the list scrolls it into view.
void TypedLetterReturnsToPointedCountry() {
 Harness h; Drawn drawn; h.imgui.io.DisplaySize = ImVec2(560, 420);
 h.Screen("tab-account/country"); h.Choose("country"); h.Frame(0, 3);
 ImGuiWindow* list = nullptr;
 for (auto* w : GImGui->Windows) if (w->Active && w->ScrollMax.y > 0 && std::strstr(w->Name, "EmberShell/")) list = w;
 Check(list != nullptr, "The narrow country picker does not scroll");
 if (!list) return;
 auto& io = ImGui::GetIO();
 const auto inside = [&](const MenuRect* r) { return r && r->y0 >= list->InnerRect.Min.y - 1 && r->y1 <= list->InnerRect.Max.y + 1; };
 // The first country of a letter, scrolled up to by the wheel.
 std::string first;
 for (const auto& e : drawn.rows) if (first.empty() && e.id.size() == 10 && e.id.compare(0, 8, "country-") == 0 && std::isupper(static_cast<unsigned char>(e.id[8]))) first = e.id;
 Check(!first.empty(), "The picker shows no country");
 if (first.empty()) return;
 const ImVec2 over(list->InnerRect.Min.x + 20, list->InnerRect.Min.y + 20);
 for (int i = 0; i < 40 && !inside(h.shell.Navigation().PlacedNow(first)); ++i) {
  io.AddMousePosEvent(over.x, over.y); io.AddMouseWheelEvent(0, -1); h.Frame(0, 2);
 }
 const MenuRect* top = h.shell.Navigation().PlacedNow(first);
 Check(inside(top), "The first country could not be scrolled into view");
 if (!inside(top)) return;
 const ImVec2 mid((top->x0 + top->x1) * .5f, (top->y0 + top->y1) * .5f);
 io.AddMousePosEvent(mid.x, mid.y + 2); h.Frame();
 io.AddMousePosEvent(mid.x, mid.y); h.Frame(0, 3);
 Check(h.shell.Navigation().Focus() == first, "Hovering did not focus the first country");
 io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); h.Frame(0, 3);
 io.AddInputCharactersUTF8("Z"); h.Frame(0, 3);
 Check(h.shell.Navigation().Focus().compare(0, 9, "country-Z") == 0, "Typing Z did not jump to a Z country");
 const std::string initial(1, first[8]);
 io.AddInputCharactersUTF8(initial.c_str()); h.Frame(0, 3);
 Check(h.shell.Navigation().Focus() == first, "Typing the initial did not return to the pointed country");
 Check(inside(h.shell.Navigation().PlacedNow(first)), "Returning to the pointed country left it out of view");
}

// B142 r2: a click on a letter hands the focus to its first country by the
// shell's own move (Prefer), and the list scrolls that country into view.
void ClickedLetterScrollsToItsCountry() {
 Harness h; Drawn drawn; h.imgui.io.DisplaySize = ImVec2(560, 420);
 h.Screen("tab-account/country"); h.Choose("country"); h.Frame(0, 3);
 ImGuiWindow* list = nullptr;
 for (auto* w : GImGui->Windows) if (w->Active && w->ScrollMax.y > 0 && std::strstr(w->Name, "EmberShell/")) list = w;
 std::string letter;
 for (const auto& e : drawn.rows) if (e.id.compare(0, 7, "letter-") == 0) letter = e.id;
 const MenuRect* at = h.shell.Navigation().PlacedNow(letter);
 Check(list && at, "The narrow country picker did not scroll or place its last letter");
 if (!list || !at) return;
 Click(h, ImVec2((at->x0 + at->x1) * .5f, (at->y0 + at->y1) * .5f)); h.Frame(0, 3);
 const std::string& focus = h.shell.Navigation().Focus();
 const MenuRect* country = h.shell.Navigation().PlacedNow(focus);
 Check(focus.compare(0, 8, "country-") == 0, "A clicked letter did not focus its first country");
 Check(country && country->y0 >= list->InnerRect.Min.y - 1 && country->y1 <= list->InnerRect.Max.y + 1, "A clicked letter left its country out of view");
}

void SettingsJourneys() {
 ClickedLetterScrollsToItsCountry();
 TypedLetterScrollsAfterPointer();
 TypedLetterReturnsToPointedCountry();
 PointerFocusKeepsScroll();
 RoomSettingsFollowOneRule();
 WatcherHidesRoomPanels();
 RetrySaveOnPanelScreens();
 PanelFromRailFocusesHead();
 SaveWhileHidden();
 InterfaceSizeBelowOne();
 TrainingWidthRow();
 MenuArtworkRow();
 VulkanRowsJourney();
 EmberLinks();
 SwitchesAreDeclared();
 OneHomePerSetting();
 RightEntersLeftLeaves();
}

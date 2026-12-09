#pragma once
#include <functional>
#include <imgui.h>
#include "../common/NetworkLink.hxx"
#include "../common/ProductIdentity.hxx"
#include "../common/ReplayRequest.hxx"
#include "../common/SkillBadge.hxx"
#include "MenuNavigation.hxx"
#include "FontMetrics.hxx"
#include <array>
#include <chrono>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace sf4e { namespace ui {
// ImGui's default Latin range stops before typographic punctuation. Keep the
// HUD's unavailable marker and Latin and Cyrillic player names in the baked
// atlas, with the low quotes German, Polish and Czech open with. Characters
// beyond these (Chinese, Japanese and Korean names and chat) are added when
// text uses them: NoteUserText. Header scope so the catalog test can check
// glyph coverage without linking the UI.
constexpr ImWchar UiGlyphRanges[] = {0x0020, 0x017F, 0x0400, 0x04FF, 0x2013, 0x2014, 0x2018, 0x201E, 0x2026, 0x2026, 0};
enum class Tone { Neutral, Success, Pending, Error };
namespace palette {
// A theme colour (0xRRGGBB, ember::ShellTheme) as ImGui's, at `alpha` (0 to 255).
inline ImU32 Rgb(unsigned rgb, int alpha = 255) { return IM_COL32(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255, alpha); }
// The product's accent (Ember's orange in SF4 Ember), its text and its muted
// text. Read at static initialisation from the product's constant table.
inline const ImU32 Ember = Rgb(ember::Product().branding.accent);
inline const ImU32 Ivory = Rgb(ember::ProductTheme().text);
inline const ImU32 Muted = Rgb(ember::ProductTheme().muted);
// The same at `alpha` (0 to 255), and the theme's ink and shade (ShellTheme).
inline ImU32 EmberAt(int alpha) { return Rgb(ember::Product().branding.accent, alpha); }
inline ImU32 IvoryAt(int alpha) { return Rgb(ember::ProductTheme().text, alpha); }
inline ImU32 InkAt(int alpha) { return Rgb(ember::ProductTheme().ink, alpha); }
inline ImU32 ShadeAt(int alpha) { return Rgb(ember::ProductTheme().shade, alpha); }
// Ready/confirmed. Matches ToneColor(Tone::Success) so a ready seat and a
// success status are the same green rather than two near-identical ones.
constexpr ImU32 Ready = IM_COL32(164, 206, 160, 255);
// Purple: an Arcade room's colour in the room list, and a pair's on the arcade
// board (RoomPanelArcade.cxx, PairColor).
constexpr ImU32 Purple = IM_COL32(201, 160, 224, 255);
}
// Row and button text for an entry that can, or cannot, be activated right now.
inline ImVec4 EntryTextColor(bool enabled) { return ImGui::ColorConvertU32ToFloat4(palette::Rgb(enabled ? ember::ProductTheme().entryText : ember::ProductTheme().entryTextDisabled)); }
// Ember over a game the player watches (ShellView::SeeThrough) lets the game
// show through: the shell's window and the room board's and Chat's panels are
// lighter, and the menu art is left out. Their text keeps its own backing.
// With the game's picture in a corner instead, the menu is opaque.
constexpr float WatchedMatchWindowAlpha = .72f;
// The shell's window ground: the theme's ink at this opacity (ImGuiCol_WindowBg).
constexpr float WindowGroundAlpha = .97f;
// The watched game's picture in the menu's corner: its share of the screen's width and height.
constexpr float WatchedPictureShare = .25f;
// The same for a PlayerPreferences::pictureSpot: small (this share), medium or large.
inline float WatchedPictureShareFor(int spot) { const float shares[] = {WatchedPictureShare, .33f, .42f}; return shares[spot / 4 < 0 ? 0 : spot / 4 > 2 ? 2 : spot / 4]; }
// The picture's copy, at the largest share it is shown: the room board's cinema picture.
constexpr float WatchedPictureTaken = .62f;

// Call between frames. A true result requires backend font texture recreation.
// Text is drawn at `displayScale` times the player's Interface size (Scale(), from MinThemeScale to 3):
// over the game the larger of Windows' DPI scale and the picture's height over
// 1080 lines, in the recovery window Windows' DPI scale alone. A size passed
// with a font is its em, as on the design boards.
bool ApplyTheme(float displayScale, float interfaceScale = 1.f);
// What player text is, from most to least worth atlas space when more distinct
// characters are on screen than the atlas can hold.
enum class UserTextRole { Name, Chat, Draft };
// Text a player wrote (a name, a room name, a message) that is about to be
// drawn, every frame it is drawn. The CJK fonts hold far more characters than
// the atlas bakes, so any character outside Inter's ranges is wanted by the
// atlas while text keeps using it; the next ApplyTheme rebuilds it (at most
// every quarter second) and the text draws with real glyphs from then on.
// Characters nothing has drawn for a while stop being wanted, and the next
// rebuild drops them, so the atlas follows what is on screen rather than
// everything ever seen. Cheap for text with nothing to add.
void NoteUserText(const std::string& utf8, UserTextRole role = UserTextRole::Name);
// The same for an entry's detail, which is player text only when the entry
// says so. Called where the detail is drawn.
inline void NoteDetailText(const std::string& detail, DetailText kind) {
    if (kind == DetailText::Name) NoteUserText(detail);
    else if (kind == DetailText::Chat) NoteUserText(detail, UserTextRole::Chat);
}
// The shortest time between two rebuilds for player text; tests widen it to
// see a rebuild wait and narrow it to see it run.
void SetUserGlyphRebuildInterval(std::chrono::milliseconds interval);
// Hears one line per font atlas rebuild (size, glyphs players' text added, and
// whether the build completed), for the game's log.
void SetAtlasBuildLog(std::function<void(const char*)> log);
// Whether an atlas that takes atlasBytes (a texel is 4 bytes of pixels and 1
// of the alpha it is made from) can be baked again in an address space whose
// largest free range is largestFreeRange: the range has to hold twice that,
// for the new atlas while the old one is still let go and the packer's own
// memory.
constexpr bool AtlasRebuildFits(std::size_t largestFreeRange, std::size_t atlasBytes) { return largestFreeRange / 2 >= atlasBytes; }
// How the game measures its address space's largest free range, in bytes (a
// 32-bit process may not have a large one late in a session). With it, a
// rebuild only for player text waits while the range is too small for the
// atlas, and the atlas as it is keeps drawing; without it (tests) every
// rebuild runs.
void SetLargestFreeRange(std::function<std::size_t()> measure);
// How long a character stays wanted after text last drew it; tests shorten it
// to retire text.
void SetUserGlyphRetention(std::chrono::milliseconds retention);
float Scale();
// The width of a one-pixel line at Scale(): never under one pixel, which a smaller Interface size would otherwise
// draw faint. Lines and borders take it as their thickness.
float Hairline();
// The smallest Scale() the theme sets: the Interface size at its least (netplay::MinInterfaceScale) on a display at 100%.
constexpr float MinThemeScale = .6f;
// The player's Interface size alone, for what is laid out in the game's
// pixels and so leaves the display scale out (the training HUD).
float InterfaceScale();
ImFont* HeadingFont();
ImFont* DiagnosticFont();
const char* FontLicense();
ImVec4 ToneColor(Tone tone);
void Header(const char* title, const char* subtitle = nullptr, bool brand = false);
void Section(const char* title);
void Status(const char* text, Tone tone = Tone::Neutral);
void Text(const char* format, ...);
void FieldLabel(const char* label);
// Preserve native widget behavior while placing long labels above their fields.
// Hidden table-cell labels remain hidden and retain their existing IDs.
template<typename... Args> bool InputInt(const char* label, Args&&... args) {
    FieldLabel(label);
    return ImGui::InputInt((label[0] == '#' ? std::string(label) : "##" + std::string(label)).c_str(), std::forward<Args>(args)...);
}
template<typename... Args> bool InputText(const char* label, Args&&... args) {
    FieldLabel(label);
    return ImGui::InputText((label[0] == '#' ? std::string(label) : "##" + std::string(label)).c_str(), std::forward<Args>(args)...);
}
template<typename... Args> bool Combo(const char* label, Args&&... args) {
    FieldLabel(label);
    return ImGui::Combo((label[0] == '#' ? std::string(label) : "##" + std::string(label)).c_str(), std::forward<Args>(args)...);
}
void ConstrainNextWindow(ImVec2 preferredSize);
void KeepWindowVisible();
bool BeginToolWindow(const char* name, bool* open = nullptr, ImGuiWindowFlags flags = 0);
void EndToolWindow();

// Ember's link marks in a size-by-size square at `min`: an Ethernet port in
// the ready green, Wi-Fi arcs in the accent colour since it is the link to keep
// an eye on, and a muted question ring when the link is unknown.
void DrawNetworkLinkGlyph(ImDrawList* draw, ImVec2 min, float size, NetworkLink link);
// The same, in words ("Wired connection").
const char* NetworkLinkName(NetworkLink link);

// One fighter of a side of more than one (a table of pairs): their name, room link and class mark as names/links/badges
// hold a lead's, and their own link as this copy hears it (SeatLink: -1 and false for this copy's own fighter).
struct MatchStripFighter {
    std::string name;
    NetworkLink link = NetworkLink::Unknown;
    SkillBadge badge;
    int pingMs = -1;
    bool interrupted = false;
};

// Presentation-only input. Neither this view nor its renderer accesses the game.
struct MatchStripView {
    std::string names[2];
    NetworkLink links[2] = {};
    // Each fighter's mark as their room shows it (NameMarks.hxx): the class
    // emblem, "?" while placing, or the developer mark; none for a player
    // with no badge, outside a public room, or with class emblems hidden.
    // Drawn beside the name on the side away from the "vs" (strip) or the
    // Ember rule's side (split).
    SkillBadge badges[2];
    // Running win count (SetScoreText) shown in place of "vs"; empty when there is none.
    std::string score;
    unsigned rollbackFrames = 0;
    int pingMs = -1, appliedDelay = -1, size = 1;
    bool spectator = false, raised = false;
    // Where the strip sits: 0 bottom center, 1 bottom left, 2 bottom right, 3 top left, 4 top right,
    // 5 top center. Raised moves it further in from whichever edge it is anchored to, except at
    // top center, which keeps to the band above the game's K.O. sign.
    int anchor = 0;
    // 0 the Ember strip (one panel); 1 split: each name on a plate above its life bar,
    // and a small telemetry panel placed by `anchor`/`raised`.
    int layout = 0;
    // Split layout: the name plates' shift from the default PLAYER label row, in 720p
    // game units (positive is down), for a game whose own HUD position was changed.
    int nameOffset = 0;
    // Members watching this match; the split layout shows "Watching N" when above zero.
    int spectators = 0;
    // What a spectator, which has no link of its own, is shown instead (MatchTelemetryCells):
    // its frames behind the host stream (-1 before the stream runs), and ownDelays when each
    // fighter plays at their own delay rather than at appliedDelay. On the state line, its
    // place in the table's queue (from 1, of queueLength; 0 when not queued) and the room
    // chat's unread count.
    int behindFrames = -1;
    bool ownDelays = false;
    int queuePosition = 0, queueLength = 0;
    // Link state and the latest netplay notice, drawn on a line above the
    // telemetry. Severity: 0 info, 1 warning, 2 error (matches NoticeSeverity).
    std::string notice;
    int noticeSeverity = 0;
    bool connectionWarning = false, predictionStalled = false;
    int disconnectCountdownMs = -1;
    // A side of more than one fighter (a table of pairs): its fighters, lead first. Empty for a side of one, which
    // names/links/badges describe. With teams the names leave the panel for a plate per fighter at the top (in either
    // layout: a side's names stack above its life bar), and the panel carries `terms` under its telemetry.
    std::vector<MatchStripFighter> team[2];
    // The match's terms as the team panel words them: "Game 2 · First to 3 · Rounds 2, 99 s · Gems: Casual".
    std::string terms;
};
// The match HUD functions below, MatchStripGeometry and the label helpers are defined in MatchHud.cxx.
void DrawMatchStrip(const MatchStripView& view);
// "2 - 1": a room pair's running win count, as the table card and HUD show it.
std::string SetScoreText(const std::uint32_t (&score)[2]);
// The single line the strip shows for the link state, or empty. Exposed so
// the render harness and tests can check the wording without a draw list.
// With nothing more urgent to say, a spectator's line is where it stands in
// the room: its queue place and the unread chat.
std::string MatchStripStateLine(const MatchStripView& view);
// One telemetry cell: a label (empty for a bare value), the value, and the
// widest value the cell keeps room for so the layout does not jump.
struct MatchTelemetryCell { std::string label, value, reserve; };
// The three cells both layouts show about the match's link. A fighter's Ping,
// Rollback and Delay. A spectator's stream has no ping and never rolls back,
// so it shows the Delay the game is played at, the frames it is Behind, and
// that it is spectating.
std::array<MatchTelemetryCell, 3> MatchTelemetryCells(const MatchStripView& view);
// A notice without the telemetry strip (match HUD hidden by the player).
void DrawMatchNotice(const std::string& message, int severity);
// The match's part of a game's overlay over its fight, for every game alike: the
// strip while nothing of Ember's is drawn over the fight (`passive`) and the player
// shows the match HUD (`showStrip`); else only the strip's state line, as a notice.
// An open window suppresses the telemetry, but a stalled or ending fight still
// explains itself.
void DrawMatchLayer(const MatchStripView& match, bool passive, bool showStrip);
// Exposed for the render harness: Small/Standard/Large must not collapse.
float MatchStripScale(const MatchStripView& view);
void DrawMatchStripPreview(const MatchStripView& view);
// Screen rectangles the match HUD draws into, for the render harness: the two name plates
// (not valid for the Ember strip, which has none), the telemetry panel and its state line.
// `panel` takes in the state line unless `stateApart`, as at top center, where the line
// sits below the timer; `state` is the line's own box when there is one.
struct MatchStripBox { float x0 = 0, y0 = 0, x1 = 0, y1 = 0; bool valid = false; };
// panelScale is the telemetry panel's scale; panelBelow is set when a top-anchored panel
// went to the bottom corner because names moved up left too little room above them
// (top center goes to bottom center when the band above the K.O. sign is too low).
struct MatchStripBounds { MatchStripBox names[2], panel, state; float panelScale = 0; bool panelBelow = false, stateApart = false; };
MatchStripBounds MatchStripGeometry(const MatchStripView& view);
// The same on a screen of any size, for checking placement on screens the harness does not render.
MatchStripBounds MatchStripGeometry(const MatchStripView& view,ImVec2 screenPos,ImVec2 screenSize);
// The settings label for a MatchStripView::layout value ("Ember strip", "Split").
const char* MatchStripLayoutName(int layout);
// The settings label for a MatchStripView::anchor value ("Bottom center", "Top right", "Top center").
const char* MatchStripAnchorName(int anchor);
// "Default", "Up 20" or "Down 6": the split layout's name offset (MatchStripView::nameOffset).
std::string MatchHudNameOffsetText(int offset);
// What a replay's export shows over the game (common/ReplayRequest.hxx,
// Caption), as text ready to draw: the two plates of the split layout
// without their link glyphs (an empty name draws none), one line centred
// over the timer, and Ember's mark in the bottom right corner.
struct ExportCaptionView {
    std::string names[2], line;
    // Each name's class, drawn on its plate as the match HUD draws one.
    SkillBadge badges[2];
    bool mark = false;
    int nameOffset = 0;
};
// Drawn in a window of its own, ExportCaptionWindow, that takes no input, so
// an export can take it into its video apart from the rest of Ember
// (OverlayLayers.hxx: SplitExportPasses).
constexpr const char* ExportCaptionWindow = "Export caption";
// What an export's caption shows: each name with its set score beside it and
// its class, the line (with the score when no names carry it) and the mark.
ExportCaptionView ExportCaptionViewOf(const replay::Caption& caption, int nameOffset);
void DrawExportCaption(const ExportCaptionView& view);
// The caption's name plates on a screen at screenPos of screenSize, as DrawExportCaption
// places them: the split match HUD's plates (MatchStripGeometry) for the same names and
// classes. A name left empty has no plate (valid false).
std::array<MatchStripBox,2> ExportCaptionPlates(const ExportCaptionView& view,ImVec2 screenPos,ImVec2 screenSize);
void DrawControllerWarning(const std::string& message);
struct DiagnosticStripView {
    bool hasRemote = false, networkAvailable = false;
    int network[6] = {}; // RTT, kbps sent, receive/send queues, local/remote frames behind.
    int pendingSnapshots = -1, snapshotCount = 0;
};
void DrawDiagnosticStrip(const DiagnosticStripView& view);
} }

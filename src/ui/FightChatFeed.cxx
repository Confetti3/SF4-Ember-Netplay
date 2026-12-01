#include "FightChatFeed.hxx"
#include "MenuRows.hxx"
#include "Theme.hxx"
#include "V2.hxx"
#include "../common/Localization.hxx"
#include <imgui.h>
#include <algorithm>

namespace sf4e { namespace ui {
FightChatAudience AudienceOf(const room::Snapshot& room, netplay::FightChatPreferences::Scope scope) {
    FightChatAudience audience;
    if (scope != netplay::FightChatPreferences::Scope::MyTable) return audience;
    const auto has = [](const std::vector<room::MemberId>& list, room::MemberId member) {
        return std::find(list.begin(), list.end(), member) != list.end();
    };
    const room::MemberId own = room.localMember;
    for (const auto& table : room.tables) {
        if (table.p1 != own && table.p2 != own && !has(table.queue, own) && !has(table.spectators, own) && !has(table.watchingNext, own)) continue;
        audience.everyone = false;
        for (const room::MemberId member : {table.p1, table.p2}) if (member) audience.members.insert(member);
        for (const auto* list : {&table.queue, &table.spectators, &table.watchingNext}) audience.members.insert(list->begin(), list->end());
        return audience;
    }
    return audience;
}

void FightChatFeed::Update(const ChatTranscript& transcript, bool fighting, double now) {
    if (fighting && !fighting_) { seen_ = transcript.LastSequence(); arrived_.clear(); }
    fighting_ = fighting;
    if (!fighting) return;
    for (auto line = transcript.Lines().rbegin(); line != transcript.Lines().rend(); ++line) {
        if (line->kind != ChatLine::Kind::Message) continue;
        if (line->sequence <= seen_) break;
        arrived_[line->sequence] = now;
    }
    seen_ = transcript.LastSequence();
    // Only the last few seconds' messages can still show.
    for (auto it = arrived_.begin(); it != arrived_.end();) it = now - it->second > ShownSeconds + FadeSeconds ? arrived_.erase(it) : std::next(it);
}

namespace {
// The newest `most` messages the reader is shown, oldest first, a member's
// line said again folded into the newer one. The walk ends under `oldest`, a
// message's sequence: that one and every older message are not for showing.
// `alphaOf` gives a message its opacity, and one at 0 or under is left out.
template <typename AlphaOf>
std::vector<FightChatEntry> Collect(const ChatTranscript& transcript, const std::set<room::MemberId>& muted, const FightChatAudience& audience,
    bool filtered, std::size_t most, std::uint64_t oldest, AlphaOf alphaOf) {
    std::vector<FightChatEntry> entries;
    for (auto line = transcript.Lines().rbegin(); line != transcript.Lines().rend() && entries.size() <= most; ++line) {
        if (line->kind != ChatLine::Kind::Message) continue;
        if (line->sequence < oldest) break;
        const float alpha = alphaOf(*line);
        if (alpha <= 0 || muted.count(line->sender) || !audience.Hears(line->sender)) continue;
        const std::string text = ChatLineText(*line, filtered);
        // Newest first here: a line the same member just said again is folded into the newer one.
        if (!entries.empty() && entries.back().sender == line->sender && entries.back().text == text) { ++entries.back().repeats; continue; }
        FightChatEntry entry;
        entry.name = line->name; entry.text = text; entry.own = line->own; entry.alpha = alpha; entry.sender = line->sender;
        entries.push_back(std::move(entry));
    }
    if (entries.size() > most) entries.resize(most);
    std::reverse(entries.begin(), entries.end());
    return entries;
}
}

FightChatFeedView FightChatFeed::View(const ChatTranscript& transcript, const std::set<room::MemberId>& muted, const FightChatAudience& audience,
    bool filtered, double now) const {
    FightChatFeedView view;
    if (!fighting_ || arrived_.empty()) return view;
    // Stamps run with the sequence: a line under the oldest stamp is expired or from before the fight, and so is every older one.
    view.entries = Collect(transcript, muted, audience, filtered, MaximumShown, arrived_.begin()->first, [&](const ChatLine& line) {
        const auto arrived = arrived_.find(line.sequence);
        if (arrived == arrived_.end()) return 0.f;
        const double age = now - arrived->second;
        return age <= ShownSeconds ? 1.f : static_cast<float>(1 - (age - ShownSeconds) / FadeSeconds);
    });
    return view;
}

std::vector<FightChatEntry> RecentFightChat(const ChatTranscript& transcript, const std::set<room::MemberId>& muted, const FightChatAudience& audience,
    bool filtered) {
    return Collect(transcript, muted, audience, filtered, MaximumRecentFightChat, 0, [](const ChatLine&) { return 1.f; });
}

namespace {
constexpr const char* ScopeRow = "fight-chat", *KeyRow = "fight-chat-key", *QuickRow = "quick-lines", *SlotRowPrefix = "quick-slot-";
constexpr const char* SlotKeys[quickchat::Slots] = {"settings.quick_slot_up", "settings.quick_slot_right", "settings.quick_slot_down", "settings.quick_slot_left"};
// The slot a row's id names, or -1.
int SlotOf(const std::string& id) {
    const std::string prefix = SlotRowPrefix;
    if (id.compare(0, prefix.size(), prefix) != 0 || id.size() != prefix.size() + 1) return -1;
    const int slot = id.back() - '0';
    return slot >= 0 && slot < quickchat::Slots ? slot : -1;
}
}

std::string FightChatKeyName(netplay::FightChatPreferences::Key key) {
    const auto& row = choices::RowOf(netplay::FightChatKeys, key);
    return row.translated ? loc::T(row.name) : row.name;
}

std::vector<MenuEntry> FightChatRows(const netplay::FightChatPreferences& chat, bool enabled) {
    const bool on = chat.scope != netplay::FightChatPreferences::Scope::Off;
    std::vector<MenuEntry> rows{Value(ScopeRow, loc::T("settings.fight_chat"), loc::T(choices::RowOf(netplay::FightChatScopes, chat.scope).key), loc::T("settings.fight_chat_detail"), enabled),
        Value(KeyRow, loc::T("settings.fight_chat_key"), FightChatKeyName(chat.KeyInEffect()), loc::T("settings.fight_chat_key_detail"), enabled && on),
        Value(QuickRow, loc::T("settings.quick_lines"), loc::T(chat.QuickLinesOn() ? "common.on" : "common.off"), loc::T("settings.quick_lines_detail"),
            enabled && on)};
    for (int slot = 0; slot < quickchat::Slots; ++slot)
        rows.push_back(Value(SlotRowPrefix + std::to_string(slot), loc::T(SlotKeys[slot]), loc::T(quickchat::RowOf(chat.slots[slot]).key),
            loc::T("settings.quick_slot_detail"), enabled && chat.QuickLinesOn()));
    return rows;
}

bool AdjustFightChat(const std::string& id, int delta, netplay::FightChatPreferences& chat) {
    if (id == ScopeRow) chat.scope = choices::Stepped(netplay::FightChatScopes, chat.scope, delta);
    else if (id == KeyRow) chat.key = choices::Stepped(netplay::FightChatKeys, chat.key, delta);
    else if (id == QuickRow) chat.quickLines = delta > 0;
    else if (const int slot = SlotOf(id); slot >= 0) {
        const int at = static_cast<int>(chat.slots[slot]) - 1;
        chat.slots[slot] = quickchat::Table[(at + (delta > 0 ? 1 : quickchat::Count - 1)) % quickchat::Count].line;
    } else return false;
    return true;
}

namespace {
// A line's two parts as they share `width`: the name, cut to under half of it, and the words beside it.
struct LineParts {
    std::string name, said;
    // The name's width with the gap after it, the width the words wrap in, and the line's whole size.
    float nameWidth = 0, saidWidth = 0;
    ImVec2 size;
};
LineParts PartsOf(const FightChatEntry& entry, float width) {
    LineParts parts;
    parts.name = v2::Fit(entry.name, width * .45f, ImGui::GetFontSize(), nullptr, false);
    parts.said = entry.repeats > 1 ? entry.text + " x" + std::to_string(entry.repeats) : entry.text;
    parts.nameWidth = ImGui::CalcTextSize(parts.name.c_str()).x + 6 * Scale();
    parts.saidWidth = width - parts.nameWidth;
    const ImVec2 said = ImGui::CalcTextSize(parts.said.c_str(), nullptr, false, parts.saidWidth);
    parts.size = ImVec2(parts.nameWidth + said.x, (std::max)(said.y, ImGui::GetTextLineHeight()));
    return parts;
}
}

ImU32 FightChatGround(float opacity) { return IM_COL32(12, 11, 10, static_cast<int>(255 * opacity)); }

// Where the game's own HUD ends on each side, as a share of the picture's height: the life bar, and under it the
// fighter's name and Ultra badge, which end at about .255. The game's default HUD; a themed one may differ.
constexpr float UnderGameHud = .265f;

ImVec2 PlaceFightChat(const MatchStripBox& strip, float width, float height) {
    const auto* vp = ImGui::GetMainViewport();
    const float left = vp->Pos.x + vp->Size.x * .03f, top = vp->Pos.y + vp->Size.y * UnderGameHud;
    const bool stripInTheWay = strip.valid && strip.x0 < left + width && strip.x1 > left && strip.y0 < top + height && strip.y1 > top;
    return ImVec2(stripInTheWay ? vp->Pos.x + vp->Size.x * .97f - width : left, top);
}

ImVec2 FightChatLineSize(const FightChatEntry& entry, float width) { return PartsOf(entry, width).size; }

ImVec2 DrawFightChatLine(ImDrawList* draw, ImVec2 at, float width, const FightChatEntry& entry) {
    const LineParts parts = PartsOf(entry, width);
    draw->AddText(at, v2::color::Alpha(entry.own ? palette::Ready : v2::Colors().accent, entry.alpha), parts.name.c_str());
    draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(at.x + parts.nameWidth, at.y),
        v2::color::Alpha(entry.own ? palette::Muted : palette::Ivory, entry.alpha), parts.said.c_str(), nullptr, parts.saidWidth);
    NoteUserText(entry.name);
    NoteUserText(entry.text, UserTextRole::Chat);
    return parts.size;
}

void DrawFightChatFeed(const FightChatFeedView& view, const MatchStripBox& strip) {
    if (view.Empty()) return;
    const float s = Scale(), width = ImGui::GetMainViewport()->Size.x * .3f;
    // Only each line's own dark pill shows, at two thirds of the ground and the line's own opacity: no frame, no
    // padding around them. A pill is its text and this much around it.
    const ImVec2 pad(6 * s, 3 * s);
    const float inner = width - 2 * pad.x;
    ImGui::SetNextWindowPos(PlaceFightChat(strip, width, FightChatFeed::MaximumShown * (2 * ImGui::GetTextLineHeight() + 10 * s)), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(width, 0));
    ImGui::SetNextWindowBgAlpha(0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 4 * s));
    ImGui::Begin("Fight chat", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing);
    auto* draw = ImGui::GetWindowDrawList();
    // The next pill, `size` of text on its ground: returns where its text starts.
    const auto pill = [&](ImVec2 size, float alpha) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        draw->AddRectFilled(at, ImVec2(at.x + size.x + 2 * pad.x, at.y + size.y + 2 * pad.y), FightChatGround(.67f * alpha), 3 * s);
        ImGui::Dummy(ImVec2(size.x + 2 * pad.x, size.y + 2 * pad.y));
        return ImVec2(at.x + pad.x, at.y + pad.y);
    };
    for (const auto& entry : view.entries) DrawFightChatLine(draw, pill(FightChatLineSize(entry, inner), entry.alpha), inner, entry);
    // Who is typing names players; the prompt is Ember's own words.
    NoteUserText(view.typing);
    for (const std::string* quiet : {&view.typing, &view.prompt}) {
        if (quiet->empty()) continue;
        const std::string line = v2::Fit(*quiet, inner, ImGui::GetFontSize(), nullptr, false);
        draw->AddText(pill(ImGui::CalcTextSize(line.c_str()), 1), palette::Muted, line.c_str());
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
}
} }

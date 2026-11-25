#include "ApplicationShell.hxx"
#include "ChatDraftField.hxx"
#include "V2.hxx"
#include "Theme.hxx"
#include "RoomFeedback.hxx"
#include "../common/Localization.hxx"
#include <algorithm>

namespace sf4e { namespace ui {
namespace {
const char* ChatGateName(ChatGate gate) {
    switch (gate) {
    case ChatGate::NotJoined: return "not joined";
    case ChatGate::ReadOnly: return "read only";
    case ChatGate::Recovering: return "recovering, rebind pending";
    case ChatGate::CatchingUp: return "catching up";
    default: return "writable";
    }
}
}
// Every frame, drawn or hidden (Background), so the transcript sees each room
// snapshot whatever the player has open: the room drops a departed member's
// messages, and a join, a leave or a game won shows only as a difference
// between two snapshots. Only the session's room state and the room notices
// are read from `v`.
void ApplicationShell::ObserveChat(const ShellView& v, const room::Snapshot& room) {
    if (v.session.room == netplay::RoomState::Idle || !room.roomEpoch) { transcript_.Clear(); outbox_.LeaveRoom(); muted_.clear(); mutedEpoch_ = 0; return; }
    // Seen here whether the shell is drawn or hidden (Background), so a mute
    // never outlives its room, and the unread count never leaves out a
    // member of the next room who took a muted member's id.
    if (mutedEpoch_ != room.roomEpoch) { mutedEpoch_ = room.roomEpoch; muted_.clear(); }
    if (transcript_.Update(room, v.roomNotices)) outbox_.LeaveRoom();
    outbox_.Observe(transcript_);
}
// The drawn frame's, wherever the player is, so a message that arrives while
// they are on Home still counts. Only the Chat screen on view reads it.
void ApplicationShell::UpdateChat(const ShellView& v, const Submit& submit) {
    const bool onChat = menu_.navigation.Screen() == "room-chat";
    if (!onChat) chatOpen_ = false;
    ObserveChat(v, v.room);
    if (onChat) transcript_.MarkRead();
    NoteChatGate(ChatGateOf(v), clock_.Now());
    FlushChat(v, submit);
}

// A message entered while the room could not take it waits in the outbox, and goes out once the room can
// (ChatOutbox::Flush). A hidden frame sends it too (Background): over a fight Ember is hidden, and a message
// held from the fight's box goes from there.
void ApplicationShell::FlushChat(const ShellView& v, const Submit& submit) {
    const bool taken = outbox_.Flush(ChatGateOf(v), clock_.Now(), transcript_.LastSequence(), [&](const std::string& text) {
        room::Action request;
        request.table = static_cast<std::uint8_t>(selectedTable_);
        request.kind = room::ActionKind::Chat;
        request.text = text;
        return SendRoom(std::move(request), v, submit);
    });
    if (!taken && error_.empty()) error_ = loc::T("room.action_rejected");
}

// A room under many updates can flip the fence every few frames, so a change is written at most once
// a second, with how many changes it stands for. The state that last settled is still written.
void ApplicationShell::NoteChatGate(ChatGate gate, double now) {
    if (gate != chatGate_) { chatGate_ = gate; ++chatGateChanges_; }
    if (!chatGateChanges_ || now - chatGateLoggedAt_ < 1) return;
    if (chatLog_)
        chatLog_(std::string("Chat: sending is ") + ChatGateName(chatGate_) + " (was " + ChatGateName(chatGateLogged_) +
            "), changes since the last line: " + std::to_string(chatGateChanges_));
    chatGateLogged_ = chatGate_;
    chatGateLoggedAt_ = now;
    chatGateChanges_ = 0;
}

std::string ApplicationShell::ChatTypingText(const ShellView& v) const {
    return RoomTypingText(v.room, v.roomElapsedMs, [this](room::MemberId member) { return !muted_.count(member); });
}

// The transcript's lines in the current child, oldest first.
void ApplicationShell::DrawChatLog(const ShellView&, bool compact) {
    const float s = Scale();
    bool any = false;
    // The sender of the message just above with nothing between, whose name is not repeated.
    room::MemberId above = 0;
    for (const auto& line : transcript_.Lines()) {
        if (line.kind != ChatLine::Kind::Message) {
            // A hidden result is kept, so turning Results in chat back on shows it again.
            if (line.Result() && !preferences_.chatResults) continue;
            any = true; above = 0;
            const std::string text = ChatEventText(line);
            const float room = (std::max)(1.f, ImGui::GetContentRegionAvail().x - 8 * s);
            const float width = (std::min)(room, ImGui::CalcTextSize(text.c_str(), nullptr, false, room).x);
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (std::max)(0.f, (room - width) * .5f));
            ImGui::PushStyleColor(ImGuiCol_Text, palette::Muted);
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width + 2 * s);
            ImGui::TextUnformatted(text.c_str());
            ImGui::PopTextWrapPos(); ImGui::PopStyleColor();
            if (ImGui::IsItemVisible()) NoteUserText(line.name);
            ImGui::Dummy(ImVec2(0, 3 * s));
            continue;
        }
        // A muted member's words are kept, so unmuting brings them back, but never drawn.
        if (muted_.count(line.sender)) continue;
        any = true;
        if (above && above != line.sender) ImGui::Dummy(ImVec2(0, 6 * s));
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        // The player's own messages sit on a tinted strip with a bar at its edge.
        if (line.own) { draw->ChannelsSplit(2); draw->ChannelsSetCurrent(1); }
        if (above != line.sender) {
            const std::string name = line.name.empty() ? std::string(loc::T("room.member_left")) : line.name;
            const char* you = loc::T("room.you");
            const float tag = 12 * s, tagWidth = ImGui::GetFont()->CalcTextSizeA(tag, FLT_MAX, 0, you).x + 10 * s;
            // Other people's names in the brand's accent.
            ImGui::PushStyleColor(ImGuiCol_Text, line.own ? ToneColor(Tone::Success) : ImGui::ColorConvertU32ToFloat4(v2::Colors().accent));
            ImGui::TextUnformatted(FitLabel(name, width - (line.own ? tagWidth + 6 * s : 0)).c_str());
            ImGui::PopStyleColor();
            if (ImGui::IsItemVisible()) NoteUserText(line.name);
            if (line.own) {
                ImGui::SameLine(0, 6 * s);
                const ImVec2 at = ImGui::GetCursorScreenPos();
                const float lineHeight = ImGui::GetTextLineHeight();
                draw->AddRectFilled(ImVec2(at.x, at.y + 1 * s), ImVec2(at.x + tagWidth, at.y + lineHeight - 1 * s), palette::Ready, 3 * s);
                const auto measured = ImGui::GetFont()->CalcTextSizeA(tag, FLT_MAX, 0, you);
                draw->AddText(ImGui::GetFont(), tag, ImVec2(at.x + 5 * s, at.y + (lineHeight - measured.y) * .5f), IM_COL32(20, 19, 18, 255), you);
                ImGui::Dummy(ImVec2(tagWidth, lineHeight));
            }
        }
        const std::string text = ChatLineText(line, preferences_.chatFilter);
        ImGui::TextWrapped("%s", text.c_str());
        if (ImGui::IsItemVisible()) NoteUserText(text, UserTextRole::Chat);
        if (line.own) {
            const ImVec2 end = ImGui::GetCursorScreenPos();
            draw->ChannelsSetCurrent(0);
            draw->AddRectFilled(ImVec2(start.x - 4 * s, start.y), ImVec2(start.x + width, end.y), IM_COL32(164, 206, 160, 26), 3 * s);
            draw->AddRectFilled(ImVec2(start.x - 4 * s, start.y), ImVec2(start.x - 2 * s, end.y), palette::Ready);
            draw->ChannelsMerge();
        }
        ImGui::Dummy(ImVec2(0, 2 * s));
        above = line.sender;
    }
    if (!any) ImGui::TextWrapped("%s", loc::T(compact ? "room.no_messages" : "chat.empty"));
}

// The Chat screen: the whole conversation, oldest at the top, and the message
// box under it. Typing goes straight into the box and Enter sends (the
// compose row's Select); Up and Down scroll the conversation with the keys or
// the pad, as the mouse wheel does.
void ApplicationShell::DrawChatScreen(const ShellView& v, const std::vector<MenuEntry>&, MenuNavigation&, MenuAction&, float height,
                                      const MenuVisualFeedback&) {
    const float s = Scale(), spacing = ImGui::GetStyle().ItemSpacing.y;
    const ChatGate gate = ChatGateOf(v);
    // A tournament match's watcher only reads: no box and no counter, and the note says why.
    const bool box = gate != ChatGate::ReadOnly;
    const float available = ImGui::GetContentRegionAvail().x, width = (std::min)(available, 900 * s);
    const float x = ImGui::GetCursorPosX() + (available - width) * .5f;
    // What goes under the conversation: the box, then one wrapped line of help
    // (or why nothing can be sent) with the room left in the message at its right.
    const float counterWidth = box ? ChatCounterOf(outbox_.BytesLeft()).width + 12 * s : 0.f;
    // The box sits under a line kept for who is typing, so it never moves when that shows.
    const float boxHeight = box ? ImGui::GetFrameHeight() + ImGui::GetTextLineHeight() + spacing : 0.f;
    std::string note = loc::T("chat.detail");
    Tone noteTone = Tone::Neutral;
    // The box takes typing whatever the fence does. What it says follows the status line's held feedback
    // (roomUpdateVisible_), so a brief catch-up says nothing and a fence flickering open does not flicker it.
    const bool sending = outbox_.Sending(clock_.Now());
    const bool waiting = gate == ChatGate::Recovering || roomUpdateVisible_;
    if (!box) note = loc::T("room.tournament_watching");
    else if (gate == ChatGate::NotJoined || (waiting && !sending)) { note = RoomWaitReason(v); noteTone = Tone::Pending; }
    else if (sending) { note = loc::T("chat.sending"); noteTone = Tone::Pending; }
    const float wrap = (std::max)(1.f, width - counterWidth);
    const float lineHeight = ImGui::GetTextLineHeight();
    const float rest = height - boxHeight - 2 * spacing - 2 * s;
    float noteHeight = (std::min)(4 * lineHeight, (std::max)(2 * lineHeight, (std::max)(
        ImGui::CalcTextSize(loc::T("chat.detail"), nullptr, false, wrap).y, ImGui::CalcTextSize(note.c_str(), nullptr, false, wrap).y)));
    // In a window too short for both, the help gives way to the conversation, down to the counter's line.
    if (rest - noteHeight < 90 * s) noteHeight = lineHeight;
    const float logHeight = (std::max)(1.f, rest - noteHeight);
    const ImVec2 noteSize = ImGui::CalcTextSize(note.c_str(), nullptr, false, wrap);
    // A short window clips the help to its line by design, so only what is drawn is reported.
    ReportMenuText("chat-note", (std::min)(noteSize.y, noteHeight), noteHeight, noteSize.x, wrap);

    ImGui::SetCursorPosX(x);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8 * s, 6 * s));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v2::BoardGround(v.SeeThrough()));
    ImGui::BeginChild("Chat transcript", ImVec2(width, logHeight), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoNavInputs);
    ReportMenuCard("chat-transcript", ImGui::GetWindowPos(), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowSize().x, ImGui::GetWindowPos().y + ImGui::GetWindowSize().y));
    // Opening the screen shows the newest message; after that the view follows new ones only while it is at the bottom.
    const bool first = !chatOpen_;
    chatOpen_ = true;
    const bool atBottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1;
    DrawChatLog(v, false);
    ImGui::Dummy(ImVec2(0, 2 * s));
    const unsigned held = menu_.Held();
    bool up = held & MenuInput::Up;
    ScrollHeld(held);
    if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) { up = true; ImGui::SetScrollY(ImGui::GetScrollY() - ImGui::GetWindowHeight() * .9f); }
    if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) ImGui::SetScrollY(ImGui::GetScrollY() + ImGui::GetWindowHeight() * .9f);
    if (!up && (first || atBottom)) ImGui::SetScrollHereY(1.f);
    ImGui::EndChild();
    ImGui::PopStyleColor(); ImGui::PopStyleVar();

    if (box) {
        const std::string typing = FitLabel(ChatTypingText(v), width);
        ImGui::SetCursorPosX(x);
        ImGui::PushStyleColor(ImGuiCol_Text, palette::Muted);
        ImGui::TextUnformatted(typing.c_str());
        ImGui::PopStyleColor();
        if (!typing.empty()) NoteUserText(typing);
        DrawChatBox(x, width, gate != ChatGate::NotJoined, noteHeight);
    }
    ImGui::SetCursorPosX(x);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(at, ImVec2(at.x + width, at.y + noteHeight), true);
    draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), at, ImGui::ColorConvertFloat4ToU32(ToneColor(noteTone)), note.c_str(), nullptr, wrap);
    draw->PopClipRect();
    ImGui::Dummy(ImVec2(width, noteHeight));
}

void ApplicationShell::DrawChatBox(float x, float width, bool typable, float noteHeight) {
    const float lineHeight = ImGui::GetTextLineHeight();
    // Counted before the box takes this frame's typing, as the screen's layout was.
    const ChatCounter counter = ChatCounterOf(outbox_.BytesLeft());
    ReportMenuText("chat-remaining", lineHeight, lineHeight, counter.width, width * .4f);
    ImGui::SetCursorPosX(x);
    // While the keyboard writes a message (the compose row's editor) the box gives it the typing.
    const bool takes = typable && !menu_.navigation.Editing();
    ImGui::BeginDisabled(!takes);
    // The message box keeps the keyboard whenever nothing else holds it.
    const ChatDraftField field = outbox_.Field("##chat-draft", width, takes && !menu_.NoticeOpen() && !ImGui::IsAnyItemActive(), typable, clock_.Now());
    ImGui::EndDisabled();
    ReportMenuCard("chat-box", field.min, field.max);
    // The counter, at the right of the note line under the box; the cursor stays at that line.
    ImGui::SetCursorPosX(x);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(at, ImVec2(at.x + width, at.y + noteHeight), true);
    draw->AddText(ImVec2(at.x + width - counter.width, at.y), counter.color, counter.text.c_str());
    draw->PopClipRect();
}
} }

#include "ChatOutbox.hxx"
#include "Theme.hxx"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace sf4e { namespace ui {
bool ChatOutbox::HasDraft() const {
    for (const char* text = draft_; *text; ++text) if (!std::isspace(static_cast<unsigned char>(*text))) return true;
    return false;
}

int ChatOutbox::BytesLeft() const {
    return static_cast<int>(room::MaximumChatBytes) - static_cast<int>(std::strlen(draft_));
}

void ChatOutbox::Edit(const char* text, double now) {
    std::snprintf(draft_, sizeof(draft_), "%s", text);
    editedAt_ = now;
}

// The field edits a copy, so Escape (which ImGui answers by putting back the text the field had
// when it was entered) cannot take the draft back with it.
ChatDraftField ChatOutbox::Field(const char* id, float width, bool takeKeyboard, bool writable, double now) {
    if (writable) writableFrame_ = ImGui::GetFrameCount();
    char buffer[sizeof(draft_)];
    std::memcpy(buffer, draft_, sizeof(buffer));
    const ChatDraftField field = DrawChatDraftField(id, buffer, sizeof(buffer), width, takeKeyboard, fieldText_ != draft_);
    if (field.edited) Edit(buffer, now);
    fieldText_ = draft_;
    NoteUserText(draft_, UserTextRole::Draft);
    return field;
}

// Only what the editor changed: a draft cleared from outside (the room has the message) is not
// written back from the editor's copy.
void ChatOutbox::Follow(const std::string& text, double now) {
    writableFrame_ = ImGui::GetFrameCount();
    if (text == followedText_) return;
    followedText_ = text;
    if (text != draft_) Edit(text.c_str(), now);
}

bool ChatOutbox::Typing(double now) const {
    return writableFrame_ == ImGui::GetFrameCount() && HasDraft() && !pending_ && !queued_ && now - editedAt_ < 4;
}

bool ChatOutbox::Queue(double now) {
    if (!HasDraft() || DraftHeld(now)) return false;
    queued_ = Queued{draft_};
    return true;
}

bool ChatOutbox::Flush(ChatGate gate, double now, std::uint64_t lastSequence, const Send& send) {
    if (!queued_) return true;
    if (!ChatTypable(gate)) { queued_.reset(); return true; }
    if (gate != ChatGate::Writable || now < queued_->retryAt) return true;
    if (send(queued_->text)) {
        pending_ = Pending{queued_->text, lastSequence, now};
        queued_.reset();
        return true;
    }
    queued_->retryAt = now + (std::min)(static_cast<double>(++queued_->attempts), MaximumRetrySeconds);
    return false;
}

void ChatOutbox::Observe(const ChatTranscript& transcript) {
    if (!pending_) return;
    for (auto line = transcript.Lines().rbegin(); line != transcript.Lines().rend(); ++line) {
        if (line->kind != ChatLine::Kind::Message) continue;
        if (line->sequence <= pending_->after) break;
        if (line->own && line->text == pending_->text) {
            if (pending_->text == draft_) draft_[0] = 0;
            // A retry of what has arrived would only repeat it.
            if (queued_ && queued_->text == pending_->text) queued_.reset();
            pending_.reset();
            return;
        }
    }
    pending_->after = transcript.LastSequence();
}
} }

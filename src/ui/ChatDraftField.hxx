#pragma once
// The room chat's message field, as the Chat screen's box and the box over a
// fight (FightChatBox.hxx) draw it: one line with the "Write a message" hint,
// rounded, with the Ember edge while it has the keyboard. The caller keeps the
// draft and hands the field a copy to edit.
#include <imgui.h>
#include <cstddef>
#include <string>

namespace sf4e { namespace ui {
struct ChatDraftField {
    // The player changed the copy this frame. Escape's own change does not
    // count: ImGui answers Escape by putting back the text the field had when
    // it was entered, which would take the draft with it.
    bool edited = false;
    // The field's box, for the caller's probes.
    ImVec2 min, max;
};
// The field `width` wide at the cursor, over `buffer` (`size` bytes).
// `takeKeyboard`: it takes the keyboard this frame, the caret at the draft's
// end; ImGui would select the whole draft, and the next letter replace it.
// `changed`: the caller changed the draft since the field last drew (sent, or
// a new room), which a field holding the keyboard would otherwise not show.
ChatDraftField DrawChatDraftField(const char* id, char* buffer, std::size_t size, float width, bool takeKeyboard, bool changed);
// The room left in a message as a box says it at the right end of a line
// ("233 left"): its words, their width, and their colour: muted, the pending
// tone for the last 32 bytes, the error tone at none.
struct ChatCounter {
    std::string text;
    float width = 0;
    ImU32 color = 0;
};
ChatCounter ChatCounterOf(int bytesLeft);
} }

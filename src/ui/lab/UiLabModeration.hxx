#pragma once
// The UI lab's moderation door (--moderation): a bridge that refuses the room the player asks for, for the code
// of conduct or for a moderator's case, and answers what the game then asks of it, so the pages at the door
// (ui/ModerationNotice.hxx) can be looked at. The render test shoots the same pages from it.
#include "../../netplay/Moderation.hxx"
#include "../../netplay/PublicRooms.hxx"
#include "../../netplay/TournamentStatus.hxx"
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace uilab {
// What the door says in one of the lab's states: the helper's code for the refused create or ticket, and the
// standing the game reads behind it.
struct ModerationDoor {
    std::string refusal;
    sf4e::netplay::moderation::Standing standing;
};
// conduct: the code of conduct not yet accepted. warning: a warning to acknowledge. mute, timeout: a case with an
// end. ban: one with none. long: a ban whose reason is as long as a reason gets, for a page that scrolls. None
// for a state the lab does not have.
inline std::optional<ModerationDoor> Moderation(const std::string& state) {
    using sf4e::netplay::moderation::Case;
    using sf4e::netplay::moderation::Kind;
    // 2100-01-01 00:00 UTC, so a shot never shows a case that has ended.
    constexpr std::uint64_t Ends = 4102444800;
    ModerationDoor door;
    door.refusal = state == "conduct" ? "conduct_required" : state == "warning" ? "warning_pending" : "sanctioned";
    if (state == "conduct") return door;
    if (state == "warning")
        door.standing.warning = Case{7, Kind::Warning, "Insults in room chat after Player 2 asked you to stop. Keep it about the games.", 0};
    else if (state == "mute")
        door.standing.muted = Case{8, Kind::Mute, "Repeated spam in room chat: the same link posted in three rooms within an hour.", Ends};
    else if (state == "timeout")
        door.standing.barred = Case{9, Kind::Timeout, "Harassing Player 2 across several rooms after they left a set. Reports from two players.", Ends};
    else if (state == "ban")
        door.standing.barred = Case{10, Kind::Ban, "Cheating: a modified game, confirmed in three reported sets.", 0};
    else if (state == "long") {
        const std::string sentence = "Kept harassing Player 2 after a warning and a timeout, in chat and by room names alike. ";
        std::string reason;
        while (reason.size() + sentence.size() <= sf4e::netplay::moderation::MaxReasonBytes) reason += sentence;
        reason.pop_back();
        door.standing.barred = Case{11, Kind::Ban, std::move(reason), 0};
    } else return std::nullopt;
    return door;
}

// The door answering as the runtime would: Asked hears each request the shell submits, and Answer, once a frame,
// publishes the answers to what was asked since the last one. Once the player has accepted the code or
// acknowledged the warning the door is open: the room asked for again is left waiting, as the lab leaves any join.
class ModerationLab {
public:
    explicit ModerationLab(ModerationDoor door) : door_(std::move(door)) {}
    void Asked(const sf4e::netplay::tournament::Command& command) {
        using Op = sf4e::netplay::tournament::Command::Op;
        if (command.op == Op::RoomTicket || command.op == Op::RoomCreate) admission_ = command.request;
        else if (command.op == Op::ModerationStanding) standing_ = command.request;
        else if (command.op == Op::ConductAccept || command.op == Op::WarningAcknowledge) passed_ = command.request;
    }
    void Answer(sf4e::netplay::publicrooms::Status& rooms) {
        if (admission_ && !open_) { rooms.failure = door_.refusal; rooms.admission = {}; rooms.admitting = 0; rooms.answered = admission_; }
        if (standing_) rooms.moderation = {standing_, {}, door_.standing};
        if (passed_) { rooms.moderation = {passed_, {}, {}}; open_ = true; }
        admission_ = standing_ = passed_ = 0;
    }
private:
    ModerationDoor door_;
    bool open_ = false;
    // The identity of each kind of request waiting for its answer, 0 for none.
    std::uint64_t admission_ = 0, standing_ = 0, passed_ = 0;
};
}

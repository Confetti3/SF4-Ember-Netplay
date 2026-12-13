// A room member's Report page (docs/design/MODERATION.md, "Who was in a room,
// finding a player, reports"): opened from Report on another member's popout or
// page in a public room whose bridge takes reports, titled with their name. It
// lists the reasons and Back; a reason asks once before the report goes, and
// the reasons wait while it is in flight. How it ended is said as a toast, as
// the room's other requests are. What may be reported and how a report goes and
// ends is netplay::reports'; this asks and says.
#include "ApplicationShell.hxx"
#include "MenuRows.hxx"
#include "Theme.hxx"
#include "../common/Localization.hxx"

namespace sf4e { namespace ui {
namespace {
using netplay::reports::ReasonWords;
using netplay::reports::Reasons;

// A reason's row on the page: "report-hate", "report-spam", ...
std::string RowOf(const ReasonWords& words) { return std::string("report-") + words.wire; }
}

class ApplicationShell::RoomReportScreens final : public ScreenPanel {
public:
    static constexpr const char* Screen = "room-report";
    static constexpr const char* BackRow = "report-back";
    bool Owns(const std::string& screen) const override { return screen == Screen; }
    std::vector<MenuEntry> Rows(const ScreenFrame& f, bool, std::string& title) const override {
        const auto& reports = f.shell.reports_;
        std::vector<MenuEntry> rows;
        if (const auto* target = reports.Opened()) {
            title = loc::Tf("report.title", target->name);
            NoteUserText(target->name);
            for (const auto& words : Reasons)
                rows.push_back(Row(RowOf(words), loc::T(words.label), loc::T("report.reason_detail"), !reports.Sending()));
        } else title = loc::T("report.action");
        rows.push_back(Row(BackRow, loc::T("common.back"), loc::T("report.back_detail")));
        return rows;
    }
    void Status(const ScreenFrame& f, std::string& status, Tone& tone) const override {
        if (!f.shell.reports_.Sending()) return;
        status = loc::T("report.sending");
        tone = Tone::Pending;
    }
    bool Activate(const ScreenFrame& f, const MenuAction& a, const Submit&) const override {
        auto& shell = f.shell;
        if (a.id == BackRow) { shell.menu_.navigation.Return(); return true; }
        for (const auto& words : Reasons) {
            if (a.id != RowOf(words)) continue;
            if (shell.reports_.Choose(words.reason)) shell.AskReport();
            return true;
        }
        return false;
    }
    // Its rows and Back alone, as the member's page: the room's shortcuts still work here.
    void Dress(const ScreenFrame& f, GameMenu& menu) const override {
        if (f.view.room.roomEpoch) menu.shortcutHints.clear();
    }
};

const ScreenPanel& ApplicationShell::RoomReportOwner() {
    static const RoomReportScreens report{};
    return report;
}

std::optional<netplay::reports::Target> ApplicationShell::ReportTarget(const ShellView& v, room::MemberId member) const {
    const auto* m = room::FindMember(v.room, member);
    if (!m) return std::nullopt;
    return netplay::reports::TargetOf(publicRooms_.ReportRoom(), v.room, *m);
}

void ApplicationShell::OpenReport(const ShellView& v) {
    auto target = ReportTarget(v, selectedMember_);
    if (!target) { error_ = loc::T("room.member_left.detail"); return; }
    reports_.Open(std::move(*target));
    menu_.navigation.Push(RoomReportScreens::Screen);
}

// Cancel first and highlighted, as every question that gives something up opens.
void ApplicationShell::AskReport() {
    const auto* target = reports_.Opened();
    const auto reason = reports_.Asked();
    if (!target || !reason) return;
    NoticeDialog ask{loc::Tf(netplay::reports::WordsOf(*reason).question, target->name), loc::Tf("report.title", target->name),
        {{loc::T("common.cancel"), NoticeResult::Dismissed}, {loc::T("report.action"), NoticeResult::ReportPlayer}}};
    ask.asked = true;
    menu_.ShowNotice(std::move(ask));
}

void ApplicationShell::UpdateReport(const ShellView& v, const Submit& submit) {
    reports_.Update(v.publicRooms.report, clock_.Now(), [&](netplay::tournament::Command command) {
        commands::Tournament action;
        action.tournament = std::move(command);
        return submit(std::move(action));
    });
    const auto outcome = reports_.TakeOutcome();
    if (!outcome) return;
    const auto& words = netplay::reports::WordsOf(*outcome);
    Notifications::Item said;
    said.text = loc::T(words.text);
    said.tone = words.taken ? Tone::Success : Tone::Error;
    // Said again if Ember hides it before it is read, as the room's friend requests are.
    said.again = true;
    Tell(std::move(said), words.taken ? 4 : 6);
    // A report the bridge has closes the page, back to where Report was chosen.
    if (words.taken && menu_.navigation.Screen() == RoomReportScreens::Screen) menu_.navigation.Return();
}
} }

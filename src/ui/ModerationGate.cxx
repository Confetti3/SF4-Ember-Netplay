#include "ModerationGate.hxx"
#include "MenuRows.hxx"
#include "PublicRoomsPanel.hxx"
#include "ShellView.hxx"
#include "../common/LocalTime.hxx"
#include "../common/Localization.hxx"
#include <algorithm>
#include <cstddef>
#include <iterator>
#include <utility>

namespace sf4e { namespace ui {
namespace {
using netplay::moderation::Kind;
using netplay::tournament::Command;

constexpr const char* ConductRefusal = "conduct_required";
constexpr const char* WarningRefusal = "warning_pending";
constexpr const char* CaseRefusal = "sanctioned";
// The rows that answer a page: each is its page's one Ember button.
constexpr const char* AcceptRow = "conduct-accept";
constexpr const char* AcknowledgeRow = "case-acknowledge";
// As long as a create or ticket is waited for.
constexpr double AnswerSeconds = 65;

// The code of conduct, in the order the screen shows it: each part's heading and text.
constexpr std::pair<const char*, const char*> ConductParts[] = {
    {"conduct.respect", "conduct.respect_detail"},
    {"conduct.fair", "conduct.fair_detail"},
    {"conduct.spam", "conduct.spam_detail"},
    {"conduct.consequences", "conduct.consequences_detail"},
};

// What a case's page says of its kind, in the enum's order: its heading, what
// the case does to the player, and how heavily the page marks it.
struct KindPage { Kind kind; const char* heading; const char* effect; ModerationNotice::Severity severity; };
constexpr KindPage KindPages[] = {
    {Kind::Warning, "moderation.warning_title", "moderation.warning_detail", ModerationNotice::Severity::Warning},
    {Kind::Mute, "moderation.mute_title", "moderation.mute_detail", ModerationNotice::Severity::Notice},
    {Kind::Timeout, "moderation.timeout_title", "moderation.timeout_detail", ModerationNotice::Severity::Barred},
    {Kind::Ban, "moderation.ban_title", "moderation.ban_detail", ModerationNotice::Severity::Barred},
};
constexpr bool KindPagesInOrder() {
    for (std::size_t i = 0; i < std::size(KindPages); ++i) if (static_cast<std::size_t>(KindPages[i].kind) != i) return false;
    return true;
}
static_assert(KindPagesInOrder(), "A case kind's page is not at its place in the table");
const KindPage& PageOf(Kind kind) { return KindPages[static_cast<std::size_t>(kind)]; }

// The case a refusal stands for: the warning it waits on, else what keeps the
// player out, else the mute that keeps them from creating.
std::optional<netplay::moderation::Case> CaseBehind(const netplay::moderation::Standing& standing, bool warning) {
    if (warning && standing.warning) return standing.warning;
    if (standing.barred) return standing.barred;
    return standing.muted;
}
}

bool ModerationGate::Handles(const std::string& failure) {
    return failure == ConductRefusal || failure == WarningRefusal || failure == CaseRefusal;
}

void ModerationGate::Refused(const std::string& failure, const std::string& bridge) {
    Reset();
    bridge_ = bridge;
    if (failure == ConductRefusal) {
        step_ = Step::Conduct;
        screen_ = ConductScreen;
        return;
    }
    step_ = Step::Reading;
    warning_ = failure == WarningRefusal;
}

bool ModerationGate::Update(const ShellView& v, const std::string& screen, const Submit& submit, double now, std::uint64_t& lastRequest) {
    // Back from the gate's screen leaves the refusal unanswered.
    if ((step_ == Step::Conduct || step_ == Step::Case) && screen_.empty() && !Owns(screen)) { Reset(); return false; }
    if (step_ != Step::Reading && step_ != Step::Accepting && step_ != Step::Acknowledging) return false;
    const auto& answer = v.publicRooms.moderation;
    if (!sent_) {
        Command command;
        command.op = step_ == Step::Reading ? Command::Op::ModerationStanding :
            step_ == Step::Accepting ? Command::Op::ConductAccept : Command::Op::WarningAcknowledge;
        command.bridgeId = bridge_;
        command.caseId = case_.id;
        // Beyond every identity the runtime has answered, so no earlier answer can pass for this one's.
        lastRequest = (std::max)(lastRequest, answer.request) + 1;
        command.request = lastRequest;
        commands::Tournament action;
        action.tournament = std::move(command);
        if (!submit(std::move(action))) { Reset(); Say(loc::T("error.queue_failed")); return false; }
        sent_ = lastRequest;
        sentAt_ = now;
        return false;
    }
    if (answer.request != sent_) {
        if (now - sentAt_ > AnswerSeconds) { Reset(); Say(PublicRoomsPanel::FailureText("unavailable")); }
        return false;
    }
    sent_ = 0;
    if (!answer.failure.empty()) { Reset(); Say(PublicRoomsPanel::FailureText(answer.failure)); return false; }
    if (step_ != Step::Reading) { step_ = Step::Idle; return true; }
    const auto shown = CaseBehind(answer.standing, warning_);
    // Lifted or ended since the refusal: nothing stands in the way now.
    if (!shown) { step_ = Step::Idle; return true; }
    case_ = *shown;
    step_ = Step::Case;
    screen_ = CaseScreen;
    return false;
}

bool ModerationGate::TakeScreen(std::string& screen) {
    if (screen_.empty()) return false;
    screen = std::move(screen_); screen_.clear();
    return true;
}

bool ModerationGate::TakeSaid(std::string& text) {
    if (said_.empty()) return false;
    text = std::move(said_); said_.clear();
    return true;
}

std::vector<MenuEntry> ModerationGate::Rows(const std::string& screen, std::string& title) const {
    if (screen == ConductScreen) {
        title = loc::T("conduct.title");
        return {ConfirmRow(AcceptRow, loc::T("conduct.accept"), loc::T("conduct.accept_detail"), step_ == Step::Conduct),
            Row("conduct-later", loc::T("conduct.later"), loc::T("conduct.later_detail"))};
    }
    title = loc::T("moderation.title");
    std::vector<MenuEntry> rows;
    const bool warning = case_.kind == Kind::Warning;
    if (warning) rows.push_back(ConfirmRow(AcknowledgeRow, loc::T("moderation.acknowledge"), loc::T("moderation.acknowledge_detail"), step_ == Step::Case));
    rows.push_back(Row("case-back", loc::T("common.back"), loc::T(warning ? "moderation.later_detail" : "moderation.back_detail")));
    return rows;
}

ModerationNotice ModerationGate::Notice(const std::string& screen) const {
    return screen == ConductScreen ? ConductNotice() : CaseNotice(case_);
}

ModerationNotice ModerationGate::ConductNotice() {
    ModerationNotice notice;
    notice.heading = loc::T("conduct.intro");
    notice.lead = loc::T("conduct.intro_detail");
    for (const auto& part : ConductParts) notice.parts.push_back({loc::T(part.first), loc::T(part.second)});
    notice.primary = AcceptRow;
    return notice;
}

ModerationNotice ModerationGate::CaseNotice(const netplay::moderation::Case& shown) {
    const KindPage& page = PageOf(shown.kind);
    const bool warning = shown.kind == Kind::Warning;
    ModerationNotice notice;
    notice.severity = page.severity;
    notice.heading = loc::T(page.heading);
    notice.lead = loc::T(page.effect);
    if (!shown.reason.empty()) notice.reason = ModerationNotice::Part{loc::T("moderation.reason"), shown.reason};
    // A warning stands until it is acknowledged; any other case ends at a time, told in this PC's, or at none.
    if (!warning) {
        notice.ends = shown.until ? ModerationNotice::Fact{loc::T("moderation.ends"), LocalTime(shown.until), loc::T("moderation.ends_detail")} :
            ModerationNotice::Fact{loc::T("moderation.ends"), loc::T("moderation.never_ends"), {}};
    }
    notice.appeal = ModerationNotice::Part{loc::T("moderation.appeal"), loc::T("moderation.appeal_detail")};
    if (warning) notice.primary = AcknowledgeRow;
    return notice;
}

bool ModerationGate::Activate(const MenuAction& a, MenuNavigation& nav) {
    if (a.id == AcceptRow || a.id == AcknowledgeRow) {
        if (step_ == Step::Conduct || step_ == Step::Case) step_ = a.id == AcceptRow ? Step::Accepting : Step::Acknowledging;
        nav.Return();
        return true;
    }
    if (a.id == "conduct-later" || a.id == "case-back") { Reset(); nav.Return(); return true; }
    return false;
}

bool ModerationGate::Status(std::string& status) const {
    if (step_ == Step::Reading) status = loc::T("moderation.reading");
    else if (step_ == Step::Accepting || step_ == Step::Acknowledging) status = loc::T("moderation.saving");
    else return false;
    return true;
}

void ModerationGate::Reset() {
    step_ = Step::Idle;
    bridge_.clear(); screen_.clear();
    case_ = {};
    warning_ = false;
    sent_ = 0;
}

void ModerationGate::Say(std::string text) { said_ = std::move(text); }
} }

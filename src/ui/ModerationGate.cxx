#include "ModerationGate.hxx"
#include "MenuRows.hxx"
#include "PublicRoomsPanel.hxx"
#include "ShellView.hxx"
#include "../common/LocalTime.hxx"
#include "../common/Localization.hxx"
#include <algorithm>
#include <utility>

namespace sf4e { namespace ui {
namespace {
using netplay::moderation::Kind;
using netplay::tournament::Command;

constexpr const char* ConductRefusal = "conduct_required";
constexpr const char* WarningRefusal = "warning_pending";
constexpr const char* CaseRefusal = "sanctioned";
// As long as a create or ticket is waited for.
constexpr double AnswerSeconds = 65;

// The code of conduct, in the order the screen shows it: each part's heading and text.
constexpr std::pair<const char*, const char*> ConductParts[] = {
    {"conduct.respect", "conduct.respect_detail"},
    {"conduct.fair", "conduct.fair_detail"},
    {"conduct.spam", "conduct.spam_detail"},
    {"conduct.consequences", "conduct.consequences_detail"},
};

const char* TitleOf(Kind kind) {
    switch (kind) {
    case Kind::Warning: return "moderation.warning_title";
    case Kind::Mute: return "moderation.mute_title";
    case Kind::Timeout: return "moderation.timeout_title";
    case Kind::Ban: return "moderation.ban_title";
    }
    return "moderation.title";
}

// What the case does to the player, beside its reason.
const char* EffectOf(Kind kind) {
    switch (kind) {
    case Kind::Warning: return "moderation.warning_detail";
    case Kind::Mute: return "moderation.mute_detail";
    case Kind::Timeout: return "moderation.timeout_detail";
    case Kind::Ban: return "moderation.ban_detail";
    }
    return "moderation.title";
}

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
    std::vector<MenuEntry> rows;
    if (screen == ConductScreen) {
        title = loc::T("conduct.title");
        rows.push_back(InfoRow("conduct-intro", loc::T("conduct.intro"), {}, loc::T("conduct.intro_detail")));
        for (const auto& part : ConductParts) rows.push_back(InfoRow(std::string("conduct-") + part.first, loc::T(part.first), {}, loc::T(part.second)));
        rows.push_back(ConfirmRow("conduct-accept", loc::T("conduct.accept"), loc::T("conduct.accept_detail"), step_ == Step::Conduct));
        rows.push_back(Row("conduct-later", loc::T("conduct.later"), loc::T("conduct.later_detail")));
        return rows;
    }
    title = loc::T(TitleOf(case_.kind));
    auto reason = InfoRow("case-reason", loc::T("moderation.reason"), {}, case_.reason);
    reason.detailText = DetailText::Chat;
    rows.push_back(std::move(reason));
    rows.push_back(InfoRow("case-effect", loc::T(TitleOf(case_.kind)), {}, loc::T(EffectOf(case_.kind))));
    if (case_.kind != Kind::Warning) {
        const std::string ends = case_.until ? LocalTime(case_.until) : std::string(loc::T("moderation.never_ends"));
        rows.push_back(InfoRow("case-ends", loc::T("moderation.ends"), ends, loc::T("moderation.ends_detail")));
    }
    rows.push_back(InfoRow("case-appeal", loc::T("moderation.appeal"), {}, loc::T("moderation.appeal_detail")));
    if (case_.kind == Kind::Warning)
        rows.push_back(ConfirmRow("case-acknowledge", loc::T("moderation.acknowledge"), loc::T("moderation.acknowledge_detail"), step_ == Step::Case));
    rows.push_back(Row("case-back", loc::T("common.back"), loc::T(case_.kind == Kind::Warning ? "moderation.later_detail" : "moderation.back_detail")));
    return rows;
}

bool ModerationGate::Activate(const MenuAction& a, MenuNavigation& nav) {
    if (a.id == "conduct-accept" || a.id == "case-acknowledge") {
        if (step_ == Step::Conduct || step_ == Step::Case) step_ = a.id == "conduct-accept" ? Step::Accepting : Step::Acknowledging;
        nav.Return();
        return true;
    }
    if (a.id == "conduct-later" || a.id == "case-back") { Reset(); nav.Return(); return true; }
    return a.id.compare(0, 8, "conduct-") == 0 || a.id.compare(0, 5, "case-") == 0;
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

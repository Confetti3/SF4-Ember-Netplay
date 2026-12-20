#include "TrainingRowKit.hxx"
#include "TrainingRemote.hxx"
#include "MusicPanel.hxx"
#include "GameMenu.hxx"
#include "../training/RemoteOptions.hxx"

// The Basic Settings and Dummy Settings tabs (spec 3.1, 3.2).
namespace sf4e { namespace ui { namespace training_rows {
namespace {
using training::Action;
using training::Command;
using training::DummyState;
// The dummy's settings as the game's Training menu numbers them, and their
// names (the phone remote's table has both).
const training::remote::DummyKind& KindOf(const char* id) { return training::remote::DummyKindOf(id); }
std::vector<Option> Words(const char* id) {
    std::vector<Option> options;
    for (const auto& choice : KindOf(id).choices) options.push_back({choice.value, loc::T(choice.key)});
    return options;
}
// One of the game's own settings: the row reads what the game reports and tells it a change.
TrainingRow GameSetting(const char* id, const char* page, const char* label, const char* kind, int DummyState::* field, const char* detail) {
    auto row = Pick(id, page, label, detail, [kind](const RowContext&) { return Words(kind); },
        [field](const RowContext& c) { return c.view.dummy.*field; },
        [field](const RowContext& c, int value) {
            Command command; command.action = Action::DummyState; command.dummy.*field = value;
            if (!Send(c, command)) training_lab::Notice(loc::T("training.command_rejected"), true);
        });
    row.why = [field](const RowContext& c) { return c.view.dummy.*field < 0 ? "training.menu.why.not_reported" : nullptr; };
    return row;
}
// Where Corner puts the dummy and the player, kept for the session.
int cornerWall[2] = {-1, -1};
TrainingRow Corner(const char* id, const char* label, const char* detail, int cornered) {
    auto row = Pick(id, "basic", label, detail, [](const RowContext&) { return std::vector<Option>{{-1, loc::T("training.menu.basic.wall.left")}, {1, loc::T("training.menu.basic.wall.right")}}; },
        [cornered](const RowContext&) { return cornerWall[cornered]; },
        [cornered](const RowContext&, int wall) { cornerWall[cornered] = wall; });
    row.why = NotInFight;
    // Select places the fighters and closes the controls to show it.
    row.act = [cornered](const RowContext& c) {
        Command command; command.action = Action::Corner; command.wall = cornerWall[cornered]; command.cornered = cornered;
        if (!Send(c, command, true)) training_lab::Notice(loc::T("training.command_rejected"), true);
    };
    return row;
}
// What Controls last had the dummy do, for when it goes back to Dummy.
int lastAction = 0;
}
std::vector<TrainingRow> BasicRows() {
    std::vector<TrainingRow> rows;
    TrainingRow save = Do("basic.save-pos", "basic", "training.position.save", "training.position.save.detail", [](const RowContext& c) { training_lab::SavePosition(c.view, c.submit); });
    save.why = NotInFight;
    rows.push_back(save);
    TrainingRow reset = Do("basic.reset-pos", "basic", "training.position.reset", "training.position.reset.detail", [](const RowContext& c) { training_lab::ResetPosition(c.view, c.submit); });
    reset.why = [](const RowContext& c) -> const char* { return NotInFight(c) ? NotInFight(c) : !c.view.checkpoint ? "training.menu.why.no_position" : nullptr; };
    rows.push_back(reset);
    rows.push_back(Corner("basic.corner-dummy", "training.menu.basic.corner_dummy", "training.menu.basic.corner_dummy.detail", 1));
    rows.push_back(Corner("basic.corner-you", "training.menu.basic.corner_you", "training.menu.basic.corner_you.detail", 0));
    auto super = GameSetting("basic.super", "basic", "training.dummy.super", "super", &DummyState::super, "training.dummy.detail");
    super.phone = "super";
    rows.push_back(super);
    auto revenge = GameSetting("basic.revenge", "basic", "training.dummy.revenge", "revenge", &DummyState::revenge, "training.dummy.detail");
    revenge.phone = "revenge";
    rows.push_back(revenge);
    rows.push_back(Switch("basic.oil", "basic", "training.data.oil_full", "training.data.oil_full.detail",
        [](const RowContext&) { return training_lab::State().meter.oilFull; }, [](const RowContext&, bool on) { training_lab::State().meter.oilFull = on; training_lab::Save(); }));
    TrainingRow music = Switch("basic.ultra-music", "basic", "training.data.ultra_music", "training.data.ultra_music.detail",
        [](const RowContext&) { return training_lab::State().meter.ultraMusic; }, [](const RowContext&, bool on) { training_lab::State().meter.ultraMusic = on; training_lab::Save(); });
    music.why = [](const RowContext&) { return training_lab::State().ultraMusicAvailable ? nullptr : "training.menu.why.music_hook"; };
    rows.push_back(music);
    rows.push_back(Open("basic.music", "basic", "music.title", "music.settings.detail", MusicScreen, [](const RowContext&) { return std::string(); }));
    rows.push_back(Open("basic.shortcuts", "basic", "training.menu.basic.shortcuts", "training.menu.basic.shortcuts.detail", "shortcuts", [](const RowContext&) { return std::string(); }));
    TrainingRow remote = Open("basic.remote", "basic", "training.remote", "training.remote.detail", "remote", [](const RowContext&) { return std::string(); });
    remote.listed = [](const RowContext&) { return TrainingRemoteOffered(); };
    rows.push_back(remote);
    TrainingRow room = Do("basic.back-to-room", "basic", "training.back_to_room", "training.back_to_room.detail", [](const RowContext& c) {
        TrainingBackToRoomPress(c.view, c.submit); ForwardMenuAction({MenuAction::Close});
    });
    room.listed = [](const RowContext& c) { return c.room && c.room->InRoom(); };
    room.describe = [](const RowContext& c) { return c.room ? loc::Tf("training.back_to_room.detail", c.room->room) : std::string(); };
    rows.push_back(room);
    return rows;
}
std::vector<TrainingRow> DummyRows() {
    std::vector<TrainingRow> rows;
    // Controls: the dummy (a stance below), the CPU or a second player; the game's own record and
    // playback (5 and 6) are set in its pause menu and read as Dummy.
    auto controls = Pick("dummy.controls", "dummy", "training.menu.dummy.controls", "training.menu.dummy.controls.detail",
        [](const RowContext&) { return std::vector<Option>{{0, loc::T("training.menu.dummy.controls.dummy")}, {3, loc::T("training.dummy.cpu")}, {4, loc::T("training.dummy.human")}}; },
        [](const RowContext& c) { const int a = c.view.dummy.action; return a == 3 || a == 4 ? a : 0; },
        [](const RowContext& c, int value) {
            Command command; command.action = Action::DummyState; command.dummy.action = value == 0 ? lastAction : value;
            if (!Send(c, command)) training_lab::Notice(loc::T("training.command_rejected"), true);
        });
    controls.why = [](const RowContext& c) { return c.view.dummy.action < 0 ? "training.menu.why.not_reported" : nullptr; };
    controls.phone = "action";
    rows.push_back(controls);
    auto action = Pick("dummy.action", "dummy", "training.menu.dummy.action", "training.menu.dummy.action.detail",
        [](const RowContext&) { return std::vector<Option>{{0, loc::T("training.dummy.stand")}, {1, loc::T("training.dummy.crouch")}, {2, loc::T("training.dummy.jump")}}; },
        [](const RowContext& c) { return c.view.dummy.action; },
        [](const RowContext& c, int value) {
            lastAction = value;
            Command command; command.action = Action::DummyState; command.dummy.action = value;
            if (!Send(c, command)) training_lab::Notice(loc::T("training.command_rejected"), true);
        });
    action.why = [](const RowContext& c) {
        const int a = c.view.dummy.action;
        return a < 0 ? "training.menu.why.not_reported" : a == 3 || a == 4 ? "training.menu.why.controls_not_dummy" : nullptr;
    };
    // The game's record and playback read as what they are, and stepping puts the dummy back to a stance.
    action.unknown = [](const RowContext& c) {
        const int a = c.view.dummy.action;
        return a == 5 ? std::string(loc::T("training.record")) : a == 6 ? std::string(loc::T("training.play")) : std::string();
    };
    action.phone = "action";
    rows.push_back(action);
    auto counter = GameSetting("dummy.counter", "dummy", "training.dummy.counter", "counterHit", &DummyState::counterHit, "training.dummy.detail");
    counter.phone = "counterHit";
    rows.push_back(counter);
    auto guard = GameSetting("dummy.guard", "dummy", "training.dummy.guard", "guard", &DummyState::guard, "training.dummy.detail");
    guard.phone = "guard";
    rows.push_back(guard);
    auto count = Pick("dummy.block-count", "dummy", "training.reply.blocks", "training.reply.blocks.detail",
        [](const RowContext&) {
            std::vector<Option> options;
            for (int n = 1; n <= training::MaxReplyBlocks; ++n) options.push_back({n, std::to_string(n)});
            return options;
        },
        [](const RowContext&) { return training_lab::State().plans[training::Reversal::OnBlock].blocks; },
        [](const RowContext& c, int value) { training_lab::State().plans[training::Reversal::OnBlock].blocks = value; CommitPlans(c); });
    count.why = [](const RowContext&) { return training::ReversalOn(training_lab::State().plans, static_cast<int>(training::Reversal::OnBlock)) ? nullptr : "training.menu.why.needs_block"; };
    count.phone = "replyBlocks";
    rows.push_back(count);
    auto quick = GameSetting("dummy.quick", "dummy", "training.dummy.quick", "quickStand", &DummyState::quickStand, "training.dummy.detail");
    quick.phone = "quickStand";
    rows.push_back(quick);
    return rows;
}
} } }

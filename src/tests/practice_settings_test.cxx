#include "../training/FighterMoves.hxx"
#include "../training/PracticeSettings.hxx"
#include "test_support.hxx"
#include <cctype>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace sf4e::training;
using nlohmann::json;

int main() {
    // Decode the complete resulting pair, including defaults, before use.
    const auto keys = [](const char* text, int reset, int save) {
        const auto result = ReadPositionKeys(json::parse(text));
        CHECK(result[0] == reset && result[1] == save);
        CHECK(result[0] < 0 || result[0] != result[1]);
    };
    keys("{}", 1, 10);
    keys(R"({"reset_position":10})", 10, 1);
    keys(R"({"reset_position":10,"save_position":"invalid"})", 10, 1);
    keys(R"({"reset_position":10,"save_position":10})", 10, 1);
    keys(R"({"save_position":1})", 1, 10);
    keys(R"({"reset_position":3,"save_position":3})", 3, 10);
    keys(R"({"reset_position":3,"save_position":8})", 3, 8);
    keys(R"({"reset_position":9,"save_position":4})", 1, 10);
    keys(R"({"reset_position":false,"save_position":1.5})", 1, 10);
    keys(R"({"reset_position":-2,"save_position":12})", 1, 10);
    keys(R"({"reset_position":18446744073709551615,"save_position":null})", 1, 10);
    keys(R"({"reset_position":-1,"save_position":-1})", -1, -1);
    keys(R"({"reset_position":10,"save_position":-1})", 10, -1);
    keys(R"({"reset_position":-1,"save_position":1})", -1, 1);
    keys("[0,10,2,3,4,null]", 10, 1);
    keys("[0,10,2,3,4,10]", 10, 1);
    keys("[0,8,2,3,4,3]", 8, 3);
    keys("[0,null,2,3,4,1]", 1, 10);
    keys("[0,-1,2,3,4,-1]", -1, -1);
    keys("[0,1]", 1, 10);
    for (const char* bad : {"null", "true", "42", "\"keys\""}) keys(bad, 1, 10);
    for (int reset = -1; reset < 12; ++reset) for (int save = -1; save < 12; ++save) {
        const auto pair = ReadPositionKeys(json{{"reset_position", reset}, {"save_position", save}});
        CHECK(FreePositionKey(pair[0]) && FreePositionKey(pair[1]));
        CHECK(pair[0] < 0 || pair[0] != pair[1]);
    }

    // All formerly shared aliases migrate to the same canonical inputs.
    const char* names[] = {"focus", "focusattack", "redfocus", "redfocusattack", "falv1", "falv2", "falv3",
        "focusattacklv1", "focusattacklv2", "focusattacklv3", "redfalv1", "redfalv2", "redfalv3",
        "redfocusattacklv1", "redfocusattacklv2", "redfocusattacklv3", "throw", "backthrow", "taunt",
        "dash", "backdash", "jump", "jumpforward", "jumpback"};
    const char* notation[] = {"MP+MK", "MP+MK", "LP+MP+MK", "LP+MP+MK", "MP+MK", "[MP+MK]", "[MP+MK]",
        "MP+MK", "[MP+MK]", "[MP+MK]", "LP+MP+MK", "[LP+MP+MK]", "[LP+MP+MK]",
        "LP+MP+MK", "[LP+MP+MK]", "[LP+MP+MK]", "LP+LK", "4LP+LK", "HP+HK", "66", "44", "8", "9", "7"};
    std::string error;
    for (std::size_t i = 0; i < sizeof(names) / sizeof(*names); ++i) {
        sf4e::combo::Step step;
        CHECK(sf4e::combo::ParseStep(notation[i], step, error));
        const auto migrated = MigrateReplyMoves(names[i]);
        CHECK(migrated == sf4e::combo::Canonical(step));
        CHECK(MigrateReplyMoves(migrated) == migrated);
        ReplyChoice plan;
        CHECK(BuildReply(migrated, plan, error) && !plan.moves.empty());
        // Made once, for the dummy facing right, as a slot holds it.
        sf4e::combo::Compiled compiled;
        CHECK(sf4e::combo::Synthesize({notation[i]}, true, compiled, error));
        const auto& expected = compiled.frames;
        CHECK(plan.moves.size() == expected.size());
        for (std::size_t frame = 0; frame < expected.size() && frame < plan.moves.size(); ++frame) {
            const auto& got = plan.moves[frame]; const auto& want = expected[frame];
            CHECK(got.raw == want.raw && got.mapped == want.mapped && got.wait == want.wait && got.offset == want.offset);
        }
    }
    CHECK(MigrateReplyMoves(" Dash > back dash > THROW > Focus > jump ") == "66 > 44 > 5LP+LK > 5MP+MK > 8");
    CHECK(MigrateReplyMoves("2MK xx focus attack > dash") == "2MK > xx 5MP+MK > 66");
    CHECK(MigrateReplyMoves("2MK > xx 623HP") == "2MK > xx 623HP");
    CHECK(MigrateReplyMoves("dash > Hadoken") == "dash > Hadoken");
    // Invalid saved text (including a nonempty separator-only line) cannot
    // erase a typed reply and silently switch the command to a recording.
    ReplyChoice result; result.moves = {{0x10, 0x10, 0, 0}};
    // A reply plays from its first pressed frame, so one starting with a wait
    // is refused, as are holds with no move to time the reply by and a
    // neutral "5", which presses nothing.
    for (const char* bad : {"Hadoken", "dash", "> ,", "2MK > nonsense", "xx 623HP", "10f > 5MK", "[1]", "[2]7195f > 5MK", "[4] > 10f > 5MK",
             "[2]30f", "[2]30f > [4]10f", "[2]30f > [4]10f > [1]5f", "5", "[2]30f > 5",
             "[2]30f > 3f > [4]10f > 5", "[2]30f > 5 > 5MK"}) {
        error.clear();
        CHECK(!BuildReply(bad, result, error) && !error.empty());
        CHECK(result.moves.size() == 1 && result.moves[0].raw == 0x10);
    }
    CHECK(BuildReply("", result, error) && result.moves.empty());
    CHECK(BuildReply("[1] > 3HP", result, error) && !result.moves.empty() && BuildReply("[2]30f > 5MK", result, error));
    // The first move's own offset rides with the plan, and goes with typed moves.
    CHECK(BuildReply("[2]30f > 5MK@+3", result, error) && result.offset == 3 && ValidChoice(result));
    // A plan built is one the dummy takes: its frames and schedule agree.
    for (const char* line : {"5MK", "[2]30f > 8#45", "[2]30f > 66#45@+2", "[2]30f > [4] > 5MK", "5LP > [4] > 66#60", "[1] > 623HP > xx 5MP+MK", "[KK]210f > ]KK["}) {
        ReplyChoice built; error.clear();
        CHECK(BuildReply(line, built, error) && ValidChoice(built));
    }
    CHECK(BuildReply("", result, error) && result.offset == 0 && result.moves.empty());

    // Every move the pick list offers is a reply the plan builder takes: the
    // same ones for every fighter, then each fighter's own.
    for (const auto& move : UniversalMoves) {
        ReplyChoice reply; error.clear();
        CHECK(BuildReply(move.moves, reply, error) && !reply.moves.empty());
    }
    for (const auto& move : FighterMoves) {
        ReplyChoice reply; error.clear();
        CHECK(BuildReply(move.moves, reply, error) && !reply.moves.empty());
    }
    // Rolento's EX Mekong Delta Attack is the flip (5PPP) followed by three punches again (.bcm DELTAATTACK_EX, 250 meter).
    {
        bool found = false;
        for (const auto* move : MovesOf("RLN")) if (std::strcmp(move->name, "EX Mekong Delta Attack (Flip)") == 0) found = std::strcmp(move->moves, "5PPP > ~ PPP@+16") == 0;
        CHECK(found);
    }
    CHECK(MovesOf("CDY").size() >= 20 && MovesOf("RYU").size() >= 10 && MovesOf("XXX").empty() && MovesOf(nullptr).empty());
    {
        // The pick list shows a move's strengths in the order its rows come (TrainingPanel AddPick), so every move's
        // rows go weakest to strongest, EX last: LP/LK, MP/MK, HP/HK, EX, for the punches and for the kicks apart. A row with
        // no strength is not in the order.
        std::map<std::string, int> last;
        for (const auto& move : FighterMoves) {
            std::string name = move.name; int rank = -1;
            if (name.compare(0, 3, "EX ") == 0) { name.erase(0, 3); rank = 3; }
            const auto space = name.rfind(' ');
            if (space != std::string::npos && space + 1 < name.size() && name.find_first_not_of("LMHPK+", space + 1) == std::string::npos) {
                const auto buttons = name.substr(space + 1); name.erase(space);
                if (rank < 0 && buttons.size() == 2 && buttons.find('+') == std::string::npos) rank = static_cast<int>(std::string("LMH").find(buttons[0]));
            }
            if (rank < 0) continue;
            const auto at = last.try_emplace(std::string(move.code) + ' ' + name + ' ' + std::string(1, move.moves[std::string(move.moves).find_last_of("PK")]), rank).first;
            CHECK(at->second <= rank);
            at->second = rank;
        }
        std::vector<std::string> mallet;
        for (const auto* move : MovesOf("ELN")) if (std::string(move->name).find("Mallet Smash") != std::string::npos) mallet.push_back(std::string(move->name) + " " + move->moves);
        CHECK((mallet == std::vector<std::string>{"Mallet Smash LP 63214LP", "Mallet Smash MP 63214MP", "Mallet Smash HP 63214HP", "EX Mallet Smash 63214PP"}));
    }
    {
        // The slots that are on make the choices, with their weights.
        ReplySlots slots;
        slots[0] = {"]HP[", true, 3}; slots[1] = {"623P", true, 2}; slots[2] = {"44", false, 5}; slots[3] = {"", true, 1};
        std::vector<ReplyChoice> choices; error.clear();
        CHECK(BuildSlotChoices(slots, choices, error) && choices.size() == 2 && choices[0].weight == 3 && choices[1].weight == 2);
        for (const auto& choice : choices) CHECK(ValidChoice(choice));
        slots[0].on = slots[1].on = false;
        CHECK(BuildSlotChoices(slots, choices, error) && choices.empty());
        slots[2] = {"not a move", true, 1};
        choices.resize(3);
        CHECK(!BuildSlotChoices(slots, choices, error) && choices.size() == 3);
    }
    CHECK(MigrateReplyMoves("throw") == "5LP+LK" && MigrateReplyMoves("dash") == "66");

    // The meter's options: angled bars and no recovery number unless saved
    // as flat and true, and a round trip keeps each one apart from the other.
    for (const char* defaults : {"null", "{}", "[]", "true", R"({"style":"Flat","hud_recovery":"true"})", R"({"style":1,"hud_recovery":1})",
        R"({"style":"angled","hud_recovery":false})"}) {
        const auto options = ReadMeterOptions(json::parse(defaults));
        CHECK(options.style == MeterStyle::Angled && !options.recovery);
    }
    CHECK(ReadMeterOptions(json::parse(R"({"style":"flat"})")).style == MeterStyle::Flat);
    for (const char* shown : {"{}", R"({"frames_shown":30})", R"({"frames_shown":"90"})", R"({"frames_shown":90.5})", R"({"frames_shown":-60})"})
        CHECK(ReadMeterOptions(json::parse(shown)).shown == 60);
    for (const int choice : MeterShownChoices) CHECK(ReadMeterOptions(json{{"frames_shown", choice}}).shown == choice);
    for (int bits = 0; bits < 4; ++bits) {
        MeterOptions options; options.style = (bits & 1) ? MeterStyle::Flat : MeterStyle::Angled; options.recovery = (bits & 2) != 0; options.shown = bits == 3 ? 120 : 90;
        const auto read = ReadMeterOptions(json::parse(MeterOptionsJson(options).dump()));
        CHECK(read.style == options.style && read.recovery == options.recovery && read.shown == options.shown);
    }
    // The meter keeps 20 seconds unless one of the offered lengths is saved.
    for (const char* history : {"{}", R"({"history_frames":500})", R"({"history_frames":"600"})", R"({"history_frames":-240})"})
        CHECK(ReadMeterOptions(json::parse(history)).history == 1200);
    for (const int choice : MeterHistoryChoices) {
        MeterOptions saved; saved.history = choice;
        CHECK(ReadMeterOptions(json::parse(MeterOptionsJson(saved).dump())).history == choice);
    }
    // The meter sits above the super meters at the standard bar height unless an offered place or height is saved.
    CHECK(ReadMeterOptions(json::parse(R"({"position":50,"bar_height":"22"})")).position == 82 && ReadMeterOptions(json::parse(R"({"bar_height":17})")).barHeight == 16);
    for (const int choice : MeterPositions) { MeterOptions saved; saved.position = choice; CHECK(ReadMeterOptions(json::parse(MeterOptionsJson(saved).dump())).position == choice); }
    for (const int choice : ClassicBarHeights) { MeterOptions saved; saved.barHeight = choice; CHECK(ReadMeterOptions(json::parse(MeterOptionsJson(saved).dump())).barHeight == choice); }
    // The bars turn pages unless "smooth" is saved.
    CHECK(!ReadMeterOptions(json::object()).smooth && !ReadMeterOptions(json::parse(R"({"scroll":true})")).smooth);
    { MeterOptions sliding; sliding.smooth = true; CHECK(ReadMeterOptions(json::parse(MeterOptionsJson(sliding).dump())).smooth); }
    // The meter starts over after a pause unless "continue" is saved.
    CHECK(!ReadMeterOptions(json::object()).continuous && !ReadMeterOptions(json::parse(R"({"after_pause":true})")).continuous);
    { MeterOptions going; going.continuous = true; CHECK(ReadMeterOptions(json::parse(MeterOptionsJson(going).dump())).continuous); }
    // The classic style is its own choice: only "classic" picks it, never with
    // flat, and its parts show unless saved as a literal false, each apart.
    CHECK(ReadMeterOptions(json::parse(R"({"style":"classic"})")).style == MeterStyle::Classic);
    CHECK(ReadMeterOptions(json::parse(R"({"style":"Classic"})")).style == MeterStyle::Angled);
    { MeterOptions classic; classic.style = MeterStyle::Classic; CHECK(ReadMeterOptions(json::parse(MeterOptionsJson(classic).dump())).style == MeterStyle::Classic); }
    for (const auto& part : ClassicParts) {
        CHECK(ReadMeterOptions(json::object()).*part.shown);
        MeterOptions off; off.*part.shown = false;
        const auto read = ReadMeterOptions(json::parse(MeterOptionsJson(off).dump()));
        for (const auto& other : ClassicParts) CHECK(read.*other.shown == (other.key != part.key));
    }
    // Every part of the HUD shows unless it is saved as a literal false, and
    // a round trip keeps each one apart from the others.
    for (const auto& part : HudParts) {
        for (const json& kept : {json(), json(true), json(0), json("false")}) CHECK(ReadMeterOptions(json{{part.key, kept}}).*part.shown);
        MeterOptions off; off.*part.shown = false;
        const auto read = ReadMeterOptions(json::parse(MeterOptionsJson(off).dump()));
        for (const auto& other : HudParts) CHECK(read.*other.shown == (&other != &part));
    }
    // The Data panel is off, on each fighter's side, 80% solid and with every
    // part unless saved otherwise; a round trip keeps each choice and each part apart.
    {
        const auto plain = ReadMeterOptions(json::parse(R"({"data":"true","data_fighters":"P1","data_opacity":70})"));
        CHECK(!plain.data && plain.dataFighters == DataFighter::Both && plain.dataOpacity == 80);
        for (int fighters = 0; fighters < DataFighters; ++fighters) for (const int opacity : DataOpacities) {
            MeterOptions saved; saved.data = true; saved.dataFighters = static_cast<DataFighter>(fighters); saved.dataOpacity = opacity;
            const auto read = ReadMeterOptions(json::parse(MeterOptionsJson(saved).dump()));
            CHECK(read.data && read.dataFighters == saved.dataFighters && read.dataOpacity == opacity);
        }
        for (const auto& part : DataParts) {
            CHECK(ReadMeterOptions(json::object()).*part.shown);
            MeterOptions off; off.*part.shown = false;
            const auto read = ReadMeterOptions(json::parse(MeterOptionsJson(off).dump()));
            for (const auto& other : DataParts) CHECK(read.*other.shown == (&other != &part));
        }
        // Hakan's oil is left alone unless it is saved as a literal true.
        MeterOptions oil; oil.oilFull = true;
        CHECK(!ReadMeterOptions(json::object()).oilFull && !ReadMeterOptions(json{{"oil_full", "yes"}}).oilFull &&
            ReadMeterOptions(json::parse(MeterOptionsJson(oil).dump())).oilFull);
        // The Ultra music swap stays the game's unless it is saved as a literal false.
        MeterOptions quiet; quiet.ultraMusic = false;
        CHECK(ReadMeterOptions(json::object()).ultraMusic && ReadMeterOptions(json{{"ultra_music", "no"}}).ultraMusic &&
            !ReadMeterOptions(json::parse(MeterOptionsJson(quiet).dump())).ultraMusic);
    }
    // No input display unless one is saved by name, and a round trip keeps each.
    for (const json& inputs : {json(), json("Stick"), json(1), json(true)}) CHECK(ReadMeterOptions(json{{"hud_inputs", inputs}}).inputs == InputDisplay::Off);
    for (const auto inputs : {InputDisplay::Off, InputDisplay::Stick, InputDisplay::Arrows, InputDisplay::Both}) {
        MeterOptions saved; saved.inputs = inputs;
        CHECK(ReadMeterOptions(json::parse(MeterOptionsJson(saved).dump())).inputs == inputs);
    }
    // No hitboxes unless saved as a literal true, and a round trip keeps them on.
    for (const json& boxes : {json(), json(1), json("true")}) CHECK(!ReadMeterOptions(json{{"hitboxes", boxes}}).hitboxes);
    MeterOptions boxed; boxed.hitboxes = true;
    CHECK(ReadMeterOptions(json::parse(MeterOptionsJson(boxed).dump())).hitboxes);
    // Its parts are on unless saved off, and stay off.
    CHECK(boxed.hurtBoxes && boxed.throwBoxes && boxed.skeleton);
    boxed.skeleton = false;
    const MeterOptions read = ReadMeterOptions(json::parse(MeterOptionsJson(boxed).dump()));
    CHECK(!read.skeleton && read.hurtBoxes && read.throwBoxes);
    // The HUD is standard size unless small (0) or large (2) is saved, and keeps its size through a round trip.
    for (const json& size : {json(), json(3), json(-1), json(1.5), json("2"), json(true)}) CHECK(ReadMeterOptions(json{{"hud_size", size}}).size == 1);
    for (int size = 0; size < HudSizes; ++size) {
        MeterOptions options; options.size = size;
        CHECK(ReadMeterOptions(json::parse(MeterOptionsJson(options).dump())).size == size);
    }
    // The three reversals in training.json's reply object.
    {
        const auto same = [](const ReplyPlans& a, const ReplyPlans& b) {
            if (a.blocks != b.blocks || a.order != b.order) return false;
            for (int i = 0; i < ReversalCount; ++i)
            {
                const ReversalPlan& x = a.by[i], & y = b.by[i];
                if (x.on != y.on || x.chance != y.chance || x.timing != y.timing || x.varyStance != y.varyStance || x.choices.size() != y.choices.size() || x.source != y.source)
                    return false;
            }
            return true;
        };
        const auto reread = [](const ReplyPlans& plans) { return ReadReplyPlans(json::parse(ReplyPlansJson(plans).dump())); };
        // An old file's single plan migrates, and goes through a write and a
        // read unchanged; the old single plan's fields are no longer written.
        for (int when = 0; when < ReplyTriggers; ++when) {
            const json old{{"when", when}, {"blocks", 3}, {"chance", 75}, {"timing", -4}, {"vary_stance", true}, {"order", 1}};
            DummyPlan plan; plan.when = when; plan.blocks = 3; plan.chance = 75; plan.timing = -4; plan.varyStance = true; plan.order = Order::InOrder;
            const ReplyPlans plans = ReadReplyPlans(old);
            CHECK(same(plans, MigratePlan(plan)));
            CHECK(same(reread(plans), plans));
            const json written = ReplyPlansJson(plans);
            CHECK(written["order"] == 1);
            for (const char* legacy : {"when", "blocks", "chance", "timing", "vary_stance"}) CHECK(!written.contains(legacy));
            CHECK(written["wake"].is_object() && written["block"].is_object() && written["hit"].is_object());
        }
        // A newer file: each reversal read on its own, the old fields ignored.
        const ReplyPlans split = ReadReplyPlans(json::parse(R"({"when":1,"chance":25,"order":1,
            "wake":{"on":true,"with":3,"chance":50,"timing":-5,"vary_stance":true},"block":{"on":true,"blocks":4},"hit":{"on":false,"chance":75}})"));
        CHECK(split[Reversal::WakeUp].on && split.by[0].source == 3 && split[Reversal::WakeUp].chance == 50 && split[Reversal::WakeUp].timing == -5 && split[Reversal::WakeUp].varyStance);
        CHECK(split[Reversal::OnBlock].on && split.blocks == 4 && split[Reversal::OnBlock].chance == 100 && split.by[1].source == AnySlotSource);
        CHECK(!split[Reversal::OnHit].on && split[Reversal::OnHit].chance == 75 && split.order == Order::InOrder);
        CHECK(same(reread(split), split) && ValidReplyPlans(split));
        // Wrong types, out of range, strings for numbers and huge numbers fall to defaults.
        const ReplyPlans wrong = ReadReplyPlans(json::parse(R"({"wake":{"on":1,"with":9,"chance":"50","timing":61,"vary_stance":"yes"},
            "block":{"on":true,"blocks":18446744073709551615,"chance":-9223372036854775808,"timing":1.5},"hit":"on"})"));
        CHECK(!wrong[Reversal::WakeUp].on && wrong.by[0].source == AnySlotSource && wrong[Reversal::WakeUp].chance == 100 &&
            wrong[Reversal::WakeUp].timing == 0 && !wrong[Reversal::WakeUp].varyStance);
        CHECK(wrong[Reversal::OnBlock].on && wrong.blocks == 1 && wrong[Reversal::OnBlock].chance == 100 && wrong[Reversal::OnBlock].timing == 0);
        CHECK(!wrong[Reversal::OnHit].on && ValidReplyPlans(wrong));
        CHECK(ReadReplyPlans(json::parse(R"({"when":18446744073709551615,"blocks":-1,"chance":101})")).blocks == 1);
        CHECK(ReadReplyPlans(json::parse(R"({"when":5})")).blocks == 2);
        for (const json& bad : {json(), json(5), json("reply"), json::array(), json::object()}) CHECK(same(ReadReplyPlans(bad), ReplyPlans{}));
        // A file with only the slots keeps them, the reversals off.
        const json slotsOnly = json::parse(R"({"slots":[{"moves":"5LP","on":true,"weight":3},{"moves":"","on":true},"bad",{"moves":"2MK","weight":99},{"moves":"5HP","on":"yes","weight":-4}]})");
        const ReplySlots slots = ReadReplySlots(slotsOnly);
        CHECK(slots[0].moves == "5LP" && slots[0].on && slots[0].weight == 3);
        CHECK(!slots[1].on && slots[2].moves.empty() && slots[3].moves == "2MK" && !slots[3].on && slots[3].weight == MaxReplyWeight);
        CHECK(!slots[4].on && slots[4].weight == 1);
        for (const auto& reversal : ReadReplyPlans(slotsOnly).by) CHECK(!reversal.on);
        CHECK(ReplySlotsJson(slots).size() == static_cast<std::size_t>(SlotCount) && ReadReplySlots(json{{"slots", ReplySlotsJson(slots)}})[3].moves == "2MK");
        CHECK(ReadReplySlots(json{{"moves", "focus"}})[0].on && ReadReplySlots(json{{"moves", "focus"}})[0].moves == MigrateReplyMoves("focus"));
        CHECK(ReadReplySlots(json(5))[0].moves.empty());
        // A field of another type reads as missing and never throws: moves not a string, on not a bool, slots not a list, the old moves not a string.
        const ReplySlots oddFields = ReadReplySlots(json::parse(R"({"slots":[{"moves":5,"on":true},{"moves":"5LP","on":1},{"moves":["5LP"],"on":"true"},{"moves":null,"on":null}]})"));
        for (int i = 0; i < 4; ++i) CHECK(oddFields[i].moves.empty() == (i != 1) && !oddFields[i].on);
        for (const json& bad : {json::parse(R"({"slots":5,"moves":"focus"})"), json::parse(R"({"slots":"x"})"), json::parse(R"({"slots":null})")})
            CHECK(ReadReplySlots(bad)[1].moves.empty() && !ReadReplySlots(bad)[1].on);
        CHECK(ReadReplySlots(json::parse(R"({"slots":5,"moves":"focus"})"))[0].moves.empty() == false);
        CHECK(ReadReplySlots(json::parse(R"({"moves":5})"))[0].moves.empty() && ReadReplySlots(json::parse(R"({"moves":["focus"]})"))[0].moves.empty());
        // A weight of another type, a float or a number too big for an int is not read (the default 1); a negative one is held to 1.
        const ReplySlots oddWeights = ReadReplySlots(json::parse(R"({"slots":[{"moves":"5LP","weight":"3"},{"moves":"5LP","weight":2.5},{"moves":"5LP","weight":true},
            {"moves":"5LP","weight":-9223372036854775808},{"moves":"5LP","weight":7}]})"));
        for (int i = 0; i < 4; ++i) CHECK(oddWeights[i].weight == 1);
        CHECK(oddWeights[4].weight == 7);
        // Each reversal's choices from the slots: any slot takes those on,
        // one slot that one alone, recordings none, off none.
        ReplySlots typed; typed[0] = {"5LP", true, 2}; typed[1] = {"2MK", false, 1}; typed[2] = {"", false, 1};
        ReplyPlans settings; for (auto& reversal : settings.by) reversal.on = true;
        settings.by[1].source = 1; settings.by[2].source = RecordingsSource;
        ReplyPlans built; std::string error;
        CHECK(BuildReplyPlans(typed, settings, built, error) && ValidReplyPlans(built));
        CHECK(built.by[0].choices.size() == 1 && built.by[0].choices[0].weight == 2);
        CHECK(built.by[1].choices.size() == 1 && built.by[1].choices[0].weight == 1 && built.by[2].choices.empty());
        settings.by[1].source = 2;
        CHECK(BuildReplyPlans(typed, settings, built, error) && built.by[1].choices.empty());
        // Text that cannot be read stops a reversal that uses it, not one that is off.
        typed[0].moves = "2MK > nonsense";
        CHECK(!BuildReplyPlans(typed, settings, built, error) && !error.empty() && built.by[1].choices.empty());
        ReplyPlans off; ReplyPlans none;
        CHECK(BuildReplyPlans(typed, off, none, error) && none.by[0].choices.empty());
    }
    // How a recording starts: after standby with no countdown unless saved,
    // a countdown only of a choice, and a round trip keeps both.
    {
        for (const json& bad : {json(), json(5), json::parse(R"({"start":1.0,"countdown":3.5})"), json::parse(R"({"start":null,"countdown":[3]})"),
                 json::parse(R"({"start":2,"countdown":2})"), json::parse(R"({"start":true,"countdown":"3"})"),
                 json::parse(R"({"start":18446744073709551615,"countdown":-1})")}) {
            const RecordingStart start = ReadRecordingStart(bad);
            CHECK(!start.onFirstInput && start.countdown == 0);
        }
        for (const bool first : {false, true})
            for (const int seconds : CountdownChoices) {
                RecordingStart start; start.onFirstInput = first; start.countdown = seconds;
                const RecordingStart read = ReadRecordingStart(json::parse(RecordingStartJson(start).dump()));
                CHECK(read.onFirstInput == first && read.countdown == seconds && ValidRecordingStart(read));
            }
    }
    // The Takeover countdown: a whole number of the offered seconds, else the default.
    {
        const auto read = [](const char* text) { return ReadTakeoverCountdown(json::parse(text)); };
        CHECK(read(R"({"replay":{"takeover_countdown":0}})") == 0 && read(R"({"replay":{"takeover_countdown":5}})") == 5);
        const int fallback = sf4e::takeover::kCountInDefault;
        for (const char* bad : {R"({"replay":{"takeover_countdown":2}})", R"({"replay":{"takeover_countdown":61}})", R"({"replay":{"takeover_countdown":-1}})",
                 R"({"replay":{"takeover_countdown":3.0}})", R"({"replay":{"takeover_countdown":"3"}})", R"({"replay":{"takeover_countdown":true}})",
                 R"({"replay":{"takeover_countdown":18446744073709551615}})", R"({"replay":{"takeover_countdown":-9223372036854775808}})",
                 R"({"replay":5})", R"({"replay":{}})", R"({})", "5", "[]"})
            CHECK(read(bad) == fallback);
    }
    // Shortcut Settings: everything On unless a boolean says Off; the old pad_back
    // false is both pad shortcuts Off; a round trip keeps each flag.
    {
        for (const json& bad : {json(), json(5), json::parse(R"({"menu_tap":"no","hud":0,"record":null})")}) {
            const sf4e::input::ShortcutFlags flags = ReadShortcutFlags(bad, json());
            CHECK(flags == sf4e::input::ShortcutFlags{});
        }
        // Wrong-typed members, and a shortcuts that is not an object, leave every flag On.
        for (const json& bad : {json::parse(R"({"pad_back":1,"game_menu":"false","corner_dummy":[],"corner_you":{},"play":2.5})"), json::array({false})})
            CHECK(ReadShortcutFlags(bad, json::parse(R"({"pad_back":"no"})")) == sf4e::input::ShortcutFlags{});
        const sf4e::input::ShortcutFlags old = ReadShortcutFlags(json(), json::parse(R"({"pad_back":false})"));
        CHECK(!old.padBack && old.menuTap && old.gameMenu);
        // The new place wins over the old one.
        CHECK(ReadShortcutFlags(json::parse(R"({"pad_back":true})"), json::parse(R"({"pad_back":false})")).padBack);
        for (int bits = 0; bits < 256; ++bits) {
            sf4e::input::ShortcutFlags flags = sf4e::input::ShortcutFlags::FromBits(static_cast<std::uint32_t>(bits));
            CHECK(flags.Bits() == static_cast<std::uint32_t>(bits));
            const sf4e::input::ShortcutFlags read = ReadShortcutFlags(ShortcutFlagsJson(flags), json());
            CHECK(read == flags);
        }
    }
    return 0;
}

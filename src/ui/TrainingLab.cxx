#include "TrainingLab.hxx"
#include "TrainingRows.hxx"
#include "TrainingRemote.hxx"
#include "MenuGlyphs.hxx"
#include "../training/ComboStore.hxx"
#include "Theme.hxx"
#include "../common/Localization.hxx"
#include "../netplay/JsonFileStore.hxx"
#include "../training/RecordingFile.hxx"
#include "../training/MoveInputs.hxx"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

// The lab behind the Training menu: training.json, the position keys and the
// pad's Training events, the recording library and the presses that record,
// play and go back to the room. The menu itself is TrainingPanel.cxx.
namespace sf4e { namespace ui {
namespace training_lab {
using namespace training;
namespace {
Lab lab;
// lab.padBack for the game thread (TrainingPadBackOn), set only through SetPadBack.
std::atomic<bool> padBackOn{true};
std::atomic<std::uint32_t> flagBits{input::ShortcutFlags{}.Bits()};
std::uint64_t nextRequest=1;
constexpr const wchar_t* PracticeFile=L"training.json";
}
Lab& State() { return lab; }
void SetShortcutFlags(const input::ShortcutFlags& flags) {
    lab.flags=flags; lab.padBack=flags.padReset||flags.padSave; padBackOn=lab.padBack; flagBits=flags.Bits();
}
// The older single switch: both pad shortcuts together.
void SetPadBack(bool on) { auto flags=lab.flags; flags.padReset=flags.padSave=on; SetShortcutFlags(flags); }
std::uint64_t NextRequest() { return nextRequest++; }
void Notice(std::string text,bool failed) { lab.notice=std::move(text); lab.failed=failed; lab.noticeAt=lab.clock.Update(ImGui::GetTime()); }
void Save() {
    if(lab.directory.empty()) return;
    std::string error;
    nlohmann::json reply=ReplyPlansJson(lab.plans); reply["slots"]=ReplySlotsJson(lab.slots);
    const nlohmann::json practice{{"reply",std::move(reply)},{"keys",{{"reset_position",lab.keys[ResetKey]},{"save_position",lab.keys[SaveKey]},{"pad_back",lab.padBack},{"pad_reset",lab.flags.padReset},{"pad_save",lab.flags.padSave}}},
        {"shortcuts",ShortcutFlagsJson(lab.flags)},
        {"meter",MeterOptionsJson(lab.meter)},{"recording",RecordingStartJson(lab.recording)},
        {"combo_check",{{"fighters",lab.check.fighters},{"standing",lab.check.standing},{"crouching",lab.check.crouching},
            {"fast",lab.check.fast}}},{"panel",{{"tab",lab.tab}}}};
    if(!netplay::json_file::Publish(lab.directory,PracticeFile,practice,error)) Notice(loc::T("training.save_failed"),true);
}
// The three reversals into the game, their typed replies made into input for either facing.
bool SendPlan(const training::View& view,const TrainingSubmit& submit) {
    Command command; command.action=Action::DummyPlans; command.generation=view.generation;
    std::string error;
    // Off needs no moves, even when the saved text cannot be read.
    if(!BuildReplyPlans(lab.slots,lab.plans,command.plans,error)) { Notice(loc::Tf("training.invalid",error),true); return false; }
    const bool sent=submit&&submit(command);
    if(!sent) Notice(loc::T("training.command_rejected"),true);
    return sent;
}
// The dummy's reply and the hotkeys; anything unreadable keeps its default.
// Not until the directory is known, so a lookup before it is set (the match
// meter, a test) does not stop the file being read once it is.
void Load() {
    if(lab.loaded||lab.directory.empty()) return;
    lab.loaded=true;
    std::string bytes,error; bool missing=false;
    nlohmann::json practice;
    if(!netplay::json_file::ReadBytes(lab.directory/PracticeFile,bytes,missing,error)||missing||!netplay::json_file::Parse(bytes,practice,error)||!practice.is_object()) return;
    // An older file's "slot" is left unread: a recorded reply plays the slots that are on.
    const auto reply=practice.value("reply",nlohmann::json::object());
    lab.plans=ReadReplyPlans(reply); lab.slots=ReadReplySlots(reply);
    // An older file lists six keys in a row; these two were its second and its last.
    const auto keys=practice.value("keys",nlohmann::json::object());
    lab.keys=ReadPositionKeys(keys);
    SetShortcutFlags(ReadShortcutFlags(practice.value("shortcuts",nlohmann::json::object()),keys));
    lab.meter=ReadMeterOptions(practice.value("meter",nlohmann::json::object()));
    lab.recording=ReadRecordingStart(practice.value("recording",nlohmann::json::object()));
    // A tab it does not know (an older file has none) leaves Basic Settings.
    const auto panel=practice.value("panel",nlohmann::json::object());
    if(panel.is_object()&&panel.contains("tab")&&panel["tab"].is_string()&&training_rows::IsTab(panel["tab"].get<std::string>())) lab.tab=panel["tab"].get<std::string>();
    // Combo check: fighters it does not know are dropped, in the roster's order.
    const auto check=practice.value("combo_check",nlohmann::json());
    if(check.is_object()) {
        const auto fighters=check.value("fighters",nlohmann::json());
        if(fighters.is_array()) {
            lab.check.fighters.clear();
            for(const int id:selection::RosterDisplayOrder)
                if(std::find(fighters.begin(),fighters.end(),nlohmann::json(id))!=fighters.end()) lab.check.fighters.push_back(id);
        }
        lab.check.standing=check.value("standing",nlohmann::json(true))!=false;
        lab.check.crouching=check.value("crouching",nlohmann::json(true))!=false;
        if(!lab.check.standing&&!lab.check.crouching) lab.check.standing=lab.check.crouching=true;
        lab.check.fast=check.value("fast",nlohmann::json(false))==true;
    }
}
// A queued save or reset can still be refused by the game, or fail there, so
// its notice waits for the result. The latest attempt owns the notice, so an
// older request's result arriving later is not shown over it.
void SendPosition(const training::View& view,const TrainingSubmit& submit,Command command) {
    lab.position=0;
    command.generation=view.generation; command.requestId=NextRequest();
    // Whether a reset has a saved position to go to is the session's to say
    // when it reaches it (Session::Apply), after any save queued before it.
    if(!submit||!submit(command)) { Notice(loc::T("training.command_rejected"),true); return; }
    lab.position=command.requestId; lab.positionGeneration=view.generation; lab.positionSave=command.action==Action::Save;
    lab.notice.clear();
}
Command PositionCommand(Action action) { Command command; command.action=action; return command; }
void SavePosition(const training::View& view,const TrainingSubmit& submit) { SendPosition(view,submit,PositionCommand(Action::Save)); }
void ResetPosition(const training::View& view,const TrainingSubmit& submit) { SendPosition(view,submit,PositionCommand(Action::Restore)); }
void TakePositionResult(const training::View& view) {
    bool accepted=false;
    if(lab.position&&view.generation!=lab.positionGeneration) lab.position=0;
    if(!lab.position||!view.acks.Find(lab.position,accepted)) return;
    lab.position=0;
    Notice(loc::T(!accepted?"training.command_rejected":lab.positionSave?"training.position.saved":"training.position.reset_done"),!accepted);
}
// The recording library: slots saved by name beside training.json.
namespace {
std::vector<std::string> recordings; std::size_t recordingChoice=0;
std::string savePending; std::uint64_t exportSeen=0;
}
const std::vector<std::string>& Recordings() { return recordings; }
std::size_t RecordingChoice() { return recordingChoice; }
std::filesystem::path RecordingFolder() { return lab.directory/"recordings"; }
void ListRecordings() {
    recordings.clear(); std::error_code ignored;
    if(lab.directory.empty()) return;
    for(const auto& entry:std::filesystem::directory_iterator(RecordingFolder(),ignored))
        if(entry.path().extension()==".json") recordings.push_back(entry.path().stem().string());
    std::sort(recordings.begin(),recordings.end());
    if(recordingChoice>=recordings.size()) recordingChoice=0;
}
// The runtime handed over the slot asked for: write it under the name typed.
void TakeExport(const training::View& v) {
    if(savePending.empty()||v.exportId==exportSeen) return;
    exportSeen=v.exportId; const auto name=savePending; savePending.clear();
    std::error_code ignored; std::filesystem::create_directories(RecordingFolder(),ignored);
    std::string error;
    if(!netplay::json_file::Publish(RecordingFolder(),std::filesystem::path(name+".json").wstring(),nlohmann::json::parse(training::ExportRecording(v.exported),nullptr,false),error,training::RecordingFileBytes))
        Notice(loc::T("training.save_failed"),true);
    else ListRecordings();
}
// Save as, choose, load: the slot goes to a file by name, a file into the selected slot.
bool HandleRecordingLibrary(const MenuAction& a,const training::View& v,const TrainingSubmit& submit) {
    if(a.kind==MenuAction::TextAccepted&&a.id=="rec.save") {
        const auto name=combo::Clean(a.text);
        if(name.empty()||name.find_first_of("\\/:*?\"<>|")!=std::string::npos) { Notice(loc::Tf("training.invalid",name),true); return true; }
        Command command; command.action=Action::ExportSlot; command.generation=v.generation;
        if(submit&&submit(command)) { savePending=name; Notice(loc::Tf("training.recording_saved",name)); }
        else Notice(loc::T("training.command_rejected"),true);
        return true;
    }
    if(a.id!="rec.load") return false;
    if(a.kind==MenuAction::Adjust&&!recordings.empty()) { recordingChoice=(recordingChoice+recordings.size()+(a.delta>0?1:recordings.size()-1))%recordings.size(); return true; }
    if(a.kind!=MenuAction::Activate||recordings.empty()) return true;
    const auto name=recordings[(std::min)(recordingChoice,recordings.size()-1)];
    std::string bytes,error; bool missing=false; std::vector<training::Input> frames;
    if(!netplay::json_file::ReadBytes(RecordingFolder()/(name+".json"),bytes,missing,error,training::RecordingFileBytes)||missing||!training::ImportRecording(bytes,frames,error)) {
        Notice(loc::Tf("training.invalid",error),true); return true;
    }
    Command load; load.action=Action::Load; load.generation=v.generation; load.side=1; load.frames=frames;
    if(submit&&submit(load)) Notice(loc::Tf("training.recording_loaded",name,v.selected+1));
    else Notice(loc::T("training.command_rejected"),true);
    return true;
}
std::string FighterName(int fighter){const auto* f=selection::FindFighter(fighter);return f?f->name:std::to_string(fighter);}
}
using namespace training_lab;
using training::Command;using training::Action;
void SetUltraMusicAvailable(bool available) { lab.ultraMusicAvailable=available; }
// Read at once, so the game thread's View on the pad (TrainingPadBackOn) is the file's before any pad update needs it.
void SetTrainingDirectory(std::wstring directory) { if(!lab.directory.empty()) return; lab.directory=std::move(directory); Load(); }
void ApplyTrainingPadEvent(const training::View& view,const TrainingSubmit& submit,input::TrainingControls& controls,const input::TrainingPadEvent& pad,bool called) {
    if(!view.available||pad.generation!=view.generation) return;
    using Kind=input::TrainingPadEvent::Kind;
    Load();
    switch(pad.kind) {
    case Kind::Save: {
        Command place; place.action=Action::Place; place.generation=pad.generation; place.place[0]=pad.place[0]; place.place[1]=pad.place[1];
        if(submit) submit(place);
        SavePosition(view,submit);
        break;
    }
    case Kind::Reset: ResetPosition(view,submit); break;
    // Told as a reset is: the player (Player 1) or the dummy with its back to the wall.
    case Kind::Corner: {
        Command corner=PositionCommand(Action::Corner); corner.wall=pad.wall; corner.cornered=pad.backToWall?0:1;
        SendPosition(view,submit,corner);
        break;
    }
    // Decided as each is applied, as the keys are: a press from before the controls opened or a call came does nothing.
    case Kind::Record: if(TrainingPressesAct(controls,called)) TrainingRecordPress(view,submit,{pad.epoch,true}); break;
    case Kind::Play: if(TrainingPressesAct(controls,called)) TrainingPlayPress(view,submit); break;
    }
}
void TrainingHotkeys(const training::View& view,const TrainingSubmit& submit,bool backToRoom) {
    // Called every frame training is available, so a key's save is told even with the controls closed.
    TakePositionResult(view);
    if(!view.available||ImGui::GetIO().WantTextInput||ImGui::GetIO().KeyAlt) return;
    Load();
    // The plan is the player's, so every battle gets it again.
    static std::uint64_t sent=0;
    if(sent!=view.generation&&SendPlan(view,submit)) sent=view.generation;
    SendTrainingRecordingStart(view,submit);
    const auto pressed=[](int which) { return lab.keys[which]>=0&&ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_F1+lab.keys[which]),false); };
    if(pressed(ResetKey)) ResetPosition(view,submit);
    if(pressed(SaveKey)) SavePosition(view,submit);
    // As F10 opens Ember's screen everywhere else, and in a room that screen is the room.
    if(backToRoom&&ImGui::IsKeyPressed(ImGuiKey_F10,false)) TrainingBackToRoomPress(view,submit);
}
TrainingLabParts TrainingLab() { Load(); return {lab.meter,lab.plans,lab.check,lab.recording,lab.slots,lab.directory}; }
// The session keeps it from battle to battle, so it goes only when it changed.
void SendTrainingRecordingStart(const training::View& view,const TrainingSubmit& submit) {
    if(lab.recording.onFirstInput==lab.recordingSent.onFirstInput&&lab.recording.countdown==lab.recordingSent.countdown) return;
    training::Command command; command.action=training::Action::RecordingStart; command.generation=view.generation; command.start=lab.recording;
    if(submit&&submit(command)) lab.recordingSent=lab.recording;
}
void SaveTrainingLab() { Save(); }
bool SendTrainingPlan(const training::View& view,const TrainingSubmit& submit) { return SendPlan(view,submit); }
training::MeterOptions TrainingMeterOptions() { Load(); return lab.meter; }
void SetTrainingMeterOptions(const training::MeterOptions& options) { lab.meter=options; }
void SetTrainingPositionKeys(int reset,int save) { Load(); lab.keys={{reset,save}}; }
std::string TrainingKeyName(int fromF1) { return "F"+std::to_string(fromF1+1); }
gamepads::PositionNames TrainingPadNames() {
    return gamepads::ButtonPositionNames(MenuPromptDevice()==input::PadDirectInput?input::PadDirectInput:input::PadXInput,MenuPromptBrand());
}
bool TrainingPadBackOn() { return padBackOn; }
input::ShortcutFlags TrainingShortcuts() { return input::ShortcutFlags::FromBits(flagBits); }
namespace { input::TrainingButtons padButtons; }
void SetTrainingPadButtons(const input::TrainingButtons& buttons) { padButtons=buttons; }
const input::TrainingButtons& TrainingPadButtons() { return padButtons; }
std::string TrainingPadChord() { const auto names=TrainingPadNames(); return std::string(names.view)+" + "+names.start; }
void DrawTrainingBoxes(const training::View& view) {
    Load();
    if(!lab.meter.hitboxes||!view.boxes.valid) return;
    // Green where a fighter can be hit, yellow where it can be thrown, red
    // where an attack hits and blue where it throws; the skeleton in white.
    static const ImU32 line[]={IM_COL32(60,220,90,230),IM_COL32(240,220,60,230),IM_COL32(255,60,60,230),IM_COL32(70,140,255,230)};
    static const ImU32 fill[]={IM_COL32(60,220,90,90),IM_COL32(240,220,60,70),IM_COL32(255,60,60,110),IM_COL32(70,140,255,110)};
    const auto* vp=ImGui::GetMainViewport();
    auto* draw=ImGui::GetBackgroundDrawList();
    const auto project=[&](float x,float y,ImVec2& at){
        const bool seen=training::Project(view.boxes.view,view.boxes.projection,x,y,vp->Size.x,vp->Size.y,at.x,at.y);
        at.x+=vp->Pos.x; at.y+=vp->Pos.y;
        return seen;
    };
    for(const auto& box:view.boxes.boxes) {
        if((box.kind==training::BoxKind::Hurt&&!lab.meter.hurtBoxes)||(box.kind==training::BoxKind::Throwable&&!lab.meter.throwBoxes)) continue;
        ImVec2 at[4];
        bool seen=true;
        for(int corner=0;corner<4&&seen;++corner) seen=project(box.x[corner],box.y[corner],at[corner]);
        if(!seen) continue;
        const int kind=static_cast<int>(box.kind);
        draw->AddQuadFilled(at[0],at[1],at[2],at[3],fill[kind]);
        draw->AddQuad(at[0],at[1],at[2],at[3],line[kind],2);
    }
    if(lab.meter.skeleton) for(const auto& bone:view.boxes.bones) {
        ImVec2 from,to;
        if(!project(bone.x[0],bone.y[0],from)||!project(bone.x[1],bone.y[1],to)) continue;
        draw->AddLine(from,to,IM_COL32(255,255,255,220),2);
        draw->AddCircleFilled(from,3,IM_COL32(255,255,255,220));
        draw->AddCircleFilled(to,3,IM_COL32(255,255,255,220));
    }
}
bool TrainingHotkeyBound(int fromF1) { return fromF1>=0&&(lab.keys[ResetKey]==fromF1||lab.keys[SaveKey]==fromF1); }
std::vector<TrainingKeyHint> TrainingPositionKeys() {
    Load();
    std::vector<TrainingKeyHint> keys;
    const char* const names[]={"training.hint.reset","training.hint.save"};
    for(const int which:{ResetKey,SaveKey}) if(lab.keys[which]>=0) keys.push_back({TrainingKeyName(lab.keys[which]),names[which]});
    return keys;
}
std::string TrainingNotice(bool& failed) {
    failed=lab.failed;
    return lab.clock.Update(ImGui::GetTime())-lab.noticeAt<3?lab.notice:std::string();
}
// The last Record sent and the owner it was pressed under: an overwrite
// question the session asks for it opens under that owner, or not at all.
namespace { struct PendingRecord { std::uint64_t id=0; input::TrainingControls::Token token; } pendingRecord; }
void TrainingRecordPress(const training::View& view,const TrainingSubmit& submit,const input::TrainingControls::Token& token) {
 // The session decides as it runs: standby, then record, then stop, or from
 // rest on a recorded slot it asks about overwriting it (TakeOverwriteAsk).
 Command record; record.action=Action::Record; record.generation=view.generation; record.requestId=NextRequest();
 if(!submit||!submit(record)) { Notice(loc::T("training.command_rejected"),true); return; }
 pendingRecord={record.requestId,token};
}
bool TakeOverwriteAsk(const training::View& view,input::TrainingControls::Token& token) {
 if(!pendingRecord.id||view.overwriteAsk!=pendingRecord.id) return false;
 token=pendingRecord.token; pendingRecord={};
 return true;
}
void TrainingPlayPress(const training::View& view,const TrainingSubmit& submit) {
 Command command; command.action=Action::AdvancePlayback; command.generation=view.generation;
 if(!submit||!submit(command)) Notice(loc::T("training.command_rejected"),true);
}
void TrainingBackToRoomPress(const training::View& view,const TrainingSubmit& submit) {
 Command command; command.action=Action::LeaveToRoom; command.generation=view.generation;
 if(!submit||!submit(command)) Notice(loc::T("training.command_rejected"),true);
}
} }

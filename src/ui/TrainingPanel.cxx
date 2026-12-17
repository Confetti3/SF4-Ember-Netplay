#include <optional>
#include "TrainingPanel.hxx"
#include "MusicPanel.hxx"
#include "V2.hxx"
#include "Theme.hxx"
#include "GameMenu.hxx"
#include "HitboxOverlay.hxx"
#include "MenuRows.hxx"
#include "MenuGlyphs.hxx"
#include "RowId.hxx"
#include "../common/Localization.hxx"
#include "../netplay/JsonFileStore.hxx"
#include "../training/MoveInputs.hxx"
#include "../training/RecordingFile.hxx"
#include "../training/PracticeSettings.hxx"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

// The F6 training controls: dummy recording, input history, and the position
// and dummy tools with their two hotkeys. The frame meter and the HUD are in
// TrainingMeter.cxx. Which pages a game's lab has is its TrainingFeatures;
// the pages only one game fills are that game's (TrainingExtraPages: SF4's
// in TrainingPanelSf4.cxx).
namespace sf4e { namespace ui {
namespace {
using namespace training;
std::string Buttons(unsigned bits) {
    std::string text;
    const unsigned masks[] = {1, 2, 4, 8, 0x10, 0x20, 0x400, 0x40, 0x80, 0x800};
    const char* labels[] = {"U", "D", "L", "R", "LP", "MP", "HP", "LK", "MK", "HK"};
    for (int i = 0; i < 10; ++i) if (bits & masks[i]) {
        if (!text.empty()) text += " + "; text += labels[i];
    }
    return text.empty() ? loc::T("training.neutral") : text;
}
// What the lab keeps between battles. It owns no game state, so it works on
// the overlay thread alone.
struct Lab {
    std::filesystem::path directory;
    bool loaded=false, failed=false;
    // What the last command did, and when, so the HUD can let it fade. The
    // clock is read wherever the notice is (UiClock: a device reset restarts ImGui's).
    std::string notice; double noticeAt=0; UiClock clock;
    // What the dummy does by itself, and the keys that reset and save the
    // position as offsets from F1 (-1 unbound): the player's, kept in training.json.
    training::DummyPlan plan;
    // The reply's typed slots (TrainingFeatures::typedReplies).
    training::ReplySlots slots;
    // How the frame meter is drawn (the Frame data page's two options).
    training::MeterOptions meter;
    std::array<int,2> keys{{1,10}};
    // The pad's Back: a tap resets, a hold saves (TrainingPad.hxx). Off leaves
    // Back to the game, for a plink on a button that also sends Back.
    bool padBack=true;
    // The save or reset sent last, told only once the game says it was done.
    std::uint64_t position=0,positionGeneration=0; bool positionSave=false;
} lab;
// What the game's lab offers, and its own pages (SetTrainingExtraPages).
ember::TrainingFeatures features=ember::TrainingFeatures::All();
TrainingExtraPages* extraPages=nullptr;
// A page of the game's own, offered now.
bool ExtraPage(const std::string& screen) { return extraPages&&extraPages->Offers(screen); }
// Whether the lab's home list and tabs offer a page: the game's lab has it,
// and the Music tab where the overlay handed it the music player (`music`).
bool PageOffered(const std::string& id,bool music) {
    if(id=="history") return features.inputHistory;
    if(id=="tools") return features.position;
    if(id=="data") return features.data;
    if(id=="dummy") return features.dummySettings&&ExtraPage(id);
    if(id=="combo-check") return features.comboCheck&&ExtraPage(id);
    if(id=="remote") return features.remote&&ExtraPage(id);
    if(IsMusicScreen(id)) return music;
    return true;
}
// One sequence for every tracked command, so the panel's and the position
// keys' acknowledgements are never confused.
std::uint64_t nextRequest=1;
enum { ResetKey, SaveKey };
constexpr const wchar_t* PracticeFile=L"training.json";
void Notice(std::string text,bool failed=false) { lab.notice=std::move(text); lab.failed=failed; lab.noticeAt=lab.clock.Update(ImGui::GetTime()); }
nlohmann::json SlotsJson() {
    nlohmann::json list=nlohmann::json::array();
    for(const auto& slot:lab.slots) list.push_back({{"moves",slot.moves},{"on",slot.on},{"weight",slot.weight}});
    return list;
}
void SavePractice() {
    if(lab.directory.empty()) return;
    std::string error;
    const nlohmann::json practice{{"reply",{{"when",lab.plan.when},{"chance",lab.plan.chance},{"timing",lab.plan.timing},
        {"vary_stance",lab.plan.varyStance},{"order",static_cast<int>(lab.plan.order)},{"slots",SlotsJson()}}},{"keys",{{"reset_position",lab.keys[ResetKey]},{"save_position",lab.keys[SaveKey]},{"pad_back",lab.padBack}}},
        {"meter",MeterOptionsJson(lab.meter)}};
    nlohmann::json written=practice;
    if(extraPages) extraPages->Write(written);
    if(!netplay::json_file::Publish(lab.directory,PracticeFile,written,error)) Notice(loc::T("training.save_failed"),true);
}
// The plan into the game, its typed reply made into input for either facing.
bool SendPlan(const training::View& view,const TrainingSubmit& submit) {
    Command command; command.action=Action::DummyPlan; command.generation=view.generation; command.plan=lab.plan;
    std::string error;
    // Off needs no moves, even when the saved text cannot be read.
    if(!BuildSlotPlan(lab.plan.when==0?training::ReplySlots{}:lab.slots,lab.plan,command.plan,error)) { Notice(loc::Tf("training.invalid",error),true); return false; }
    const bool sent=submit&&submit(command);
    if(!sent) Notice(loc::T("training.command_rejected"),true);
    return sent;
}
// The dummy's reply and the hotkeys; anything unreadable keeps its default.
// Not until the directory is known, so a lookup before it is set (the match
// meter, a test) does not stop the file being read once it is.
void LoadPractice() {
    if(lab.loaded||lab.directory.empty()) return;
    lab.loaded=true;
    std::string bytes,error; bool missing=false;
    nlohmann::json practice;
    if(!netplay::json_file::ReadBytes(lab.directory/PracticeFile,bytes,missing,error)||missing||!netplay::json_file::Parse(bytes,practice,error)||!practice.is_object()) return;
    const auto reply=practice.value("reply",nlohmann::json::object());
    const auto number=[&](const char* name,int low,int high,int fallback) { const auto at=reply.find(name); return at!=reply.end()&&at->is_number_integer()&&*at>=low&&*at<=high?at->get<int>():fallback; };
    // An older file's "slot" is left unread: a recorded reply plays the slots that are on.
    if(reply.is_object()) {
        lab.plan.when=number("when",0,4,0); lab.plan.chance=number("chance",25,100,100);
        lab.plan.timing=number("timing",-MaxReplyTiming,MaxReplyTiming,0); lab.plan.varyStance=reply.value("vary_stance",nlohmann::json(false))==true;
        lab.plan.order=static_cast<training::Order>(number("order",0,1,0));
        const auto slots=reply.find("slots");
        if(slots!=reply.end()&&slots->is_array()) {
            for(std::size_t i=0;i<slots->size()&&i<lab.slots.size();++i) {
                const auto& one=(*slots)[i];
                if(!one.is_object()) continue;
                if(one.contains("moves")&&one["moves"].is_string()) lab.slots[i].moves=one["moves"].get<std::string>();
                lab.slots[i].on=one.value("on",false)&&!lab.slots[i].moves.empty();
                const auto weight=one.find("weight");
                if(weight!=one.end()&&weight->is_number_integer()) lab.slots[i].weight=(std::max)(1,(std::min)(training::MaxReplyWeight,weight->get<int>()));
            }
        }
        // An older file's one reply is the first slot.
        else if(reply.contains("moves")&&reply["moves"].is_string()&&!reply["moves"].get<std::string>().empty())
            lab.slots[0]={MigrateReplyMoves(reply["moves"].get<std::string>()),true,1};
    }
    // An older file lists six keys in a row; these two were its second and its last.
    const auto keys=practice.value("keys",nlohmann::json::object());
    lab.keys=ReadPositionKeys(keys);
    lab.padBack=!keys.is_object()||keys.value("pad_back",true);
    lab.meter=ReadMeterOptions(practice.value("meter",nlohmann::json::object()));
    if(extraPages) extraPages->Read(practice);
}
// A queued save or reset can still be refused by the game, or fail there, so
// its notice waits for the result. The latest attempt owns the notice, so an
// older request's result arriving later is not shown over it.
void SendPosition(const training::View& view,const TrainingSubmit& submit,Action action) {
    lab.position=0;
    Command command; command.action=action; command.generation=view.generation; command.requestId=nextRequest++;
    // Whether a reset has a saved position to go to is the session's to say
    // when it reaches it (Session::Apply), after any save queued before it.
    if(!submit||!submit(command)) { Notice(loc::T("training.command_rejected"),true); return; }
    lab.position=command.requestId; lab.positionGeneration=view.generation; lab.positionSave=action==Action::Save;
    lab.notice.clear();
}
void SavePosition(const training::View& view,const TrainingSubmit& submit) { SendPosition(view,submit,Action::Save); }
void ResetPosition(const training::View& view,const TrainingSubmit& submit) { SendPosition(view,submit,Action::Restore); }
void TakePositionResult(const training::View& view) {
    bool accepted=false;
    if(lab.position&&view.generation!=lab.positionGeneration) lab.position=0;
    if(!lab.position||!view.acks.Find(lab.position,accepted)) return;
    lab.position=0;
    Notice(loc::T(!accepted?"training.command_rejected":lab.positionSave?"training.position.saved":"training.position.reset_done"),!accepted);
}
// A hotkey's key as the hint and its row show it.
std::string KeyName(int which) { return lab.keys[which]<0?loc::T("common.off"):TrainingKeyName(lab.keys[which]); }
constexpr const char* ReplyNames[]={"common.off","training.reply.hit","training.reply.block","training.reply.rise","training.reply.any"};
// The reply's slot rows, each as "On, ]HP[ x3" so the screen reader says all of it.
std::string SlotValue(const training::ReplySlotSetting& slot) {
    if(slot.moves.empty()) return loc::T("training.slot.empty");
    std::string text=std::string(loc::T(slot.on?"common.on":"common.off"))+", "+slot.moves;
    if(slot.weight>1) text+=" x"+std::to_string(slot.weight);
    return text;
}
// A value row's values in the order Left and Right step through them, in
// the words the row shows (OfferSteps), so Select opens them all at once. The
// reply's pick list keeps Select for its moves' field.
void OfferTrainingValues(std::vector<MenuEntry>& rows) {
    const char* sizes[]={"size.small","size.standard","size.large"};
    for(auto& e:rows) {
        std::vector<std::string> labels;
        if(extraPages&&extraPages->Values(e,labels)) {}
        else if(e.id=="reply") for(const char* name:ReplyNames) labels.push_back(loc::T(name));
        else if(e.id=="reply-order") labels={loc::T("training.order.random"),loc::T("training.order.in_order")};
        else if(e.id=="reply-chance") for(int chance=25;chance<=100;chance+=25) labels.push_back(std::to_string(chance)+"%");
        else if(e.id=="reply-timing") for(int t=-MaxReplyTiming;t<=MaxReplyTiming;++t) labels.push_back((t>0?"+":"")+std::to_string(t)+" f");
        else if(e.id=="meter-style") labels={loc::T("training.meter.style.angled"),loc::T("training.meter.style.flat"),loc::T("training.meter.style.classic")};
        else if(e.id=="frames-shown") for(const int n:MeterShownChoices) labels.push_back(std::to_string(n));
        else if(e.id=="hud-size"||e.id=="bar-height") for(const char* size:sizes) labels.push_back(loc::T(size));
        else if(e.id=="meter-position") for(const int at:MeterPositions) labels.push_back(std::to_string(at)+"%");
        else if(e.id=="hud-inputs") for(const auto& choice:InputDisplayChoices) labels.push_back(loc::T(choice.label));
        // A row of any other name that reads On or Off is a switch; the rows above are named first because their Off or On is one of several.
        else if(e.value==loc::T("common.on")||e.value==loc::T("common.off")) labels={loc::T("common.off"),loc::T("common.on")};
        OfferSteps(e,labels);
    }
}
// The reply page and the position page (the dummy's and a reply slot's are the game's own, TrainingExtraPages).
std::vector<MenuEntry> ToolRows(const training::View& view,const std::string& screen) {
    LoadPractice();
    if(screen=="reply") {
        std::vector<MenuEntry> rows{
            Value("reply",loc::T("training.reply"),loc::T(ReplyNames[lab.plan.when]),loc::T("training.reply.detail")),
            Value("reply-order",loc::T("training.reply.order"),loc::T(lab.plan.order==training::Order::InOrder?"training.order.in_order":"training.order.random"),loc::T("training.reply.order.detail"))};
        // Typed replies, each a slot of its own, where the game's lab has them.
        for(int i=0;i<SlotCount&&features.typedReplies;++i) {
            const auto& slot=lab.slots[i];
            auto row=Value("reply-slot-"+std::to_string(i),loc::Tf("training.reply.slot",i+1),SlotValue(slot),loc::T("training.reply.slot.detail"));
            row.adjustable=!slot.moves.empty(); row.opens=true; rows.push_back(row);
        }
        rows.push_back(Value("reply-timing",loc::T("training.reply.timing"),(lab.plan.timing>0?"+":"")+std::to_string(lab.plan.timing)+" f",loc::T("training.reply.timing.detail"),lab.plan.when!=0));
        rows.push_back(Value("reply-chance",loc::T("training.reply.chance"),std::to_string(lab.plan.chance)+"%",loc::T("training.reply.chance.detail"),lab.plan.when!=0));
        // Standing or crouching at random is the game's dummy setting, which the lab sets where it can.
        if(features.dummySettings)rows.push_back(Value("reply-stance",loc::T("training.reply.vary_stance"),loc::T(lab.plan.varyStance?"common.on":"common.off"),loc::T("training.reply.vary_stance.detail")));
        if(features.typedReplies)rows.push_back(ConfirmRow("reply-clear",loc::T("training.reply.clear_all"),loc::T("training.reply.clear_all.detail"),std::any_of(lab.slots.begin(),lab.slots.end(),[](const auto& slot){return !slot.moves.empty();})));
        return rows;
    }
    return {
        Row("save-pos",loc::T("training.position.save"),loc::T("training.position.save.detail"),view.ready),
        Row("reset-pos",loc::T("training.position.reset"),loc::T("training.position.reset.detail"),view.ready&&view.checkpoint),
        Value("key-0",loc::T("training.key.reset"),KeyName(ResetKey),loc::T("training.key.detail")),
        Value("key-1",loc::T("training.key.save"),KeyName(SaveKey),loc::T("training.key.detail")),
        Value("pad-back",loc::T("training.key.pad_back"),loc::T(lab.padBack?"common.on":"common.off"),loc::T("training.key.pad_back.detail"))};
}
// The reply and position pages; what is not theirs goes to the game's own pages.
void HandleTools(const MenuAction& a,const training::View& view,const TrainingSubmit& submit,const std::string& screen,std::string& error) {
    const auto extra=[&]{ if(extraPages) extraPages->Handle(a,view,screen,submit,error); };
    if(a.kind==MenuAction::Adjust) {
        const int step=a.delta>0?1:-1;
        if(a.id.compare(0,5,"reply")==0) {
            if(a.id.compare(0,11,"reply-slot-")==0) {
                auto& slot=lab.slots[std::atoi(a.id.c_str()+11)];
                if(slot.moves.empty()) return;
                slot.on=a.delta>0; SavePractice(); SendPlan(view,submit); return;
            }
            if(a.id=="reply-order") lab.plan.order=a.delta>0?training::Order::InOrder:training::Order::Random;
            else if(a.id=="reply") lab.plan.when=((lab.plan.when+a.delta)%5+5)%5;
            else if(a.id=="reply-chance") lab.plan.chance=(std::max)(25,(std::min)(100,lab.plan.chance+25*a.delta));
            else if(a.id=="reply-timing") lab.plan.timing=(std::max)(-MaxReplyTiming,(std::min)(MaxReplyTiming,lab.plan.timing+a.delta));
            else if(a.id=="reply-stance") lab.plan.varyStance=a.delta>0;
            else return;
            SavePractice();
            SendPlan(view,submit);
        }
        else if(a.id=="key-0"||a.id=="key-1") {
            // One key does one thing, so the other row's key is passed over.
            static const int choices[]={-1,0,1,2,3,8,10};
            const int which=a.id[4]-'0', count=static_cast<int>(sizeof(choices)/sizeof(*choices));
            int at=0;
            for(int i=0;i<count;++i) if(choices[i]==lab.keys[which]) at=i;
            do at=(at+count+step)%count; while(choices[at]>=0&&choices[at]==lab.keys[1-which]);
            lab.keys[which]=choices[at]; SavePractice();
        }
        else if(a.id=="pad-back") { lab.padBack=a.delta>0; SavePractice(); }
        else extra();
        return;
    }
    if(a.kind==MenuAction::Activate&&a.id=="save-pos") SavePosition(view,submit);
    else if(a.kind==MenuAction::Activate&&a.id=="reset-pos") ResetPosition(view,submit);
    else if(a.kind==MenuAction::Activate&&a.id=="reply-clear") { for(auto& slot:lab.slots) slot={}; SavePractice(); SendPlan(view,submit); }
    else extra();
}
}
void SetTrainingDirectory(std::wstring directory) { if(lab.directory.empty()) lab.directory=std::move(directory); }
void ApplyTrainingPadEvent(const training::View& view,const TrainingSubmit& submit,input::TrainingControls& controls,const input::TrainingPadEvent& pad,bool called) {
    if(!view.available||pad.generation!=view.generation) return;
    using Kind=input::TrainingPadEvent::Kind;
    LoadPractice();
    // View on the pad (padBack) governs View alone; a button the player bound always acts.
    const bool position=lab.padBack||pad.source==input::TrainingPadEvent::Source::Bound;
    switch(pad.kind) {
    case Kind::Save: {
        if(!position||!features.position) break;
        Command place; place.action=Action::Place; place.generation=pad.generation; place.place[0]=pad.place[0]; place.place[1]=pad.place[1];
        if(submit) submit(place);
        SavePosition(view,submit);
        break;
    }
    case Kind::Reset: if(position&&features.position) ResetPosition(view,submit); break;
    // Decided as each is applied, as the keys are: a press from before the controls opened or a call came does nothing.
    case Kind::Record: if(TrainingPressesAct(controls,called)) TrainingRecordPress(view,submit,{pad.epoch,true}); break;
    case Kind::Play: if(TrainingPressesAct(controls,called)) TrainingPlayPress(view,submit); break;
    }
}
void TrainingHotkeys(const training::View& view,const TrainingSubmit& submit,bool backToRoom) {
    // Called every frame training is available, so a key's save is told even with the controls closed.
    TakePositionResult(view);
    if(!view.available||ImGui::GetIO().WantTextInput||ImGui::GetIO().KeyAlt) return;
    LoadPractice();
    // The plan is the player's, so every battle gets it again.
    static std::uint64_t sent=0;
    if(sent!=view.generation&&SendPlan(view,submit)) sent=view.generation;
    const auto pressed=[](int which) { return features.position&&lab.keys[which]>=0&&ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_F1+lab.keys[which]),false); };
    if(pressed(ResetKey)) ResetPosition(view,submit);
    if(pressed(SaveKey)) SavePosition(view,submit);
    // As F10 opens Ember's screen everywhere else, and in a room that screen is the room.
    if(backToRoom&&ImGui::IsKeyPressed(ImGuiKey_F10,false)) TrainingBackToRoomPress(view,submit);
}
void SetTrainingFeatures(const ember::TrainingFeatures& shown) { features=shown; }
const ember::TrainingFeatures& TrainingFeaturesShown() { return features; }
void SetTrainingExtraPages(TrainingExtraPages* pages) { extraPages=pages; }
TrainingLabSettings TrainingLabState() { LoadPractice(); return {lab.plan,lab.slots,lab.meter,lab.directory}; }
void TrainingLabNotice(std::string text,bool failed) { Notice(std::move(text),failed); }
void SaveTrainingLab() { SavePractice(); }
bool SendTrainingPlan(const training::View& view,const TrainingSubmit& submit) { return SendPlan(view,submit); }
training::MeterOptions TrainingMeterOptions() { LoadPractice(); return lab.meter; }
void SetTrainingMeterOptions(const training::MeterOptions& options) { lab.meter=options; }
void SetTrainingPositionKeys(int reset,int save) { LoadPractice(); lab.keys={{reset,save}}; }
std::string TrainingKeyName(int fromF1) { return "F"+std::to_string(fromF1+1); }
gamepads::PositionNames TrainingPadNames() {
    return gamepads::ButtonPositionNames(MenuPromptDevice()==input::PadDirectInput?input::PadDirectInput:input::PadXInput,MenuPromptBrand());
}
namespace { input::TrainingButtons padButtons; }
void SetTrainingPadButtons(const input::TrainingButtons& buttons) { padButtons=buttons; }
const input::TrainingButtons& TrainingPadButtons() { return padButtons; }
std::string TrainingPadChord() { const auto names=TrainingPadNames(); return std::string(names.view)+" + "+names.start; }
void DrawTrainingBoxes(const training::View& view) {
    LoadPractice();
    if(!lab.meter.hitboxes) return;
    // The neutral overlay draws them (HitboxOverlay.hxx), with the parts the
    // Hitboxes page shows.
    HitboxOverlayParts parts; parts.hurt=lab.meter.hurtBoxes; parts.throwable=lab.meter.throwBoxes; parts.skeleton=lab.meter.skeleton;
    DrawHitboxOverlay(view.boxes,parts);
}
bool TrainingHotkeyBound(int fromF1) { return features.position&&fromF1>=0&&(lab.keys[ResetKey]==fromF1||lab.keys[SaveKey]==fromF1); }
std::vector<TrainingKeyHint> TrainingPositionKeys() {
    LoadPractice();
    std::vector<TrainingKeyHint> keys;
    const char* const names[]={"training.hint.reset","training.hint.save"};
    for(const int which:{ResetKey,SaveKey}) if(features.position&&lab.keys[which]>=0) keys.push_back({TrainingKeyName(lab.keys[which]),names[which]});
    return keys;
}
std::string TrainingNotice(bool& failed) {
    failed=lab.failed;
    return lab.clock.Update(ImGui::GetTime())-lab.noticeAt<3?lab.notice:std::string();
}
// The recording library: slots saved by name beside training.json.
std::vector<std::string> recordings; std::size_t recordingChoice=0;
std::string savePending; std::uint64_t exportSeen=0;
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
    if(a.kind==MenuAction::TextAccepted&&a.id=="save-recording") { SaveTrainingRecording(v,submit,a.text); return true; }
    if(a.id!="load-recording") return false;
    if(a.kind==MenuAction::Adjust&&!recordings.empty()) { recordingChoice=(recordingChoice+recordings.size()+(a.delta>0?1:recordings.size()-1))%recordings.size(); return true; }
    if(a.kind!=MenuAction::Activate||recordings.empty()) return true;
    LoadTrainingRecording(v,submit,recordings[(std::min)(recordingChoice,recordings.size()-1)]);
    return true;
}
bool SaveTrainingRecording(const training::View& v,const TrainingSubmit& submit,const std::string& text) {
    const auto name=combo::Clean(text);
    if(name.empty()||name.find_first_of("\\/:*?\"<>|")!=std::string::npos) { Notice(loc::Tf("training.invalid",name),true); return false; }
    Command command; command.action=Action::ExportSlot; command.generation=v.generation;
    if(!submit||!submit(command)) { Notice(loc::T("training.command_rejected"),true); return false; }
    savePending=name; Notice(loc::Tf("training.recording_saved",name));
    return true;
}
bool LoadTrainingRecording(const training::View& v,const TrainingSubmit& submit,const std::string& name) {
    std::string bytes,error; bool missing=false; std::vector<training::Input> frames;
    if(!netplay::json_file::ReadBytes(RecordingFolder()/(name+".json"),bytes,missing,error,training::RecordingFileBytes)||missing||!training::ImportRecording(bytes,frames,error)) {
        Notice(loc::Tf("training.invalid",error),true); return false;
    }
    Command load; load.action=Action::Load; load.generation=v.generation; load.side=1; load.frames=frames;
    if(!submit||!submit(load)) { Notice(loc::T("training.command_rejected"),true); return false; }
    Notice(loc::Tf("training.recording_loaded",name,v.selected+1));
    return true;
}
void ServeTrainingRecordings(const training::View& v) { TakeExport(v); }
// offerOverwrite: F7 on a recorded slot opened the recordings to ask about overwriting.
// showMusic: Music settings asked for the Music tab; openMusic: the overlay is still to open the controls for it.
namespace { GameMenu trainingMenu; bool showRecordings=false, offerOverwrite=false, showMusic=false, openMusic=false; }
MenuNavigation& TrainingNavigation() { return trainingMenu.navigation; }
void AskTrainingMusic() { showMusic=openMusic=true; }
bool TakeTrainingMusicOpen() { return std::exchange(openMusic,false); }
bool OpenTrainingRecordings(input::TrainingControls& controls, const input::TrainingControls::Token& token) {
 if(!controls.Open(token)) return false;
 showRecordings=true;
 return true;
}
// The last Record sent and the owner it was pressed under: an overwrite
// question the session asks for it opens under that owner, or not at all.
namespace { struct PendingRecord { std::uint64_t id=0; input::TrainingControls::Token token; } pendingRecord; }
void TrainingRecordPress(const training::View& view,const TrainingSubmit& submit,const input::TrainingControls::Token& token) {
 // The session decides as it runs: standby, then record, then stop, or from
 // rest on a recorded slot it asks about overwriting it (TakeOverwriteAsk).
 Command record; record.action=Action::Record; record.generation=view.generation; record.requestId=nextRequest++;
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
bool BeginLabWindow(const std::string& title) {
    const auto* vp=ImGui::GetMainViewport();
    const ImVec2 size((std::min)(820*Scale(),vp->Size.x*.8f),(std::min)(600*Scale(),vp->Size.y*.8f));
    // Compact typography independently of global DPI when the viewport cannot
    // accommodate the preferred panel. Other Ember windows keep their scale.
    const float unit=(std::min)(Scale(),(std::min)(size.x/500.f,size.y/500.f));
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x+vp->Size.x*.5f,vp->Pos.y+vp->Size.y*.5f),ImGuiCond_Always,ImVec2(.5f,.5f));
    ImGui::SetNextWindowSize(size,ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg,ImGui::ColorConvertU32ToFloat4(v2::color::Alpha(v2::Colors().panel,.97f)));
    ImGui::PushStyleColor(ImGuiCol_Border,ImGui::ColorConvertU32ToFloat4(v2::color::Alpha(v2::Colors().accent,.8f)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,4*unit);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(16*unit,12*unit));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,ImVec2(10*unit,6*unit));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(8*unit,6*unit));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,unit);
    if(!ImGui::Begin(title.c_str(),nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|
        ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoScrollWithMouse|ImGuiWindowFlags_NoNavInputs)) return false;
    ImGui::SetWindowFontScale(unit/Scale());
    // Capture remains global even though presentation is only a flyout.
    ImGui::SetNextFrameWantCaptureKeyboard(true);
    ImGui::SetNextFrameWantCaptureMouse(true);
    return true;
}
void EndLabWindow() {
    ImGui::SetWindowFontScale(1);
    ImGui::End();ImGui::PopStyleVar(5);ImGui::PopStyleColor(2);
}
void DrawTrainingFlyout(const training::View& view,const TrainingSubmit& submit,const TrainingRoomStatus& room,const std::optional<PanelMusic>& music) {
    if(!view.available)return;
    if(BeginLabWindow(std::string(loc::T("training.controls"))+"###TrainingControls")) DrawTrainingPanel(view,submit,room,music);
    EndLabWindow();
}
void DrawTrainingPanel(const training::View& v,const TrainingSubmit& submit,const TrainingRoomStatus& room,const std::optional<PanelMusic>& music) {
 using namespace training;if(!v.available)return;
 const auto offered=[&](const std::string& id){return PageOffered(id,music.has_value());};
 auto& nav=trainingMenu.navigation;
 static std::uint64_t generation=0,pending=0;
 static bool returnAfter=false;
 static std::string error;
 static int lastFrame=-2;
 if(lastFrame!=ImGui::GetFrameCount()-1){pending=0;returnAfter=false;nav.Cancel();}
 lastFrame=ImGui::GetFrameCount();
 if(generation!=v.generation){generation=v.generation;nav.Home();nav.Cancel();pending=0;error.clear();}
 if(showRecordings){showRecordings=false;nav.Home();nav.Push("recording");offerOverwrite=true;ListRecordings();}
 if(showMusic){showMusic=false;nav.Home();if(offered(MusicScreen))nav.Push(MusicScreen);}
 TakePositionResult(v);
 bool accepted=false;
 if(pending&&v.acks.Find(pending,accepted)){
  pending=0;
  if(accepted){error.clear();if(returnAfter){ForwardMenuAction({MenuAction::Close});return;}}
  else error=loc::T("training.command_rejected");
 }
 // Its root is the training lab; Back from there closes the controls and
 // returns to the game.
 trainingMenu.rootName=loc::T("training.lab");trainingMenu.exitName=loc::T("screen.game");
 trainingMenu.backHint=nav.Screen()==nav.Root()?loc::T("training.close_controls"):"";
 const auto screen=nav.Screen();std::vector<MenuEntry> rows;
 const bool ready=v.ready&&!pending;
 const char* sizes[HudSizes]={"size.small","size.standard","size.large"};
 const bool compactSlots=(screen=="recording"||screen=="reply")&&ImGui::GetContentRegionAvail().x>=640*ImGui::GetFontSize()/ImGui::GetFont()->FontSize;
 if(screen=="home"){
  rows={Row("recording",loc::T("training.dummy_recording"),loc::T("training.dummy_recording.detail")),
   Row("history",loc::T("training.input_history"),loc::T("training.input_history.detail")),
   Row("frame-data",loc::T("training.frame_data"),loc::T("training.frame_data.detail")),
   Row("hud",loc::T("training.hud"),loc::T("training.hud.detail")),
   Row("dummy",loc::T("training.dummy"),loc::T("training.dummy.detail")),
   Row("reply",loc::T("training.reply"),loc::T("training.reply.detail")),
   Row("tools",loc::T("training.position"),std::string(loc::T("training.position.save.detail"))+"\n"+loc::T("training.position.reset.detail")),
   Row("combo-check",loc::T("training.combo_check"),loc::T("training.combo_check.detail")),
   Row(MusicScreen,loc::T("music.title"),loc::T("music.settings.detail")),
   Row("return",loc::T("training.close_controls"),loc::T("training.close_controls.detail"))};
  if(offered("remote"))rows.insert(rows.end()-1,Row("remote",loc::T("training.remote"),loc::T("training.remote.detail")));
  if(room.InRoom())rows.insert(rows.end()-1,Row("back-to-room",loc::T("training.back_to_room"),loc::Tf("training.back_to_room.detail",room.room)));
  rows.erase(std::remove_if(rows.begin(),rows.end(),[&](const MenuEntry& row){return !offered(row.id);}),rows.end());
 }else if(screen!="reply"&&ExtraPage(screen)){
  extraPages->Rows(v,screen,ready,rows);
 }else if(screen=="recording"){
  // The slots are a list of what plays, as SF6's are: Select turns a
  // recorded slot on or off for Play and the dummy reply (Left and Right
  // too), and chooses an empty one for Record.
  for(int slot=0;slot<SlotCount;++slot){
   const bool recorded=v.lengths[slot]>0;
   rows.push_back(Value("slot-"+std::to_string(slot),loc::Tf(slot==v.selected?"training.slot_selected":"training.slot",slot+1),
    recorded?loc::T(v.on[slot]?"common.on":"common.off"):loc::T("training.slot.empty"),
    recorded?loc::Tf("training.slot.detail",v.lengths[slot]):loc::T("training.slot.empty_detail"),ready&&v.mode==Mode::Idle));
   rows.back().adjustable=recorded;rows.back().opens=true;
  }
  // Left and Right choose the slot Record, Clear, Save and Mirror act on.
  auto record=Value("record",loc::T("training.record"),loc::Tf("training.slot",v.selected+1),
   std::string(loc::T("training.record.choose"))+"\n"+(v.lengths[v.selected]?std::string(loc::T("training.record.overwrite")):
    loc::Tf("training.record.standby_detail",TrainingKeyName(TrainingRecordKey),TrainingPadChord())),ready);
  record.opens=true;record.confirm=v.lengths[v.selected]>0;rows.push_back(record);
  // Select plays a slot that is on; Left and Right choose once or looped.
  rows.push_back(Value("play",loc::T("training.play"),loc::T(v.loop?"training.loop":"training.play.once"),
   loc::T(v.playable?"training.play.on_detail":"training.no_recordings_on"),ready&&v.playable));
  rows.back().opens=true;
  rows.push_back(Value("order",loc::T("training.order"),loc::T(v.order==Order::InOrder?"training.order.in_order":"training.order.random"),loc::T("training.order.detail")));
  rows.push_back(ConfirmRow("clear",loc::T("training.clear_recording"),loc::T("training.clear_recording.detail"),ready&&v.mode==Mode::Idle&&v.lengths[v.selected]>0));
  TakeExport(v);
  rows.push_back(TextRow("save-recording",loc::T("training.save_recording"),"",48,v.lengths[v.selected]>0&&!lab.directory.empty()));
  rows.back().detail=loc::T("training.save_recording.detail");
  rows.push_back(Value("load-recording",loc::T("training.load_recording"),recordings.empty()?loc::T("training.recording_none"):recordings[(std::min)(recordingChoice,recordings.size()-1)],loc::T("training.load_recording.detail"),!recordings.empty()&&ready&&v.mode==Mode::Idle));
  rows.back().opens=true;
  // A file that comes out the wrong way round is turned in one press.
  rows.push_back(Row("mirror",loc::T("training.mirror"),loc::T("training.mirror.detail"),ready&&v.mode==Mode::Idle&&v.lengths[v.selected]>0));
  for(std::size_t i=0;i<rows.size();++i){rows[i].wide=i>=SlotCount;rows[i].height=compactSlots?30.f:0.f;}
 }else if(screen=="tools"||screen=="reply"){
  rows=ToolRows(v,screen);
   // The typed reply slots are laid out as the recording slots are.
   if(screen=="reply")for(auto& row:rows){row.wide=row.id.compare(0,11,"reply-slot-")!=0;row.height=compactSlots?30.f:0.f;}
  }else if(IsMusicScreen(screen)&&music){
   rows=MusicRowsOf(music->view,screen);
 }else if(screen=="frame-data"){
  LoadPractice();
  const auto onOff=[](bool on){return std::string(loc::T(on?"common.on":"common.off"));};
  rows={Row("p1",loc::T("training.player_one"),TrainingFrameData(v.meter,0)),
        Row("p2",loc::T("training.player_two"),TrainingFrameData(v.meter,1)),
        Row("color-key",loc::T("training.color_key"),""),
        Value("meter-style",loc::T("training.meter.style"),loc::T(lab.meter.style==MeterStyle::Classic?"training.meter.style.classic":lab.meter.style==MeterStyle::Flat?"training.meter.style.flat":"training.meter.style.angled"),loc::T("training.meter.style.detail")),
        Value("frames-shown",loc::T("training.meter.frames_shown"),std::to_string(lab.meter.shown),loc::T("training.meter.frames_shown.detail")),
        Value("hud-recovery",loc::T("training.meter.hud_recovery"),onOff(lab.meter.recovery),loc::T("training.meter.hud_recovery.detail")),
        // The meter's own settings, on a page of their own.
        Row("meter-settings",loc::T("training.meter.settings"),loc::T("training.meter.settings.detail"))};
  rows[0].reading=rows[1].reading=rows[2].reading=true;
 }else if(screen=="hud"){
  LoadPractice();
  rows.push_back(Value("hud-size",loc::T("training.meter.hud_size"),loc::T(sizes[lab.meter.size]),loc::T("training.meter.hud_size.detail")));
  for(const auto& part:HudParts)rows.push_back(Value(part.key,loc::T(part.label),loc::T(lab.meter.*part.shown?"common.on":"common.off"),loc::T("training.meter.hud_part.detail")));
  if(features.inputHistory)rows.push_back(Value("hud-inputs",loc::T("training.meter.hud_inputs"),loc::T(InputDisplayChoices[static_cast<int>(lab.meter.inputs)].label),loc::T("training.meter.hud_part.detail")));
  rows.push_back(Row("hitboxes",loc::T("training.hitboxes"),loc::T("training.hitboxes.detail")));
  if(offered("data"))rows.push_back(Row("data",loc::T("training.data"),loc::T("training.data.detail")));
 }else if(screen=="data"){
  LoadPractice();
  rows.push_back(Value("data-shown",loc::T("training.data"),loc::T(lab.meter.data?"common.on":"common.off"),loc::T("training.data.detail")));
  rows.push_back(Value("data-fighters",loc::T("training.data.fighters"),loc::T(DataFighterChoices[static_cast<int>(lab.meter.dataFighters)].label),loc::T("training.data.fighters.detail")));
  rows.push_back(Value("data-opacity",loc::T("training.data.opacity"),std::to_string(lab.meter.dataOpacity)+"%",loc::T("training.data.opacity.detail")));
  for(const auto& part:DataParts)rows.push_back(Value(part.key,loc::T(part.label),loc::T(lab.meter.*part.shown?"common.on":"common.off"),loc::T("training.data.part.detail")));
  rows.push_back(Value("oil-full",loc::T("training.data.oil_full"),loc::T(lab.meter.oilFull?"common.on":"common.off"),loc::T("training.data.oil_full.detail")));
  if(features.ultraMusic)rows.push_back(Value("ultra-music",loc::T("training.data.ultra_music"),loc::T(lab.meter.ultraMusic?"common.on":"common.off"),loc::T("training.data.ultra_music.detail"),v.ultraMusicWorks));
 }else if(screen=="hitboxes"){
  LoadPractice();
  rows.push_back(Value("hitboxes-shown",loc::T("training.hitboxes"),loc::T(lab.meter.hitboxes?"common.on":"common.off"),loc::T("training.hitboxes.detail")));
  for(const auto& part:HitboxParts)if(features.hitboxParts)rows.push_back(Value(part.key,loc::T(part.label),loc::T(lab.meter.*part.shown?"common.on":"common.off"),loc::T("training.hitboxes.part.detail")));
 }else if(screen=="meter-settings"){
  LoadPractice();
  rows={Value("meter-position",loc::T("training.meter.position"),std::to_string(lab.meter.position)+"%",loc::T("training.meter.position.detail")),
        Value("meter-history",loc::T("training.meter.history"),loc::Tf("training.meter.history_seconds",lab.meter.history/60),loc::T("training.meter.history.detail")),
        Value("meter-after-pause",loc::T("training.meter.after_pause"),loc::T(lab.meter.continuous?"training.meter.after_pause.continue":"training.meter.after_pause.start_over"),loc::T("training.meter.after_pause.detail")),
        Value("meter-scroll",loc::T("training.meter.scroll"),loc::T(lab.meter.smooth?"training.meter.scroll.smooth":"training.meter.scroll.pages"),loc::T("training.meter.scroll.detail"))};
  if(features.proximityGuard)rows.push_back(Value("meter-proximity",loc::T("training.meter.proximity"),loc::T(lab.meter.proximityGuard?"common.on":"common.off"),loc::T("training.meter.proximity.detail")));
  if(lab.meter.style==MeterStyle::Classic)rows.push_back(Row("meter-classic",loc::T("training.meter.classic"),loc::T("training.meter.classic.detail")));
 }else if(screen=="meter-classic"){
  LoadPractice();
  // A bar height for each size name, so the heights are named as the HUD's sizes are.
  static_assert(sizeof(ClassicBarHeights)/sizeof(*ClassicBarHeights)==HudSizes,"Each bar height needs a size name");
  const auto bar=std::find(std::begin(ClassicBarHeights),std::end(ClassicBarHeights),lab.meter.barHeight)-std::begin(ClassicBarHeights);
  rows.push_back(Value("bar-height",loc::T("training.meter.bar_height"),loc::T(sizes[bar]),loc::T("training.meter.bar_height.detail")));
  for(const auto& part:ClassicParts)if(features.classicInputs||part.shown!=&MeterOptions::classicInputs)rows.push_back(Value(part.key,loc::T(part.label),loc::T(lab.meter.*part.shown?"common.on":"common.off"),loc::T("training.meter.hud_part.detail")));
 }else{
  // The history is longer than the detail pane, so Select opens it in a reader.
  rows={Row("p1",loc::T("training.player_one"),loc::T("training.history.detail")),
        Row("p2",loc::T("training.player_two"),loc::T("training.history.detail")),
        ConfirmRow("clear-history",loc::T("training.clear_history"),loc::T("training.clear_history.detail"),!pending)};
  rows[0].reading=rows[1].reading=true;
 }
 // F7 on a recorded slot lands on Record with its overwrite question open,
 // answered Cancel until the player chooses otherwise.
 if(offerOverwrite){
  offerOverwrite=false;
  if(screen=="recording"){nav.Focus("record",rows);nav.Choose(rows);}
 }
  std::string modeStatus;
 switch(v.mode){
 case Mode::Idle: modeStatus=loc::T("training.practice_ready"); break;
 case Mode::Standby: modeStatus=loc::Tf("training.standby_status",TrainingKeyName(TrainingRecordKey),TrainingPadChord()); break;
 case Mode::Recording: modeStatus=loc::T("training.recording_suspended"); break;
 case Mode::Playback: modeStatus=loc::T("training.playback_suspended"); break;
 }
 std::string status=pending?loc::T("training.applying"):!error.empty()?error:!v.ready?loc::T("training.waiting_battle"):modeStatus;
 Tone statusTone=pending?Tone::Pending:!error.empty()?Tone::Error:!v.ready?Tone::Pending:Tone::Neutral;
 if((screen=="tools"||screen=="dummy"||screen=="reply"||screen=="reply-slot"||screen=="recording")&&!lab.notice.empty()){status=lab.notice;statusTone=lab.failed?Tone::Error:Tone::Success;}
 // A recorded reply with no slot that can be one would do nothing; the page says so.
 else if(screen=="reply"&&lab.plan.when!=0&&std::none_of(lab.slots.begin(),lab.slots.end(),[](const auto& slot){return slot.on;})&&!v.replyable){status=loc::T("training.reply.no_recordings_on");statusTone=Tone::Pending;}
 // Every value in a panel, and the lab's pages as tabs that LB and RB step through.
 trainingMenu.tab=-1;
 OfferTrainingValues(rows);
 // In the home list's order, so the tabs and the list agree.
 trainingMenu.tabs={{"recording",loc::T("training.dummy_recording")},{"history",loc::T("training.input_history")},{"frame-data",loc::T("training.frame_data")},
  {"hud",loc::T("training.hud")},{"dummy",loc::T("training.dummy")},{"reply",loc::T("training.reply")},{"tools",loc::T("training.position")},
   {"combo-check",loc::T("training.combo_check")},{MusicScreen,loc::T("music.title")}};
  trainingMenu.tabs.erase(std::remove_if(trainingMenu.tabs.begin(),trainingMenu.tabs.end(),[&](const auto& tab){return !offered(tab.first);}),trainingMenu.tabs.end());
 for(int i=0;i<static_cast<int>(trainingMenu.tabs.size());++i)if(trainingMenu.tabs[i].first==screen)trainingMenu.tab=i;
 if(trainingMenu.tab<0&&screen!="home")trainingMenu.tabs.clear();
 trainingMenu.listCard=extraPages?extraPages->ListCard(screen):GameMenu::ListCard{};
 const auto a=trainingMenu.Draw(loc::T("training.title"),rows,status.c_str(),[&](const std::string& id){
  if(screen=="history"&&(id=="p1"||id=="p2")){
   for(const auto& run:v.history[id=="p1"?0:1])ImGui::TextWrapped("%u f  %s",run.frames,Buttons(run.buttons).c_str());
  }
  if(screen=="frame-data"&&id=="color-key")DrawTrainingColorKey(lab.meter.style!=MeterStyle::Flat,features.proximityGuard&&lab.meter.proximityGuard);
 },1,{},GameMenu::Body{},true,compactSlots?30.f:100.f,statusTone);
 if(a.kind==MenuAction::Close||a.id=="return"){ForwardMenuAction({MenuAction::Close});return;}
 if(a.kind==MenuAction::Activate&&screen=="home"&&a.id=="back-to-room"){TrainingBackToRoomPress(v,submit);ForwardMenuAction({MenuAction::Close});return;}
 // A tab names its page; the pages are the lab's, one level under it, so
 // one replaces another, whatever is open on it (a reader).
 if(a.kind==MenuAction::Shortcut&&!a.id.empty()){if(a.id=="recording")ListRecordings();nav.Replace(a.id);return;}
 if(a.kind==MenuAction::Activate&&screen=="home"){if(a.id=="recording")ListRecordings();nav.Push(a.id);return;}
 if(IsMusicScreen(screen)&&music){MusicAct(music->view,music->send,a,nav);return;}
 if(screen=="recording"&&HandleRecordingLibrary(a,v,submit))return;
 if(screen=="tools"||screen=="reply"){HandleTools(a,v,submit,screen,error);return;}
 // A page of the game's own; a command it asks for is sent and followed as the lab's own are.
 if(ExtraPage(screen)){
  const auto answer=extraPages->Handle(a,v,screen,submit,error);
  if(answer.send){
   Command command=*answer.send;command.requestId=nextRequest++;
   if(submit&&submit(command)){pending=command.requestId;returnAfter=answer.returnAfter;}
   else error=loc::T("training.command_rejected");
  }
  if(answer.taken)return;
 }
 // The HUD's size, Small to Large, and a part of the HUD: Off, then On.
 if(a.kind==MenuAction::Activate&&(a.id=="meter-settings"||a.id=="meter-classic"||a.id=="hitboxes"||a.id=="data")){nav.Push(a.id);return;}
 if(screen=="meter-settings"&&a.kind==MenuAction::Adjust&&a.id=="meter-history"){Step(lab.meter.history,{std::begin(MeterHistoryChoices),std::end(MeterHistoryChoices)},a.delta);SavePractice();return;}
 if(screen=="meter-settings"&&a.kind==MenuAction::Adjust&&a.id=="meter-scroll"){lab.meter.smooth=a.delta>0;SavePractice();return;}
 if(screen=="meter-settings"&&a.kind==MenuAction::Adjust&&a.id=="meter-after-pause"){lab.meter.continuous=a.delta>0;SavePractice();return;}
 if(screen=="meter-settings"&&a.kind==MenuAction::Adjust&&a.id=="meter-proximity"){lab.meter.proximityGuard=a.delta>0;SavePractice();return;}
 if(screen=="meter-settings"&&a.kind==MenuAction::Adjust&&a.id=="meter-position"){Step(lab.meter.position,{std::begin(MeterPositions),std::end(MeterPositions)},a.delta);SavePractice();return;}
 if(screen=="meter-classic"&&a.kind==MenuAction::Adjust&&a.id=="bar-height"){Step(lab.meter.barHeight,{std::begin(ClassicBarHeights),std::end(ClassicBarHeights)},a.delta);SavePractice();return;}
 if(screen=="hud"&&a.kind==MenuAction::Adjust&&a.id=="hud-size"){lab.meter.size=(std::max)(0,(std::min)(HudSizes-1,lab.meter.size+a.delta));SavePractice();return;}
 if(screen=="hud"&&a.kind==MenuAction::Adjust&&a.id=="hud-inputs"){Step(lab.meter.inputs,{0,1,2,3},a.delta);SavePractice();return;}
 if(screen=="hitboxes"&&a.kind==MenuAction::Adjust&&a.id=="hitboxes-shown"){lab.meter.hitboxes=a.delta>0;SavePractice();return;}
 if(screen=="data"&&a.kind==MenuAction::Adjust&&a.id=="data-shown"){lab.meter.data=a.delta>0;SavePractice();return;}
 if(screen=="data"&&a.kind==MenuAction::Adjust&&a.id=="oil-full"){lab.meter.oilFull=a.delta>0;SavePractice();return;}
 if(screen=="data"&&a.kind==MenuAction::Adjust&&a.id=="ultra-music"&&features.ultraMusic&&v.ultraMusicWorks){lab.meter.ultraMusic=a.delta>0;SavePractice();return;}
 if(screen=="data"&&a.kind==MenuAction::Adjust&&a.id=="data-fighters"){Step(lab.meter.dataFighters,{0,1,2},a.delta);SavePractice();return;}
 if(screen=="data"&&a.kind==MenuAction::Adjust&&a.id=="data-opacity"){Step(lab.meter.dataOpacity,{std::begin(DataOpacities),std::end(DataOpacities)},a.delta);SavePractice();return;}
 const auto turn=[&](const auto& parts){for(const auto& part:parts)if(a.id==part.key){lab.meter.*part.shown=a.delta>0;SavePractice();return true;}return false;};
 if(screen=="hud"&&a.kind==MenuAction::Adjust&&turn(HudParts))return;
 if(screen=="hitboxes"&&a.kind==MenuAction::Adjust&&turn(HitboxParts))return;
 if(screen=="data"&&a.kind==MenuAction::Adjust&&turn(DataParts))return;
 if(screen=="meter-classic"&&a.kind==MenuAction::Adjust&&turn(ClassicParts))return;
 if(screen=="frame-data"&&a.kind==MenuAction::Adjust&&(a.id=="meter-style"||a.id=="frames-shown"||a.id=="hud-recovery")){
  // Angled, Flat, then Classic; 60, 90, then 120 frames; Recovery Off, then On.
  if(a.id=="meter-style")lab.meter.style=static_cast<MeterStyle>((std::max)(0,(std::min)(MeterStyles-1,static_cast<int>(lab.meter.style)+a.delta)));
  else if(a.id=="frames-shown")Step(lab.meter.shown,{std::begin(MeterShownChoices),std::end(MeterShownChoices)},a.delta);
  else lab.meter.recovery=a.delta>0;
  SavePractice();return;
 }
 if(a.kind!=MenuAction::Activate&&a.kind!=MenuAction::Adjust)return;
 Command command;command.generation=v.generation;command.requestId=nextRequest++;
 if(const auto slot=RowKey<int>(a.id,"slot-");slot&&*slot<SlotCount){
  command.slot=*slot;
  if(a.kind==MenuAction::Adjust){command.action=Action::SlotOn;command.on=a.delta>0;}
  else if(v.lengths[*slot]>0){command.action=Action::SlotOn;command.on=!v.on[*slot];}
  else command.action=Action::Select;
 }
 else if(a.id=="order"&&a.kind==MenuAction::Adjust){command.action=Action::PlayOrder;command.order=a.delta>0?Order::InOrder:Order::Random;}
 else if(a.id=="record"&&a.kind==MenuAction::Adjust){command.action=Action::Select;command.slot=(v.selected+SlotCount+(a.delta>0?1:-1))%SlotCount;}
 else if(a.id=="record")command.action=Action::AdvanceRecording;
 else if(a.id=="play"&&a.kind==MenuAction::Adjust){command.action=Action::Loop;command.loop=a.delta>0;}
 else if(a.id=="play")command.action=Action::Play;
 else if(a.id=="clear")command.action=Action::Clear;
 else if(a.id=="mirror")command.action=Action::Mirror;
 else if(a.id=="clear-history")command.action=Action::ClearHistory;
 else return;
 if(submit&&submit(command)){
  pending=command.requestId;
  // Back to the fight for what is done there: recording or playing.
  returnAfter=command.action==Action::AdvanceRecording||command.action==Action::Play;
 }else error=loc::T("training.command_rejected");
}
} }

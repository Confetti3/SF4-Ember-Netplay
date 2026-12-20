#include <atomic>
#include <optional>
#include "TrainingPanel.hxx"
#include "TrainingLab.hxx"
#include "SystemMediaRows.hxx"
#include "TrainingRemote.hxx"
#include "MusicPanel.hxx"
#include "../training/RemoteOptions.hxx"
#include "../training/ComboStore.hxx"
#include "V2.hxx"
#include "Theme.hxx"
#include "GameMenu.hxx"
#include "MenuRows.hxx"
#include "MenuGlyphs.hxx"
#include "RowId.hxx"
#include "../common/FighterCatalog.hxx"
#include "../common/Localization.hxx"
#include "../netplay/JsonFileStore.hxx"
#include "../training/MoveInputs.hxx"
#include "../training/RecordingFile.hxx"
#include "../training/FighterMoves.hxx"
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
// TrainingMeter.cxx.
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
// The lab (training.json, positions, the library) is TrainingLab.cxx.
using namespace training_lab;
auto& lab=training_lab::State();
// The dummy's settings as the game's Training menu numbers them, and their
// names (the phone remote's table has both): 0 action, 1 guard, 2 counter hit,
// 3 quick stand, 4 either gauge.
const remote::DummyKind& DummyKindAt(int kind) {
    static const char* const ids[5]={"action","guard","counterHit","quickStand","super"};
    return remote::DummyKindOf(ids[kind]);
}
std::vector<int> DummyChoices(int kind) {
    std::vector<int> values;
    for(const auto& choice:DummyKindAt(kind).choices) values.push_back(choice.value);
    return values;
}
// Empty until the game's own setting has been read. The action's last three
// are the pause menu's own and are named but never picked here.
const char* DummyLabel(int kind,int value) {
    if(kind==0&&value>=4&&value<=6) return loc::T(value==4?"training.dummy.human":value==5?"training.record":"training.play");
    for(const auto& choice:DummyKindAt(kind).choices) if(choice.value==value) return loc::T(choice.key);
    return "";
}
// Left and Right step a setting through its choices.
int StepDummy(int kind,int value,int delta) {
    const auto& choices=DummyChoices(kind);
    const auto found=std::find(choices.begin(),choices.end(),value);
    if(found==choices.end()) return choices[0];
    // A jump of more than one (a value picked in its panel) lands where it was picked.
    const int n=static_cast<int>(choices.size());
    return choices[((static_cast<int>(found-choices.begin())+delta)%n+n)%n];
}
// A hotkey's key as the hint and its row show it.
std::string KeyName(int which) { return lab.keys[which]<0?loc::T("common.off"):TrainingKeyName(lab.keys[which]); }
constexpr const char* ReplyNames[]={"common.off","training.reply.hit","training.reply.block","training.reply.rise","training.reply.any","training.reply.block_count"};
// The reply's slot rows, each as "On, ]HP[ x3" so the screen reader says all of it.
std::string SlotValue(const training::ReplySlotSetting& slot) {
    if(slot.moves.empty()) return loc::T("training.slot.empty");
    std::string text=std::string(loc::T(slot.on?"common.on":"common.off"))+", "+slot.moves;
    if(slot.weight>1) text+=" x"+std::to_string(slot.weight);
    return text;
}
// The moves the list offers, the same for every fighter first, then the
// dummy's own, one row per move ("pick-" and its index here) with its
// strengths as chips on the row (LP, MP, HP, EX). A move's name ends in its
// strength, or starts with EX, as the tables and the command list write it.
struct Pickable { std::string name,group; std::vector<std::pair<std::string,std::string>> strengths; };
void AddPick(std::vector<Pickable>& list,std::string name,const char* moves,const std::string& group) {
    std::string strength;
    if(name.compare(0,3,"EX ")==0) { strength="EX"; name.erase(0,3); }
    const auto space=name.rfind(' ');
    if(space!=std::string::npos&&space+1<name.size()&&name.find_first_not_of("LMHPK+",space+1)==std::string::npos) {
        const auto buttons=name.substr(space+1); name.erase(space);
        strength=buttons.find('+')==std::string::npos&&!strength.empty()?strength+" "+buttons:buttons; // a pair is EX by itself: "LK+MK"
    }
    for(auto& pick:list) if(pick.name==name&&pick.group==group) { pick.strengths.push_back({strength,moves}); return; }
    list.push_back({std::move(name),group,{{strength,moves}}});
}
std::vector<Pickable> Pickables(const training::View& view) {
    std::vector<Pickable> list;
    for(const auto& move:training::UniversalMoves) AddPick(list,move.name,move.moves,loc::T("training.reply.every_fighter"));
    const auto* fighter=selection::FindFighter(view.check.dummy);
    for(const auto* move:training::MovesOf(fighter?fighter->code:nullptr)) AddPick(list,move->name,move->moves,FighterName(view.check.dummy));
    return list;
}
// The chip a pick row (which 0) or its charge row (1) has lit, kept while the move list is open.
std::size_t LitAt(std::size_t row,int which,std::size_t count) {
    if(lab.lit.size()<=row) lab.lit.resize(row+1,{{0,0}});
    return static_cast<std::size_t>(lab.lit[row][which])%count;
}
// A pick's ways to hold its charge (combo::ChargeHolds); none when it is no single charge move.
std::vector<combo::Step> ChargeHolds(const std::string& moves) {
    combo::Step step; std::string error;
    return combo::ParseStep(moves,step,error)?combo::ChargeHolds(step):std::vector<combo::Step>{};
}
// A pick row's moves as its chips have them: the lit strength, held the lit way.
std::string PickedMoves(const Pickable& pick,std::size_t row) {
    const std::string& moves=pick.strengths[LitAt(row,0,pick.strengths.size())].second;
    const auto holds=ChargeHolds(moves);
    return holds.empty()?moves:combo::Canonical(holds[LitAt(row,1,holds.size())]);
}
// Combo check's stance, in the order Left and Right step through them.
const char* const StanceNames[]={"training.combo_check.stance.standing","training.combo_check.stance.crouching","training.combo_check.stance.both"};
// A value row's values in the order Left and Right step through them, in
// the words the row shows (OfferSteps), so Select opens them all at once. The
// reply's pick list keeps Select for its moves' field.
void OfferTrainingValues(std::vector<MenuEntry>& rows) {
    const char* sizes[]={"size.small","size.standard","size.large"};
    for(auto& e:rows) {
        std::vector<std::string> labels;
        if(e.id.compare(0,6,"dummy-")==0) {
            const std::string which=e.id.substr(6);
            const int kind=which=="action"?0:which=="guard"?1:which=="counter"?2:which=="quick"?3:4;
            for(const int value:DummyChoices(kind)) labels.push_back(DummyLabel(kind,value));
        }
        else if(e.id=="reply") for(const char* name:ReplyNames) labels.push_back(loc::T(name));
        else if(e.id=="reply-blocks") for(int n=1;n<=training::MaxReplyBlocks;++n) labels.push_back(std::to_string(n));
        else if(e.id=="reply-order") labels={loc::T("training.order.random"),loc::T("training.order.in_order")};
        else if(e.id=="slot-weight") for(int w=1;w<=training::MaxReplyWeight;++w) labels.push_back(std::to_string(w));
        else if(e.id=="reply-chance") for(int chance=25;chance<=100;chance+=25) labels.push_back(std::to_string(chance)+"%");
        else if(e.id=="reply-timing") for(int t=MinReplyTiming;t<=MaxReplyTiming;++t) labels.push_back((t>0?"+":"")+std::to_string(t)+" f");
        else if(e.id=="meter-style") labels={loc::T("training.meter.style.angled"),loc::T("training.meter.style.flat"),loc::T("training.meter.style.classic")};
        else if(e.id=="frames-shown") for(const int n:MeterShownChoices) labels.push_back(std::to_string(n));
        else if(e.id=="hud-size"||e.id=="bar-height") for(const char* size:sizes) labels.push_back(loc::T(size));
        else if(e.id=="meter-position") for(const int at:MeterPositions) labels.push_back(std::to_string(at)+"%");
        else if(e.id=="check-stance") for(const char* name:StanceNames) labels.push_back(loc::T(name));
        else if(e.id=="check-speed") labels={loc::T("training.combo_check.speed.normal"),loc::T("training.combo_check.speed.fast")};
        else if(e.id=="hud-inputs") for(const auto& choice:InputDisplayChoices) labels.push_back(loc::T(choice.label));
        else if(e.toggle!=MenuSwitch::None) labels={loc::T("common.off"),loc::T("common.on")};
        OfferSteps(e,labels);
    }
}
std::vector<MenuEntry> ToolRows(const training::View& view,const std::string& screen) {
    Load();
    auto detailed=[](MenuEntry e,const char* detail){e.detail=detail;return e;};
    auto opening=[](MenuEntry e){e.opens=true;return e;};
    const auto& dummy=view.dummy;
    if(screen=="dummy") return {
        Value("dummy-action",loc::T("training.dummy.action"),DummyLabel(0,dummy.action),loc::T("training.dummy.detail")),
        Value("dummy-guard",loc::T("training.dummy.guard"),DummyLabel(1,dummy.guard),loc::T("training.dummy.detail")),
        Value("dummy-counter",loc::T("training.dummy.counter"),DummyLabel(2,dummy.counterHit),loc::T("training.dummy.detail")),
        Value("dummy-quick",loc::T("training.dummy.quick"),DummyLabel(3,dummy.quickStand),loc::T("training.dummy.detail")),
        Value("dummy-super",loc::T("training.dummy.super"),DummyLabel(4,dummy.super),loc::T("training.dummy.detail")),
        Value("dummy-revenge",loc::T("training.dummy.revenge"),DummyLabel(4,dummy.revenge),loc::T("training.dummy.detail"))};
    if(screen=="reply") {
        // The old rows over the three reversals: the trigger they stand for
        // (LegacyWhen), its values, and On block's count.
        const training::DummyPlan legacy=LegacyPlan(lab.plans),& block=lab.plans[training::Reversal::OnBlock];
        std::vector<MenuEntry> rows{
            Value("reply",loc::T("training.reply"),loc::T(ReplyNames[LegacyWhen(lab.plans)]),loc::T("training.reply.detail")),
            Value("reply-blocks",loc::T("training.reply.blocks"),std::to_string(block.blocks),loc::T("training.reply.blocks.detail"),block.when!=0),
            Value("reply-order",loc::T("training.reply.order"),loc::T(legacy.order==training::Order::InOrder?"training.order.in_order":"training.order.random"),loc::T("training.reply.order.detail"))};
        for(int i=0;i<SlotCount;++i) {
            const auto& slot=lab.slots[i];
            auto row=Value("reply-slot-"+std::to_string(i),loc::Tf("training.reply.slot",i+1),SlotValue(slot),loc::T("training.reply.slot.detail"));
            row.adjustable=!slot.moves.empty(); row.opens=true; rows.push_back(row);
        }
        rows.push_back(Value("reply-timing",loc::T("training.reply.timing"),(legacy.timing>0?"+":"")+std::to_string(legacy.timing)+" f",loc::T("training.reply.timing.detail"),legacy.when!=0));
        rows.push_back(Value("reply-chance",loc::T("training.reply.chance"),std::to_string(legacy.chance)+"%",loc::T("training.reply.chance.detail"),legacy.when!=0));
        rows.push_back(Toggle("reply-stance",loc::T("training.reply.vary_stance"),legacy.varyStance,loc::T("training.reply.vary_stance.detail")));
        rows.push_back(ConfirmRow("reply-clear",loc::T("training.reply.clear_all"),loc::T("training.reply.clear_all.detail"),std::any_of(lab.slots.begin(),lab.slots.end(),[](const auto& slot){return !slot.moves.empty();})));
        return rows;
    }
    if(screen=="reply-slot") {
        const auto& slot=lab.slots[lab.slotAt];
        std::vector<MenuEntry> rows{
            Toggle("slot-on",loc::T("training.reply.slot_on"),slot.on,loc::T("training.reply.slot_on.detail"),!slot.moves.empty()),
            Value("slot-weight",loc::T("training.reply.weight"),std::to_string(slot.weight),loc::T("training.reply.weight.detail")),
            detailed(TextRow("slot-moves",loc::T("training.reply.moves"),slot.moves,256),loc::T("training.reply.moves.detail")),
            Row("slot-clear",loc::T("training.reply.clear_slot"),loc::T("training.reply.clear_slot.detail"),!slot.moves.empty())};
        // A move's strengths are chips on its row: Left and Right light one,
        // Select puts it in the slot. A move with one strength shows its input.
        const auto picks=Pickables(view);
        for(std::size_t i=0;i<picks.size();++i) {
            const auto& pick=picks[i]; const auto& lit=pick.strengths[LitAt(i,0,pick.strengths.size())];
            const auto moves=PickedMoves(pick,i);
            auto e=Row("pick-"+std::to_string(i),pick.name,pick.group+": "+pick.name+", "+(lit.first.empty()?"":lit.first+", ")+moves);
            if(pick.strengths.size()==1) e.value=moves;
            else { e.value=lit.first; e.adjustable=e.opens=true; for(const auto& strength:pick.strengths) e.segments.push_back({strength.first,strength.first}); }
            rows.push_back(e);
            // Its charge's ways to hold, as chips the same way.
            const auto holds=ChargeHolds(lit.second);
            if(holds.empty()) continue;
            auto c=Row("charge-"+std::to_string(i),loc::T("training.reply.charge"),pick.name+", "+loc::T("training.reply.charge")+", "+moves);
            c.value=moves; c.adjustable=c.opens=true; for(const auto& hold:holds) { const auto word=combo::Canonical(hold); c.segments.push_back({word,word}); }
            rows.push_back(c);
        }
        return rows;
    }
    // With an attack on View in the layout the setting changes nothing: the layout's row decides.
    const bool layoutView=TrainingPadButtons().viewFights;
    return {
        Row("save-pos",loc::T("training.position.save"),loc::T("training.position.save.detail"),view.ready),
        Row("reset-pos",loc::T("training.position.reset"),loc::T("training.position.reset.detail"),view.ready&&view.checkpoint),
        Value("key-0",loc::T("training.key.reset"),KeyName(ResetKey),loc::T("training.key.detail")),
        Value("key-1",loc::T("training.key.save"),KeyName(SaveKey),loc::T("training.key.detail")),
        Toggle("pad-back",loc::T("training.key.pad_back"),lab.padBack,
            layoutView?loc::Tf("training.key.pad_back.layout",loc::Tf("button_layout.view_fight",TrainingPadNames().view)):std::string(loc::T("training.key.pad_back.detail")),!layoutView)};
}
void HandleTools(const MenuAction& a,const training::View& view,const TrainingSubmit& submit) {
    if(a.kind==MenuAction::Adjust) {
        const int step=a.delta>0?1:-1;
        if(a.id.compare(0,5,"reply")==0) {
            if(a.id.compare(0,11,"reply-slot-")==0) {
                auto& slot=lab.slots[std::atoi(a.id.c_str()+11)];
                if(slot.moves.empty()) return;
                slot.on=a.delta>0; Save(); SendPlan(view,submit); return;
            }
            // The trigger chosen again is the old one's meaning; the values go to all three.
            const training::DummyPlan legacy=LegacyPlan(lab.plans);
            auto& block=lab.plans[training::Reversal::OnBlock];
            if(a.id=="reply-order") SetReplyValue(lab.plans,&training::DummyPlan::order,a.delta>0?training::Order::InOrder:training::Order::Random);
            else if(a.id=="reply") lab.plans=WithLegacyWhen(lab.plans,((legacy.when+a.delta)%training::ReplyTriggers+training::ReplyTriggers)%training::ReplyTriggers);
            else if(a.id=="reply-blocks") block.blocks=(std::max)(1,(std::min)(training::MaxReplyBlocks,block.blocks+a.delta));
            else if(a.id=="reply-chance") SetReplyValue(lab.plans,&training::DummyPlan::chance,(std::max)(25,(std::min)(100,legacy.chance+25*a.delta)));
            else if(a.id=="reply-timing") SetReplyValue(lab.plans,&training::DummyPlan::timing,(std::max)(MinReplyTiming,(std::min)(MaxReplyTiming,legacy.timing+a.delta)));
            else if(a.id=="reply-stance") SetReplyValue(lab.plans,&training::DummyPlan::varyStance,a.delta>0);
            else return;
            Save();
            SendPlan(view,submit);
        }
        else if(a.id=="slot-on") { auto& slot=lab.slots[lab.slotAt]; slot.on=a.delta>0&&!slot.moves.empty(); Save(); SendPlan(view,submit); }
        else if(a.id=="slot-weight") { auto& slot=lab.slots[lab.slotAt]; slot.weight=(std::max)(1,(std::min)(training::MaxReplyWeight,slot.weight+a.delta)); Save(); SendPlan(view,submit); }
        else if(a.id.compare(0,5,"pick-")==0||a.id.compare(0,7,"charge-")==0) {
            const int which=a.id[0]=='c'; const auto picks=Pickables(view); const auto at=static_cast<std::size_t>(std::atoi(a.id.c_str()+a.id.find('-')+1));
            if(at<picks.size()) {
                const auto& strengths=picks[at].strengths;
                const int n=static_cast<int>(which?ChargeHolds(strengths[LitAt(at,0,strengths.size())].second).size():strengths.size());
                // A click on a chip lights that chip: the whole distance, not one step.
                if(n) lab.lit[at][which]=((static_cast<int>(LitAt(at,which,n))+a.delta)%n+n)%n;
            }
        }
        else if(a.id=="key-0"||a.id=="key-1") {
            // One key does one thing, so the other row's key is passed over.
            static const int choices[]={-1,0,1,2,3,8,10};
            const int which=a.id[4]-'0', count=static_cast<int>(sizeof(choices)/sizeof(*choices));
            int at=0;
            for(int i=0;i<count;++i) if(choices[i]==lab.keys[which]) at=i;
            do at=(at+count+step)%count; while(choices[at]>=0&&choices[at]==lab.keys[1-which]);
            lab.keys[which]=choices[at]; Save();
        }
        else if(a.id=="pad-back") { SetPadBack(a.delta>0); Save(); }
        else if(a.id.compare(0,6,"dummy-")==0) {
            const std::string which=a.id.substr(6);
            const auto& now=view.dummy;
            Command command; command.action=Action::DummyState; command.generation=view.generation;
            if(which=="action") command.dummy.action=StepDummy(0,now.action,a.delta);
            else if(which=="guard") command.dummy.guard=StepDummy(1,now.guard,a.delta);
            else if(which=="counter") command.dummy.counterHit=StepDummy(2,now.counterHit,a.delta);
            else if(which=="quick") command.dummy.quickStand=StepDummy(3,now.quickStand,a.delta);
            else if(which=="super") command.dummy.super=StepDummy(4,now.super,a.delta);
            else if(which=="revenge") command.dummy.revenge=StepDummy(4,now.revenge,a.delta);
            else return;
            if(!submit||!submit(command)) Notice(loc::T("training.command_rejected"),true);
        }
        return;
    }
    if(a.kind==MenuAction::TextAccepted&&a.id=="slot-moves") {
        training::ReplyChoice reply; std::string error; const auto text=combo::Clean(a.text);
        if(!BuildReply(text,reply,error)) { Notice(loc::Tf("training.invalid",error),true); return; }
        auto& slot=lab.slots[lab.slotAt]; slot.moves=text; slot.on=!text.empty();
        Save();
        SendPlan(view,submit);
        return;
    }
    if(a.kind!=MenuAction::Activate) return;
    if(a.id.compare(0,11,"reply-slot-")==0) { lab.slotAt=std::atoi(a.id.c_str()+11); lab.lit.clear(); TrainingNavigation().Push("reply-slot"); }
    else if(a.id=="slot-clear") { lab.slots[lab.slotAt]={}; Save(); SendPlan(view,submit); TrainingNavigation().Replace("reply"); }
    else if(a.id=="reply-clear") { for(auto& slot:lab.slots) slot={}; Save(); SendPlan(view,submit); }
    else if(a.id.compare(0,5,"pick-")==0||a.id.compare(0,7,"charge-")==0) {
        const auto picks=Pickables(view); const auto at=static_cast<std::size_t>(std::atoi(a.id.c_str()+a.id.find('-')+1));
        if(at>=picks.size()) return;
        auto& slot=lab.slots[lab.slotAt]; slot.moves=PickedMoves(picks[at],at); slot.on=true;
        Save(); SendPlan(view,submit); TrainingNavigation().Replace("reply");
    }
    else if(a.id=="save-pos") SavePosition(view,submit);
    else if(a.id=="reset-pos") ResetPosition(view,submit);
}
}
// Combo check: the player's combo against other fighters as the dummy
// (training/ComboCheck.hxx). Its settings are kept in training.json.
namespace {
auto& checkSettings=lab.check;
bool Checked(int fighter){return std::find(checkSettings.fighters.begin(),checkSettings.fighters.end(),fighter)!=checkSettings.fighters.end();}
// The fighters on, in the roster's order, so the runs go as the select screen reads.
void CheckFighter(int fighter,bool on){
 auto& list=checkSettings.fighters;
 list.erase(std::remove(list.begin(),list.end(),fighter),list.end());
 if(!on)return;
 std::vector<int> ordered;
 for(const int id:selection::RosterDisplayOrder)if(id==fighter||Checked(id))ordered.push_back(id);
 list=std::move(ordered);
}
int Stance(){return checkSettings.standing&&checkSettings.crouching?2:checkSettings.crouching?1:0;}
std::vector<MenuEntry> ComboCheckRows(const training::View& v,const std::string& screen,bool ready){
 using namespace training;
 std::vector<MenuEntry> rows;
 if(screen=="check-fighters"){
  rows.push_back(Row("check-all",loc::T("training.combo_check.all"),loc::T("training.combo_check.all.detail")));
  for(const int fighter:selection::RosterDisplayOrder)
   rows.push_back(Toggle("check-f-"+std::to_string(fighter),FighterName(fighter),Checked(fighter),loc::T("training.combo_check.fighters.detail")));
  return rows;
 }
 const auto& c=v.check;
 const bool idle=ready&&v.mode==Mode::Idle&&!c.running;
 rows.push_back(Value("check-record",loc::T("training.combo_check.record"),
  c.recording?loc::T("training.combo_check.recording"):c.frames?loc::Tf("training.combo_check.hits",c.hits):loc::T("training.combo_check.none"),
  loc::T("training.combo_check.record.detail"),idle));
 rows.back().adjustable=false;
 rows.push_back(Value("check-fighters",loc::T("training.combo_check.fighters"),loc::Tf("training.combo_check.fighters.count",checkSettings.fighters.size(),selection::FighterCount),loc::T("training.combo_check.fighters.detail"),!c.running));
 rows.back().opens=true;rows.back().adjustable=false;
 rows.push_back(Value("check-stance",loc::T("training.combo_check.stance"),loc::T(StanceNames[Stance()]),loc::T("training.combo_check.stance.detail"),!c.running));
 rows.push_back(Value("check-speed",loc::T("training.combo_check.speed"),loc::T(checkSettings.fast?"training.combo_check.speed.fast":"training.combo_check.speed.normal"),loc::T("training.combo_check.speed.detail"),!c.running));
 if(c.running)rows.push_back(Row("check-stop",loc::T("training.combo_check.stop"),loc::T("training.combo_check.stop.detail"),ready));
 else rows.push_back(Row("check-start",loc::T("training.combo_check.start"),loc::T("training.combo_check.start.detail"),idle&&c.frames>0&&!checkSettings.fighters.empty()));
 // One row a run, as it is done: the fighter, the stance and the hits that landed.
 for(std::size_t i=0;i<c.runs.size();++i){
  const auto& run=c.runs[i];
  const bool landed=combo_check::Landed(run,c.hits);
  rows.push_back(Value("check-run-"+std::to_string(i),loc::Tf(run.crouching?"training.combo_check.run.crouching":"training.combo_check.run.standing",FighterName(run.fighter)),
   run.done?loc::Tf("training.combo_check.run.hits",run.hits,c.hits):loc::T("training.combo_check.run.waiting"),
   run.done?loc::T(landed?"training.combo_check.run.landed":"training.combo_check.run.dropped"):""));
  rows.back().adjustable=false;
 }
 return rows;
}
// Left and Right on a setting; Select on a fighter or All. True when it was the check's.
bool HandleComboCheck(const MenuAction& a){
 const int step=a.delta>0?1:-1;
 if(a.kind==MenuAction::Adjust){
  if(a.id=="check-stance"){const int s=(Stance()+3+step)%3;checkSettings.standing=s!=1;checkSettings.crouching=s!=0;}
  else if(a.id=="check-speed")checkSettings.fast=a.delta>0;
  else if(const auto f=RowKey<int>(a.id,"check-f-"))CheckFighter(*f,a.delta>0);
  else return false;
  return true;
 }
 if(a.kind!=MenuAction::Activate)return false;
 if(const auto f=RowKey<int>(a.id,"check-f-")){CheckFighter(*f,!Checked(*f));return true;}
 if(a.id=="check-all"){
  const bool all=checkSettings.fighters.size()==static_cast<std::size_t>(selection::FighterCount);
  checkSettings.fighters.clear();
  if(!all)for(const int id:selection::RosterDisplayOrder)checkSettings.fighters.push_back(id);
  return true;
 }
 return false;
}
}
// offerOverwrite: F7 on a recorded slot opened the recordings to ask about overwriting.
// showMusic: Music settings asked for the Music tab; openMusic: the overlay is still to open the controls for it.
namespace {
GameMenu trainingMenu; bool showRecordings=false, offerOverwrite=false, showMusic=false, openMusic=false;
// The lab window's padding at its sides, in interface units.
constexpr float FlyoutPadding=16;
// The lab's pages as tabs, in the home list's order so the tabs and the list agree.
std::vector<std::pair<std::string,std::string>> TrainingTabs() {
 return {{"recording",loc::T("training.dummy_recording")},{"history",loc::T("training.input_history")},{"frame-data",loc::T("training.frame_data")},
  {"hud",loc::T("training.hud")},{"dummy",loc::T("training.dummy")},{"reply",loc::T("training.reply")},{"tools",loc::T("training.position")},
  {"combo-check",loc::T("training.combo_check")},{MusicScreen,loc::T("music.title")}};
}
}
MenuNavigation& TrainingNavigation() { return trainingMenu.navigation; }
void AskTrainingMusic() { showMusic=openMusic=true; }
bool TakeTrainingMusicOpen() { return std::exchange(openMusic,false); }
bool OpenTrainingRecordings(input::TrainingControls& controls, const input::TrainingControls::Token& token) {
 if(!controls.Open(token)) return false;
 showRecordings=true;
 return true;
}
bool BeginLabWindow(const std::string& title,int width,float tabs) {
    const auto* vp=ImGui::GetMainViewport();
    const ImVec2 size(TrainingFlyoutWidth(width,vp->Size.x,Scale(),tabs),(std::min)(600*Scale(),vp->Size.y*.8f));
    // Compact typography independently of global DPI when the viewport cannot
    // accommodate the preferred panel. Other Ember windows keep their scale.
    const float unit=(std::min)(Scale(),(std::min)(size.x/500.f,size.y/500.f));
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x+vp->Size.x*.5f,vp->Pos.y+vp->Size.y*.5f),ImGuiCond_Always,ImVec2(.5f,.5f));
    ImGui::SetNextWindowSize(size,ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg,ImGui::ColorConvertU32ToFloat4(v2::color::Alpha(v2::Colors().panel,.97f)));
    ImGui::PushStyleColor(ImGuiCol_Border,ImGui::ColorConvertU32ToFloat4(v2::color::Alpha(v2::Colors().accent,.8f)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,4*unit);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(FlyoutPadding*unit,12*unit));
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
void DrawTrainingFlyout(const training::View& view,const TrainingSubmit& submit,const TrainingRoomStatus& room,int width,const PanelMusic& music) {
    if(!view.available)return;
    // The strip, and each side the window's padding, the menu's flyout margin and the border.
    std::vector<std::string> labels;
    for(const auto& tab:TrainingTabs())labels.push_back(tab.second);
    const float tabs=v2::TabsWidth(labels)+2*(FlyoutPadding+v2::FlyoutSide+1)*Scale();
    if(BeginLabWindow(std::string(loc::T("training.controls"))+"###TrainingControls",width,tabs)) DrawTrainingPanel(view,submit,room,music);
    EndLabWindow();
}
void DrawTrainingPanel(const training::View& v,const TrainingSubmit& submit,const TrainingRoomStatus& room,const PanelMusic& music) {
 using namespace training;if(!v.available)return;
 auto& nav=trainingMenu.navigation;
 static std::uint64_t generation=0,pending=0;
 static bool returnAfter=false;
 static std::string error;
 static int lastFrame=-2;
 if(lastFrame!=ImGui::GetFrameCount()-1){pending=0;returnAfter=false;nav.Cancel();}
 lastFrame=ImGui::GetFrameCount();
 if(generation!=v.generation){generation=v.generation;nav.Home();nav.Cancel();pending=0;error.clear();}
 if(showRecordings){showRecordings=false;nav.Home();nav.Push("recording");offerOverwrite=true;ListRecordings();}
 if(showMusic){showMusic=false;nav.Home();nav.Push(MusicScreen);}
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
  if(TrainingRemoteOffered())rows.insert(rows.end()-1,Row("remote",loc::T("training.remote"),loc::T("training.remote.detail")));
  if(room.InRoom())rows.insert(rows.end()-1,Row("back-to-room",loc::T("training.back_to_room"),loc::Tf("training.back_to_room.detail",room.room)));
 }else if(screen=="remote"&&TrainingRemoteOffered()){
  rows=TrainingRemoteRows();
 }else if(screen=="recording"){
  // The slots are a list of what plays, as SF6's are: Select turns a
  // recorded slot on or off for Play and the dummy reply (Left and Right
  // too), and chooses an empty one for Record.
  for(int slot=0;slot<SlotCount;++slot){
   const bool recorded=v.lengths[slot]>0;
   const auto id="slot-"+std::to_string(slot);const auto label=loc::Tf(slot==v.selected?"training.slot_selected":"training.slot",slot+1);
   rows.push_back(recorded?Toggle(id,label,v.on[slot],loc::Tf("training.slot.detail",v.lengths[slot]),ready&&v.mode==Mode::Idle)
    :Value(id,label,loc::T("training.slot.empty"),loc::T("training.slot.empty_detail"),ready&&v.mode==Mode::Idle));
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
  rows.push_back(Value("load-recording",loc::T("training.load_recording"),Recordings().empty()?loc::T("training.recording_none"):Recordings()[(std::min)(RecordingChoice(),Recordings().size()-1)],loc::T("training.load_recording.detail"),!Recordings().empty()&&ready&&v.mode==Mode::Idle));
  rows.back().opens=true;
  // A file that comes out the wrong way round is turned in one press.
  rows.push_back(Row("mirror",loc::T("training.mirror"),loc::T("training.mirror.detail"),ready&&v.mode==Mode::Idle&&v.lengths[v.selected]>0));
  for(std::size_t i=0;i<rows.size();++i){rows[i].wide=i>=SlotCount;rows[i].height=compactSlots?30:0;}
 }else if(screen=="tools"||screen=="dummy"||screen=="reply"||screen=="reply-slot"){
  rows=ToolRows(v,screen);
  // The reply slots after the first two rows are laid out as the recording slots are.
  if(screen=="reply")for(std::size_t i=0;i<rows.size();++i){rows[i].wide=i<2||i>=2+SlotCount;rows[i].height=compactSlots?30:0;}
 }else if(IsMusicScreen(screen)){
  NoteMusicShown();
  rows=MusicRowsOf(music.view,screen);
 }else if(screen=="combo-check"||screen=="check-fighters"){
  rows=ComboCheckRows(v,screen,ready);
 }else if(screen=="frame-data"){
  Load();
  rows={Row("p1",loc::T("training.player_one"),TrainingFrameData(v.meter,0)),
        Row("p2",loc::T("training.player_two"),TrainingFrameData(v.meter,1)),
        Row("color-key",loc::T("training.color_key"),""),
        Value("meter-style",loc::T("training.meter.style"),loc::T(lab.meter.style==MeterStyle::Classic?"training.meter.style.classic":lab.meter.style==MeterStyle::Flat?"training.meter.style.flat":"training.meter.style.angled"),loc::T("training.meter.style.detail")),
        Value("frames-shown",loc::T("training.meter.frames_shown"),std::to_string(lab.meter.shown),loc::T("training.meter.frames_shown.detail")),
        Toggle("hud-recovery",loc::T("training.meter.hud_recovery"),lab.meter.recovery,loc::T("training.meter.hud_recovery.detail")),
        // The meter's own settings, on a page of their own.
        Row("meter-settings",loc::T("training.meter.settings"),loc::T("training.meter.settings.detail"))};
  rows[0].reading=rows[1].reading=rows[2].reading=true;
 }else if(screen=="hud"){
  Load();
  rows.push_back(Value("hud-size",loc::T("training.meter.hud_size"),loc::T(sizes[lab.meter.size]),loc::T("training.meter.hud_size.detail")));
  for(const auto& part:HudParts)rows.push_back(Toggle(part.key,loc::T(part.label),lab.meter.*part.shown,loc::T("training.meter.hud_part.detail")));
  rows.push_back(Value("hud-inputs",loc::T("training.meter.hud_inputs"),loc::T(InputDisplayChoices[static_cast<int>(lab.meter.inputs)].label),loc::T("training.meter.hud_part.detail")));
  rows.push_back(Row("hitboxes",loc::T("training.hitboxes"),loc::T("training.hitboxes.detail")));
  rows.push_back(Row("data",loc::T("training.data"),loc::T("training.data.detail")));
 }else if(screen=="data"){
  Load();
  rows.push_back(Toggle("data-shown",loc::T("training.data"),lab.meter.data,loc::T("training.data.detail")));
  rows.push_back(Value("data-fighters",loc::T("training.data.fighters"),loc::T(DataFighterChoices[static_cast<int>(lab.meter.dataFighters)].label),loc::T("training.data.fighters.detail")));
  rows.push_back(Value("data-opacity",loc::T("training.data.opacity"),std::to_string(lab.meter.dataOpacity)+"%",loc::T("training.data.opacity.detail")));
  for(const auto& part:DataParts)rows.push_back(Toggle(part.key,loc::T(part.label),lab.meter.*part.shown,loc::T("training.data.part.detail")));
  rows.push_back(Toggle("oil-full",loc::T("training.data.oil_full"),lab.meter.oilFull,loc::T("training.data.oil_full.detail")));
  rows.push_back(Toggle("ultra-music",loc::T("training.data.ultra_music"),lab.meter.ultraMusic,loc::T("training.data.ultra_music.detail"),lab.ultraMusicAvailable));
 }else if(screen=="hitboxes"){
  Load();
  rows.push_back(Toggle("hitboxes-shown",loc::T("training.hitboxes"),lab.meter.hitboxes,loc::T("training.hitboxes.detail")));
  for(const auto& part:HitboxParts)rows.push_back(Toggle(part.key,loc::T(part.label),lab.meter.*part.shown,loc::T("training.hitboxes.part.detail")));
 }else if(screen=="meter-settings"){
  Load();
  rows={Value("meter-position",loc::T("training.meter.position"),std::to_string(lab.meter.position)+"%",loc::T("training.meter.position.detail")),
        Value("meter-history",loc::T("training.meter.history"),loc::Tf("training.meter.history_seconds",lab.meter.history/60),loc::T("training.meter.history.detail")),
        Value("meter-after-pause",loc::T("training.meter.after_pause"),loc::T(lab.meter.continuous?"training.meter.after_pause.continue":"training.meter.after_pause.start_over"),loc::T("training.meter.after_pause.detail")),
        Value("meter-scroll",loc::T("training.meter.scroll"),loc::T(lab.meter.smooth?"training.meter.scroll.smooth":"training.meter.scroll.pages"),loc::T("training.meter.scroll.detail"))};
  if(lab.meter.style==MeterStyle::Classic)rows.push_back(Row("meter-classic",loc::T("training.meter.classic"),loc::T("training.meter.classic.detail")));
 }else if(screen=="meter-classic"){
  Load();
  // A bar height for each size name, so the heights are named as the HUD's sizes are.
  static_assert(sizeof(ClassicBarHeights)/sizeof(*ClassicBarHeights)==HudSizes,"Each bar height needs a size name");
  const auto bar=std::find(std::begin(ClassicBarHeights),std::end(ClassicBarHeights),lab.meter.barHeight)-std::begin(ClassicBarHeights);
  rows.push_back(Value("bar-height",loc::T("training.meter.bar_height"),loc::T(sizes[bar]),loc::T("training.meter.bar_height.detail")));
  for(const auto& part:ClassicParts)rows.push_back(Toggle(part.key,loc::T(part.label),lab.meter.*part.shown,loc::T("training.meter.hud_part.detail")));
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
 else if(screen=="reply"&&LegacyWhen(lab.plans)!=0&&std::none_of(lab.slots.begin(),lab.slots.end(),[](const auto& slot){return slot.on;})&&!v.replyable){status=loc::T("training.reply.no_recordings_on");statusTone=Tone::Pending;}
 // Every value in a panel, and the lab's pages as tabs that LB and RB step through.
 trainingMenu.tab=-1;
 OfferTrainingValues(rows);
 trainingMenu.tabs=TrainingTabs();
 for(int i=0;i<static_cast<int>(trainingMenu.tabs.size());++i)if(trainingMenu.tabs[i].first==screen)trainingMenu.tab=i;
 if(trainingMenu.tab<0&&screen!="home")trainingMenu.tabs.clear();
 trainingMenu.listCard=TrainingRemoteCard(screen=="remote");
 const auto a=trainingMenu.Draw(loc::T("training.title"),rows,status.c_str(),[&](const std::string& id){
  if(screen=="history"&&(id=="p1"||id=="p2")){
   for(const auto& run:v.history[id=="p1"?0:1])ImGui::TextWrapped("%u f  %s",run.frames,Buttons(run.buttons).c_str());
  }
  if(screen=="frame-data"&&id=="color-key")DrawTrainingColorKey(lab.meter.style!=MeterStyle::Flat);
 },1,[&](const MenuEntry& row,ImVec2 min,ImVec2 max){return IsMusicScreen(screen)&&DrawSystemMediaCard(music.view,row,min,max);},GameMenu::Body{},true,compactSlots?30:100,statusTone);
 if(a.kind==MenuAction::Close||a.id=="return"){ForwardMenuAction({MenuAction::Close});return;}
 if(a.kind==MenuAction::Activate&&screen=="home"&&a.id=="back-to-room"){TrainingBackToRoomPress(v,submit);ForwardMenuAction({MenuAction::Close});return;}
 // A tab names its page; the pages are the lab's, one level under it, so
 // one replaces another, whatever is open on it (a reader).
 if(a.kind==MenuAction::Shortcut&&!a.id.empty()){if(a.id=="recording")ListRecordings();nav.Replace(a.id);return;}
 if(a.kind==MenuAction::Activate&&screen=="home"){if(a.id=="recording")ListRecordings();nav.Push(a.id);return;}
 if(screen=="remote"&&TrainingRemoteOffered()){HandleTrainingRemote(a,error);return;}
 if(IsMusicScreen(screen)){MusicAct(music.view,music.send,a,nav);return;}
 if(screen=="recording"&&HandleRecordingLibrary(a,v,submit))return;
 if(screen=="tools"||screen=="dummy"||screen=="reply"||screen=="reply-slot"){HandleTools(a,v,submit);return;}
 if(a.kind==MenuAction::Activate&&a.id=="check-fighters"){nav.Push(a.id);return;}
 if((screen=="combo-check"||screen=="check-fighters")&&HandleComboCheck(a)){Save();return;}
 // The HUD's size, Small to Large, and a part of the HUD: Off, then On.
 if(a.kind==MenuAction::Activate&&(a.id=="meter-settings"||a.id=="meter-classic"||a.id=="hitboxes"||a.id=="data")){nav.Push(a.id);return;}
 if(screen=="meter-settings"&&a.kind==MenuAction::Adjust&&a.id=="meter-history"){Step(lab.meter.history,{std::begin(MeterHistoryChoices),std::end(MeterHistoryChoices)},a.delta);Save();return;}
 if(screen=="meter-settings"&&a.kind==MenuAction::Adjust&&a.id=="meter-scroll"){lab.meter.smooth=a.delta>0;Save();return;}
 if(screen=="meter-settings"&&a.kind==MenuAction::Adjust&&a.id=="meter-after-pause"){lab.meter.continuous=a.delta>0;Save();return;}
 if(screen=="meter-settings"&&a.kind==MenuAction::Adjust&&a.id=="meter-position"){Step(lab.meter.position,{std::begin(MeterPositions),std::end(MeterPositions)},a.delta);Save();return;}
 if(screen=="meter-classic"&&a.kind==MenuAction::Adjust&&a.id=="bar-height"){Step(lab.meter.barHeight,{std::begin(ClassicBarHeights),std::end(ClassicBarHeights)},a.delta);Save();return;}
 if(screen=="hud"&&a.kind==MenuAction::Adjust&&a.id=="hud-size"){lab.meter.size=(std::max)(0,(std::min)(HudSizes-1,lab.meter.size+a.delta));Save();return;}
 if(screen=="hud"&&a.kind==MenuAction::Adjust&&a.id=="hud-inputs"){Step(lab.meter.inputs,{0,1,2,3},a.delta);Save();return;}
 if(screen=="hitboxes"&&a.kind==MenuAction::Adjust&&a.id=="hitboxes-shown"){lab.meter.hitboxes=a.delta>0;Save();return;}
 if(screen=="data"&&a.kind==MenuAction::Adjust&&a.id=="data-shown"){lab.meter.data=a.delta>0;Save();return;}
 if(screen=="data"&&a.kind==MenuAction::Adjust&&a.id=="oil-full"){lab.meter.oilFull=a.delta>0;Save();return;}
 if(screen=="data"&&a.kind==MenuAction::Adjust&&a.id=="ultra-music"&&lab.ultraMusicAvailable){lab.meter.ultraMusic=a.delta>0;Save();return;}
 if(screen=="data"&&a.kind==MenuAction::Adjust&&a.id=="data-fighters"){Step(lab.meter.dataFighters,{0,1,2},a.delta);Save();return;}
 if(screen=="data"&&a.kind==MenuAction::Adjust&&a.id=="data-opacity"){Step(lab.meter.dataOpacity,{std::begin(DataOpacities),std::end(DataOpacities)},a.delta);Save();return;}
 const auto turn=[&](const auto& parts){for(const auto& part:parts)if(a.id==part.key){lab.meter.*part.shown=a.delta>0;Save();return true;}return false;};
 if(screen=="hud"&&a.kind==MenuAction::Adjust&&turn(HudParts))return;
 if(screen=="hitboxes"&&a.kind==MenuAction::Adjust&&turn(HitboxParts))return;
 if(screen=="data"&&a.kind==MenuAction::Adjust&&turn(DataParts))return;
 if(screen=="meter-classic"&&a.kind==MenuAction::Adjust&&turn(ClassicParts))return;
 if(screen=="frame-data"&&a.kind==MenuAction::Adjust&&(a.id=="meter-style"||a.id=="frames-shown"||a.id=="hud-recovery")){
  // Angled, Flat, then Classic; 60, 90, then 120 frames; Recovery Off, then On.
  if(a.id=="meter-style")lab.meter.style=static_cast<MeterStyle>((std::max)(0,(std::min)(MeterStyles-1,static_cast<int>(lab.meter.style)+a.delta)));
  else if(a.id=="frames-shown")Step(lab.meter.shown,{std::begin(MeterShownChoices),std::end(MeterShownChoices)},a.delta);
  else lab.meter.recovery=a.delta>0;
  Save();return;
 }
 if(a.kind!=MenuAction::Activate&&a.kind!=MenuAction::Adjust)return;
 Command command;command.generation=v.generation;command.requestId=NextRequest();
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
 else if(a.id=="check-record"&&a.kind==MenuAction::Activate)command.action=Action::ComboRecord;
 else if(a.id=="check-start"){command.action=Action::ComboStart;command.check=checkSettings;}
 else if(a.id=="check-stop")command.action=Action::ComboStop;
 else return;
 if(submit&&submit(command)){
  pending=command.requestId;
  // Back to the fight for what is done there: recording, playing, a combo or a check.
  returnAfter=command.action==Action::AdvanceRecording||command.action==Action::Play||command.action==Action::ComboRecord||command.action==Action::ComboStart;
 }else error=loc::T("training.command_rejected");
}
} }

// Launcher --host-public-room, for a PC that streams a public room all day
// with nobody at it.
#include "ApplicationShell.hxx"
#include "MenuRows.hxx"
#include "../common/Localization.hxx"
#include <algorithm>

namespace sf4e { namespace ui {
// Whenever it is free it opens Public rooms and there the last public room
// created here (CreatePublicRoom keeps its type and template), so the room is
// back after it closes or the game restarts. Like the links it never moves
// the menu over a dialog, a notice or an Ember ID screen. A refused or lost
// request waits 30 s before the next.
void ApplicationShell::UpdateHostedPublicRoom(const ShellView& v,double now) {
 using namespace netplay;
 if(!v.hostPublicRoom||now<hostRoomAt_||v.session.room!=RoomState::Idle||v.session.match!=MatchState::None||!v.canOpenRoom||MenuBusy())return;
 // Public rooms asks for the Ember ID's services, and shows the wait and its answer.
 if(menu_.navigation.Screen()!="public-rooms"){ShowRoomLink();return;}
 if(publicRooms_.Busy()||identity_.UsableBridge(v).empty())return;
 hostRoomAt_=now+30;
 // As Host on Create would, after the template it was made from.
 const auto& templates=preferences_.roomTemplates;
 const auto made=std::find_if(templates.begin(),templates.end(),[&](const RoomTemplate& t){return t.name==preferences_.publicRoomTemplate;});
 const int index=made==templates.end()?-1:static_cast<int>(made-templates.begin());
 if(index>=0&&createTemplate_!=index)ApplyRoomTemplate(index);
 createArcadeTables_=preferences_.publicArcadeTables;
 CreatePublicRoom(preferences_.publicRoomType);
}
// It always watches a game: each room it joins, it follows from table 1
// (RoomFollow::Start). Nobody is at the PC to start following, but Stop
// watching or a lock-in still end it there, as for anyone.
void ApplicationShell::FollowAsStreamHost(const ShellView& v) {
 if(v.hostPublicRoom&&v.streamTableSequence!=streamTableSeen_){streamTableSeen_=v.streamTableSequence;LockStream(v,v.streamTableAsked);}
 if(!v.hostPublicRoom||v.room.roomEpoch==streamFollowEpoch_||!room::FindMember(v.room,v.room.localMember)||v.room.tournament.Active())return;
 streamFollowEpoch_=v.room.roomEpoch;
 if(room::PlaceOf(v.room,v.room.localMember).kind==room::Place::Kind::None)follow_.Start(v.room,room::FollowPolicy::StreamHost);
}
// The stream can be locked to one table (room::NextLockedTable), from the
// board, a table's options or the control panel (Launcher --stream-table).
// Unlocked, it follows the room again. Locking starts following if it was
// stopped here.
MenuEntry ApplicationShell::StreamLockRow(int table) const {
 if(preferences_.streamTable)return Row("stream-unlock",loc::Tf("room.stream_unlock",preferences_.streamTable),loc::T("room.stream_unlock.detail"));
 return Row("stream-lock-"+std::to_string(table),loc::Tf("room.stream_lock",table+1),loc::T("room.stream_lock.detail"));
}
void ApplicationShell::LockStream(const ShellView& v,int table) {
 if(table<0||table>static_cast<int>(room::TableCount)||table==preferences_.streamTable)return;
 preferences_.streamTable=table;preferencesDirty_=true;saveAt_=clock_.Now()+.45;
 if(table&&!follow_.On()&&FollowRow(v).enabled)follow_.Start(v.room,room::FollowPolicy::StreamHost);
}
} }

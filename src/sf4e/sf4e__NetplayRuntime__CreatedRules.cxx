// The rules chosen on Create, set on the new room's tables once the creator is
// in it as host (netplay::CreatedRules). Split from sf4e__NetplayRuntime__Room.cxx.
#include "sf4e__NetplayRuntime.hxx"

namespace sf4e { namespace NetplayFacade { namespace internal {
// Sets the rules chosen on Create on the new room's tables, one at a time,
// whether or not Ember is on screen (netplay::CreatedRules).
void TickCreatedRules(bool helperReady) {
    auto& rules=runtime->createdRules;
    if(!rules.Active()) return;
    const auto now=GetTickCount64();
    if(!runtime->attached || !UserApp::netplay) {
        // Not in the room (yet): only the wait for it is timed.
        room::Action unused; rules.Next(room::Snapshot(),false,now,unused);
        if(!rules.Active()) spdlog::info("Room: created room rules ended reason={}",rules.Ended());
        return;
    }
    auto& client=UserApp::netplay->client;
    const auto state=runtime->controller.GetSnapshot();
    const bool canSend=helperReady && state.room==netplay::RoomState::Joined && state.control==netplay::Health::Healthy &&
        state.recovery==netplay::Recovery::None && (!state.coordinated || state.authorityWritable) && !client.GetRoomSnapshot().closed;
    room::Action action;
    if(rules.Next(client.GetRoomSnapshot(),canSend,now,action)) {
        std::uint64_t actionId=0;
        if(client.SendRoomAction(action,&actionId)==session::SendResult::Queued) {
            rules.Sent(action,now);
            spdlog::info("Room: created room rules sent table={} revision={} action={}",action.table,action.tableRevision,actionId);
        }
    }
    if(!rules.Active()) spdlog::info("Room: created room rules ended reason={}",rules.Ended());
}
} } } // namespace sf4e::NetplayFacade::internal

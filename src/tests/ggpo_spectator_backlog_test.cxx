// spectator-catch-up.patch: a real spectator (ggpo_start_spectating) keeps
// receiving P1's confirmed frames while it does not play them. Upstream's ring
// holds only 64 frames, so a spectator about a second behind the host would
// have an unplayed frame overwritten and ggpo_synchronize_input would return
// GENERAL_FAILURE (-1), ending the view. The patch raises the ring to 1024
// frames and reports the backlog through ggpo_get_spectator_backlog, so the
// spectator can catch up.
//
// spectator-outage-window.patch: the same spectator then loses its link for
// 500 frames of the fight, about 8 s. Upstream's host kept 63 unacknowledged
// frames and dropped the spectator when they filled. The patch keeps 1,023 and
// fills each packet from the oldest, so the spectator is still attached when
// its link returns and receives every frame it missed, over several packets.
#include <ggponet.h>
#include <winsock2.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../common/SpectatorCatchUp.hxx"
#include "test_support.hxx"

static int running = 0, disconnects = 0;
static bool __cdecl Begin(const char*) { return true; }
static bool __cdecl Save(unsigned char** buffer, int* len, int* checksum, int frame) {
    *buffer = static_cast<unsigned char*>(std::malloc(sizeof(int))); CHECK(*buffer);
    std::memcpy(*buffer, &frame, sizeof(frame)); *len = sizeof(frame); *checksum = frame; return true;
}
static bool __cdecl Load(unsigned char*, int) { return true; }
static bool __cdecl Log(char*, unsigned char*, int) { return true; }
static void __cdecl Free(void* buffer) { std::free(buffer); }
static bool __cdecl Advance(int) { return true; }
static bool __cdecl Event(GGPOEvent* event) {
    if (event->code == GGPO_EVENTCODE_RUNNING) ++running;
    if (event->code == GGPO_EVENTCODE_DISCONNECTED_FROM_PEER) ++disconnects;
    return true;
}
static unsigned short ReservePort() {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP); CHECK(s != INVALID_SOCKET);
    sockaddr_in address = {}; address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(bind(s, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
    int size = sizeof(address); CHECK(getsockname(s, reinterpret_cast<sockaddr*>(&address), &size) == 0);
    closesocket(s);
    return ntohs(address.sin_port);
}
// Every frame differs from the last in several bits, so a frame costs its
// whole raw size on the wire and a long backlog cannot fit one packet.
static unsigned char InputFor(int side, int frame) { return static_cast<unsigned char>(frame * 7 + side * 101); }

int main() {
    GGPOSessionCallbacks callbacks = {};
    callbacks.begin_game = Begin; callbacks.save_game_state = Save; callbacks.load_game_state = Load;
    callbacks.log_game_state = Log; callbacks.free_buffer = Free; callbacks.advance_frame = Advance; callbacks.on_event = Event;
    WSADATA winsock{}; CHECK(WSAStartup(MAKEWORD(2, 2), &winsock) == 0);

    unsigned short ports[3] = {};
    for (int i = 0; i < 3; ++i) {
        bool unique;
        do {
            ports[i] = ReservePort(); unique = true;
            for (int j = 0; j < i; ++j) unique = unique && ports[j] != ports[i];
        } while (!unique);
    }
    GGPOSession* host = nullptr; GGPOSession* remote = nullptr; GGPOSession* watcher = nullptr;
    CHECK(ggpo_start_session(&host, &callbacks, "spectator-backlog", 2, 1, ports[0]) == GGPO_OK);
    CHECK(ggpo_start_session(&remote, &callbacks, "spectator-backlog", 2, 1, ports[1]) == GGPO_OK);
    GGPOPlayerHandle handles[2];
    for (int side = 0; side < 2; ++side) {
        GGPOPlayer player = {}; player.size = sizeof(player); player.type = GGPO_PLAYERTYPE_LOCAL; player.player_num = side + 1;
        auto* local = side == 0 ? host : remote;
        CHECK(ggpo_add_player(local, &player, &handles[side]) == GGPO_OK);
        CHECK(ggpo_set_frame_delay(local, handles[side], 0) == GGPO_OK);
        player.type = GGPO_PLAYERTYPE_REMOTE; strcpy_s(player.u.remote.ip_address, "127.0.0.1");
        player.u.remote.port = ports[side]; GGPOPlayerHandle unused;
        CHECK(ggpo_add_player(side == 0 ? remote : host, &player, &unused) == GGPO_OK);
    }
    GGPOPlayer spectator = {}; spectator.size = sizeof(spectator); spectator.type = GGPO_PLAYERTYPE_SPECTATOR; spectator.player_num = 3;
    strcpy_s(spectator.u.remote.ip_address, "127.0.0.1"); spectator.u.remote.port = ports[2]; GGPOPlayerHandle watcherHandle;
    CHECK(ggpo_add_player(host, &spectator, &watcherHandle) == GGPO_OK);
    char hostAddress[] = "127.0.0.1";
    CHECK(ggpo_start_spectating(&watcher, &callbacks, "spectator-backlog", 2, 1, ports[2], hostAddress, ports[0]) == GGPO_OK);

    // The accessor: spectator sessions only, with the usual argument checks.
    int backlog = -1;
    CHECK(ggpo_get_spectator_backlog(nullptr, &backlog) == GGPO_ERRORCODE_INVALID_SESSION);
    CHECK(ggpo_get_spectator_backlog(watcher, nullptr) == GGPO_ERRORCODE_INVALID_REQUEST);
    CHECK(ggpo_get_spectator_backlog(host, &backlog) == GGPO_ERRORCODE_UNSUPPORTED);
    CHECK(ggpo_get_spectator_backlog(watcher, &backlog) == GGPO_OK && backlog == 0);

    // A spectator that is not polled neither receives nor acknowledges: to P1
    // its link is down.
    const auto pump = [&](bool watcherOnline) {
        CHECK(ggpo_idle(host, 0) == GGPO_OK); CHECK(ggpo_idle(remote, 0) == GGPO_OK);
        if (watcherOnline) CHECK(ggpo_idle(watcher, 0) == GGPO_OK);
    };
    auto deadline = GetTickCount64() + 5000;
    while (running < 3 && GetTickCount64() < deadline) { pump(true); Sleep(1); }
    CHECK(running == 3);

    // The fighters play one frame and both confirm it.
    const auto fight = [&](int frame, bool watcherOnline) {
        unsigned char p1 = InputFor(0, frame), p2 = InputFor(1, frame);
        CHECK(ggpo_add_local_input(host, handles[0], &p1, 1) == GGPO_OK);
        CHECK(ggpo_add_local_input(remote, handles[1], &p2, 1) == GGPO_OK);
        int confirmed = -1, remoteConfirmed = -1; const auto frameDeadline = GetTickCount64() + 1000;
        do {
            pump(watcherOnline);
            CHECK(ggpo_get_last_confirmed_frame(host, &confirmed) == GGPO_OK);
            CHECK(ggpo_get_last_confirmed_frame(remote, &remoteConfirmed) == GGPO_OK);
            if (confirmed < frame || remoteConfirmed < frame) Sleep(1);
        } while ((confirmed < frame || remoteConfirmed < frame) && GetTickCount64() < frameDeadline);
        CHECK(confirmed == frame && remoteConfirmed == frame);
        unsigned char inputs[2]; int disconnected = 0;
        CHECK(ggpo_synchronize_input(host, inputs, sizeof(inputs), &disconnected) == GGPO_OK && disconnected == 0);
        CHECK(ggpo_synchronize_input(remote, inputs, sizeof(inputs), &disconnected) == GGPO_OK && disconnected == 0);
        CHECK(inputs[0] == p1 && inputs[1] == p2);
        CHECK(ggpo_advance_frame(host) == GGPO_OK);
        CHECK(ggpo_advance_frame(remote) == GGPO_OK);
    };
    int played = 0, catchUpFrames = 0;
    const auto playOne = [&]() -> bool {
        unsigned char inputs[2] = {}; int disconnected = 0;
        const auto result = ggpo_synchronize_input(watcher, inputs, sizeof(inputs), &disconnected);
        CHECK(result != GGPO_ERRORCODE_GENERAL_FAILURE);
        if (result == GGPO_ERRORCODE_PREDICTION_THRESHOLD) return false; // not received yet
        CHECK(result == GGPO_OK);
        CHECK(inputs[0] == InputFor(0, played) && inputs[1] == InputFor(1, played));
        CHECK(ggpo_advance_frame(watcher) == GGPO_OK);
        ++played;
        return true;
    };
    // The spectator's own tick: one frame plus the catch-up frames, exactly as
    // fSystem::BattleUpdate does. Returns the backlog it leaves.
    const auto watch = [&]() {
        int left = -1;
        if (playOne()) {
            CHECK(ggpo_get_spectator_backlog(watcher, &backlog) == GGPO_OK);
            const int extra = sf4e::SpectatorCatchUp::ExtraFrames(backlog);
            for (int i = 0; i < extra; ++i) { CHECK(playOne()); ++catchUpFrames; }
        }
        CHECK(ggpo_get_spectator_backlog(watcher, &left) == GGPO_OK);
        return left;
    };
    // Frames still in flight are delivered and the rest is played out.
    const auto playOut = [&](int frames) {
        deadline = GetTickCount64() + 3000;
        while (played < frames && GetTickCount64() < deadline) { pump(true); if (!playOne()) Sleep(1); }
        CHECK(played == frames);
        CHECK(ggpo_get_spectator_backlog(watcher, &backlog) == GGPO_OK && backlog == 0);
        CHECK(disconnects == 0);
    };
    const auto unacknowledged = [&]() {
        GGPONetworkStats stats = {};
        CHECK(ggpo_get_network_stats(host, watcherHandle, &stats) == GGPO_OK);
        return stats.network.send_queue_len;
    };

    // The fighters play Frames frames. The spectator keeps polling the whole
    // time (so it receives and acknowledges every frame, and P1 never drops
    // it), but plays nothing until StallFrames have been confirmed: far past
    // upstream's 64-frame ring.
    const int Frames = 600, StallFrames = 400;
    int maxBacklog = 0, lastBacklog = -1;
    for (int frame = 0; frame < Frames; ++frame) {
        fight(frame, true);
        CHECK(ggpo_get_spectator_backlog(watcher, &backlog) == GGPO_OK);
        CHECK(backlog >= 0 && backlog <= frame + 1 - played);
        if (backlog > maxBacklog) maxBacklog = backlog;
        if (frame >= StallFrames) lastBacklog = watch();
    }
    // The spectator was hundreds of frames behind and never lost a frame, and
    // the catch-up brought it back within its reserve while the fighters
    // were still playing (about 150 of the 200 remaining ticks).
    CHECK(maxBacklog > 300);
    CHECK(catchUpFrames > 0);
    CHECK(lastBacklog >= 0 && lastBacklog <= sf4e::SpectatorCatchUp::ReserveFrames + 1);
    playOut(Frames);

    // The spectator's link goes down for OutageFrames of the fight. P1 keeps
    // every frame it could not deliver, far past upstream's 63, and the
    // spectator stays attached.
    const int OutageFrames = 500, ReturnFrames = 100;
    for (int frame = Frames; frame < Frames + OutageFrames; ++frame) fight(frame, false);
    CHECK(unacknowledged() > OutageFrames - 16);
    CHECK(disconnects == 0);
    // The link returns while the fight goes on. The frames arrive in order
    // over several packets (playOne checks each one), P1's window empties, and
    // the spectator catches up as it did above.
    catchUpFrames = 0;
    for (int frame = Frames + OutageFrames; frame < Frames + OutageFrames + ReturnFrames; ++frame) {
        fight(frame, true);
        watch();
    }
    CHECK(unacknowledged() < 16);
    CHECK(catchUpFrames > 0);
    const int Played = Frames + OutageFrames + ReturnFrames;
    playOut(Played);

    // The backlog counts only frames GGPO has read from its socket. Here P1
    // sends its last frames and then closes, while the spectator is not
    // polled: its backlog still reads 0 until the next poll. This is why the
    // game decides a spectator's stream is played out only after the outer
    // tick's GGPO poll (NetplayFacade::PollSpectatorExit), not when P1's link
    // is first seen closed.
    const int TailFrames = 12;
    for (int frame = Played; frame < Played + TailFrames; ++frame) fight(frame, false);
    pump(false);
    CHECK(ggpo_close_session(host) == GGPO_OK);
    host = nullptr;
    Sleep(50);
    CHECK(ggpo_get_spectator_backlog(watcher, &backlog) == GGPO_OK && backlog == 0);
    CHECK(ggpo_idle(watcher, 0) == GGPO_OK);
    CHECK(ggpo_get_spectator_backlog(watcher, &backlog) == GGPO_OK && backlog == TailFrames);
    while (playOne()) {}
    CHECK(played == Played + TailFrames);
    CHECK(ggpo_get_spectator_backlog(watcher, &backlog) == GGPO_OK && backlog == 0);

    CHECK(ggpo_close_session(watcher) == GGPO_OK);
    CHECK(ggpo_close_session(remote) == GGPO_OK);
    std::puts("GGPO spectator backlog passed");
    return 0;
}

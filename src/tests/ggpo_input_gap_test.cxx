// A GGPO endpoint that received an input packet starting past the next frame
// it expected used to assert (udp_proto.cpp OnInput), which showed a message box
// and exited the game. A host whose pending output filled stops queueing frames
// for that spectator, so a slow spectator could be sent exactly that packet. The
// input-gap-disconnect port patch turns it into the ordinary "disconnected from
// peer" event. This test runs a real spectator session against a fake host that
// syncs, sends frame 0 and then skips to frame 5.
// A second spectator session then gets what a host that drops it sends: its
// whole 1,023-frame window with disconnect_requested set, in one packet.
#include <ggponet.h>
#include <winsock2.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "test_support.hxx"
static int running = 0, disconnects = 0;
static bool __cdecl Begin(const char*) { return true; }
static bool __cdecl Save(unsigned char**, int*, int*, int) { return true; }
static bool __cdecl Load(unsigned char*, int) { return true; }
static bool __cdecl Log(char*, unsigned char*, int) { return true; }
static void __cdecl Free(void*) {}
static bool __cdecl Advance(int) { return true; }
static bool __cdecl Event(GGPOEvent* event) {
    if (event->code == GGPO_EVENTCODE_RUNNING) ++running;
    if (event->code == GGPO_EVENTCODE_DISCONNECTED_FROM_PEER) ++disconnects;
    return true;
}
// GGPO exits the process after this returns; print the assertion instead of a message box.
static void __cdecl AssertFailed(const char* message) { std::printf("%s\n", message); std::fflush(stdout); }
static SOCKET BindLoopback(unsigned short* port) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP); CHECK(s != INVALID_SOCKET);
    sockaddr_in address = {}; address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(bind(s, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
    int size = sizeof(address); CHECK(getsockname(s, reinterpret_cast<sockaddr*>(&address), &size) == 0);
    *port = ntohs(address.sin_port); u_long nonBlocking = 1; CHECK(ioctlsocket(s, FIONBIO, &nonBlocking) == 0);
    return s;
}
static unsigned short ReservePort() { unsigned short port; closesocket(BindLoopback(&port)); return port; }

static const std::uint16_t Magic = 0xBEEF;
static std::uint16_t sequence = 0;
static void SendToSpectator(SOCKET s, unsigned short port, const unsigned char* data, int size) {
    sockaddr_in to = {}; to.sin_family = AF_INET; to.sin_addr.s_addr = htonl(INADDR_LOOPBACK); to.sin_port = htons(port);
    CHECK(sendto(s, reinterpret_cast<const char*>(data), size, 0, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == size);
}
// The fake host: answers every SyncRequest so the spectator reaches RUNNING.
static void ServeSync(SOCKET s, unsigned short spectatorPort) {
    unsigned char packet[2048];
    for (;;) {
        const int received = recv(s, reinterpret_cast<char*>(packet), sizeof(packet), 0);
        if (received <= 0) return;
        // UdpMsg header: magic u16, sequence u16, type u8; SyncRequest carries random_request u32 at offset 5.
        if (received < 9 || packet[4] != 1) continue;
        unsigned char reply[9] = {}; const std::uint16_t seq = sequence++;
        std::memcpy(reply, &Magic, 2); std::memcpy(reply + 2, &seq, 2); reply[4] = 2; std::memcpy(reply + 5, packet + 5, 4);
        SendToSpectator(s, spectatorPort, reply, sizeof(reply));
    }
}
// One Input message holding unchanged frames (delta bit 1, end bit 0 each).
// Layout after the header: connect_status[4], start_frame u32, ack u32 whose low
// bit is disconnect_requested, num_bits u16, input_size u8, bits.
// 1,023 frames: PENDING_OUTPUT_SIZE - 1 in the port's udp_proto.h, the most a
// host keeps for one peer. Unchanged frames take two bits each, so one packet
// can carry them all, and the spectator's event queue has to hold them.
static const int WindowFrames = 1023;
static void SendInputFrames(SOCKET s, unsigned short spectatorPort, std::uint32_t startFrame, int frames = 1, bool disconnect = false) {
    unsigned char packet[5 + 16 + 4 + 4 + 2 + 1 + (WindowFrames * 2 + 7) / 8] = {}; const std::uint16_t seq = sequence++;
    std::memcpy(packet, &Magic, 2); std::memcpy(packet + 2, &seq, 2); packet[4] = 3;
    std::memcpy(packet + 21, &startFrame, 4);
    packet[25] = disconnect ? 1 : 0;
    const std::uint16_t numBits = static_cast<std::uint16_t>(frames * 2); std::memcpy(packet + 29, &numBits, 2);
    packet[31] = 2; std::memset(packet + 32, 0x55, (numBits + 7) / 8);
    SendToSpectator(s, spectatorPort, packet, 32 + (numBits + 7) / 8);
}

int main() {
    GGPOSessionCallbacks callbacks = {};
    callbacks.begin_game = Begin; callbacks.save_game_state = Save; callbacks.load_game_state = Load;
    callbacks.log_game_state = Log; callbacks.free_buffer = Free; callbacks.advance_frame = Advance; callbacks.on_event = Event;
    ggpo_set_assert_handler(AssertFailed);
    WSADATA winsock{}; CHECK(WSAStartup(MAKEWORD(2, 2), &winsock) == 0);
    unsigned short hostPort = 0; const SOCKET host = BindLoopback(&hostPort);
    auto spectatorPort = ReservePort();
    while (spectatorPort == hostPort) spectatorPort = ReservePort();
    GGPOSession* spectator = nullptr; char loopback[] = "127.0.0.1";
    CHECK(ggpo_start_spectating(&spectator, &callbacks, "input-gap", 2, 1, spectatorPort, loopback, hostPort) == GGPO_OK);
    const auto pump = [&](ULONGLONG ms, const int& until, int target) {
        const auto deadline = GetTickCount64() + ms;
        while (until < target && GetTickCount64() < deadline) { CHECK(ggpo_idle(spectator, 0) == GGPO_OK); ServeSync(host, spectatorPort); Sleep(1); }
    };
    pump(5000, running, 1);
    CHECK(running == 1);
    unsigned char inputs[2]; int disconnected = 0;
    SendInputFrames(host, spectatorPort, 0);
    const auto frameDeadline = GetTickCount64() + 2000;
    while (ggpo_synchronize_input(spectator, inputs, sizeof(inputs), &disconnected) != GGPO_OK && GetTickCount64() < frameDeadline) {
        CHECK(ggpo_idle(spectator, 0) == GGPO_OK); Sleep(1);
    }
    CHECK(ggpo_advance_frame(spectator) == GGPO_OK);
    CHECK(disconnects == 0);
    // Frames 1 to 4 never arrive. Before the patch this exited the process.
    SendInputFrames(host, spectatorPort, 5);
    pump(2000, disconnects, 1);
    CHECK(disconnects == 1);
    SendInputFrames(host, spectatorPort, 9);
    int none = 2; pump(200, none, 3);
    CHECK(disconnects == 1);
    CHECK(ggpo_close_session(spectator) == GGPO_OK);

    // A fresh spectator gets the dropped host's whole window in one packet.
    running = disconnects = 0;
    CHECK(ggpo_start_spectating(&spectator, &callbacks, "input-gap", 2, 1, spectatorPort, loopback, hostPort) == GGPO_OK);
    pump(5000, running, 1);
    CHECK(running == 1);
    SendInputFrames(host, spectatorPort, 0, WindowFrames, true);
    pump(2000, disconnects, 1);
    CHECK(disconnects == 1);
    int frames = 0;
    while (ggpo_synchronize_input(spectator, inputs, sizeof(inputs), &disconnected) == GGPO_OK) {
        CHECK(ggpo_advance_frame(spectator) == GGPO_OK); ++frames;
    }
    CHECK(frames == WindowFrames);
    CHECK(ggpo_close_session(spectator) == GGPO_OK);
    closesocket(host); WSACleanup();
    std::printf("GGPO input gap and a full disconnect window reached the spectator and the process survived\n");
}
